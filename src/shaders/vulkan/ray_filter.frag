#version 460
#extension GL_GOOGLE_include_directive : require
// Edge-aware blur of the accumulated ray traced light (one pass of an a-trous
// wavelet): depth and normals keep the light of each surface apart.
// HRL_REFLECTION : full resolution, the radius follows the roughness.
#include "common.glsl"
#include "gbuffer.glsl"
layout(set = 2, binding = 0) uniform sampler2D uDepth;
layout(set = 2, binding = 1) uniform sampler2D uNormal;
layout(set = 2, binding = 2) uniform sampler2D uCurrent;
layout(set = 2, binding = 4) uniform sampler2D uGeometry; // xy : octahedral normal, z : view depth (half resolution)
layout(push_constant) uniform Push
{
	vec4 rect;
	vec4 size;
	vec4 params;  // x : step in texels, y : maximum roughness of the reflections
} pc;
layout(location = 0) out vec4 outLight;

const float KERNEL[3] = float[](0.375, 0.25, 0.0625);
float Luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

#ifdef HRL_REFLECTION
vec3 Geometry(ivec2 q)
{
	float depth = texelFetch(uDepth, q, 0).r;
	if (depth <= 0.0) return vec3(0.0);
	vec4 s = texelFetch(uNormal, q, 0);
	vec4 row = vec4(uView.invViewProj[0][3], uView.invViewProj[1][3], uView.invViewProj[2][3], uView.invViewProj[3][3]);
	vec2 uv = (vec2(q) + 0.5 - pc.rect.xy) / pc.rect.zw;
	return vec3(s.xy, 1.0 / max(dot(row, vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0)), 1e-6));
}
#else
vec3 Geometry(ivec2 q) { return texelFetch(uGeometry, q, 0).xyz; }
#endif

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec4 center = texelFetch(uCurrent, pixel, 0);
	vec3 g = Geometry(pixel);
	outLight = center;
	if (g.z <= 0.0) return;
	float step = pc.params.x;
	vec2 scale = pc.size.xy * vec2(textureSize(uCurrent, 0));
	ivec2 lo = ivec2(ceil(pc.rect.xy * scale)), hi = ivec2((pc.rect.xy + pc.rect.zw) * scale) - 1;
#ifdef HRL_REFLECTION
	float roughness = texelFetch(uNormal, pixel, 0).z;
	if (roughness > pc.params.y) return;
	step *= clamp((roughness - 0.06) * 6.0, 0.0, 1.0);
	if (step < 0.6) return;
#else
	// The first frames of a surface have few samples: wider filter.
	step *= center.a < 6.0 ? 1.5 : 1.0;
#endif
	vec3 normal = OctDecode(g.xy);
	// Depth slope of the surface.
	float right = Geometry(min(pixel + ivec2(1, 0), hi)).z, left = Geometry(max(pixel - ivec2(1, 0), lo)).z;
	float down = Geometry(min(pixel + ivec2(0, 1), hi)).z, up = Geometry(max(pixel - ivec2(0, 1), lo)).z;
	vec2 slope = vec2(abs(right - g.z) < abs(left - g.z) ? right - g.z : g.z - left, abs(down - g.z) < abs(up - g.z) ? down - g.z : g.z - up);
	float power = mix(16.0, 64.0, clamp(center.a / 16.0, 0.0, 1.0));

	vec3 sum = center.rgb * KERNEL[0] * KERNEL[0];
	float weights = KERNEL[0] * KERNEL[0];
	for (int y = -2; y <= 2; ++y)
		for (int x = -2; x <= 2; ++x)
		{
			if (x == 0 && y == 0) continue;
			ivec2 q = pixel + ivec2(round(vec2(x, y) * step));
			if (any(lessThan(q, lo)) || any(greaterThan(q, hi))) continue;
			vec3 s = Geometry(q);
			if (s.z <= 0.0) continue;
			float expected = g.z + dot(slope, vec2(q - pixel));
			float w = KERNEL[abs(x)] * KERNEL[abs(y)];
			w *= exp(-abs(s.z - expected) / (0.006 * g.z + 0.25 * abs(expected - g.z) + 1e-4));
			w *= pow(max(dot(normal, OctDecode(s.xy)), 0.0), power);
			vec4 c = texelFetch(uCurrent, q, 0);
			// Isolated bright samples spread less.
			w /= 1.0 + Luminance(c.rgb) * 0.25;
			sum += c.rgb * w;
			weights += w;
		}
	// Same tone weight for the centre as for its neighbours.
	float cw = KERNEL[0] * KERNEL[0], tone = 1.0 / (1.0 + Luminance(center.rgb) * 0.25);
	sum += center.rgb * cw * (tone - 1.0);
	weights += cw * (tone - 1.0);
	outLight = vec4(sum / max(weights, 1e-6), center.a);
}
