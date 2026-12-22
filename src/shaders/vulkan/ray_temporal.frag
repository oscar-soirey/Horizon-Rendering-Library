#version 460
#extension GL_GOOGLE_include_directive : require
// Accumulation over the frames of the ray traced light: each pixel finds where
// its surface was in the previous frame and averages, as long as it is the same
// surface. HRL_REFLECTION : full resolution, follows the reflected image on
// smooth surfaces; otherwise diffuse light at half resolution.
#include "common.glsl"
#include "gbuffer.glsl"
layout(set = 2, binding = 0) uniform sampler2D uDepth;
layout(set = 2, binding = 1) uniform sampler2D uNormal;
layout(set = 2, binding = 2) uniform sampler2D uCurrent;
layout(set = 2, binding = 3) uniform sampler2D uHistory;
layout(set = 2, binding = 4) uniform sampler2D uPreviousGeometry;
layout(set = 2, binding = 5) uniform sampler2D uMotion;
layout(push_constant) uniform Push
{
	vec4 rect;
	vec4 size;    // xy : 1 / scene size, z : frame, w : 1 when the history is valid
	vec4 params;  // x : frames averaged at most
} pc;
layout(location = 0) out vec4 outLight;    // a : frames accumulated

float Luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

void main()
{
	ivec2 target = ivec2(gl_FragCoord.xy);
#ifdef HRL_REFLECTION
	ivec2 pixel = target;
#else
	ivec2 pixel = min(target * 2, ivec2(pc.rect.xy + pc.rect.zw) - 1);
#endif
	float depth = texelFetch(uDepth, pixel, 0).r;
	if (depth <= 0.0) { outLight = vec4(0.0); return; }
	vec4 surface = texelFetch(uNormal, pixel, 0);
	vec3 normal = OctDecode(surface.xy);
	vec2 local = (vec2(pixel) + 0.5 - pc.rect.xy) / pc.rect.zw;
	vec4 p = uView.invViewProj * vec4(local.x * 2.0 - 1.0, 1.0 - local.y * 2.0, depth, 1.0);
	vec3 position = p.xyz / p.w;
	vec4 current = texelFetch(uCurrent, target, 0);

	vec4 history = vec4(0.0);
	vec4 before = uView.prevViewProj * vec4(position, 1.0);
	if (pc.size.w > 0.5 && before.w > 1e-3)
	{
		vec2 motion = texelFetch(uMotion, pixel, 0).rg;
		vec2 previous = before.xy / before.w * vec2(0.5, -0.5) + 0.5 + motion;
		vec2 lookup = previous;
#ifdef HRL_REFLECTION
		// A mirror shows an image behind it: the reflected point moves as if it were there.
		if (surface.z < 0.3 && motion == vec2(0.0))
		{
			vec3 behind = position + normalize(position - uView.camPos.xyz) * min(current.a, 1e3);
			vec4 q = uView.prevViewProj * vec4(behind, 1.0);
			if (q.w > 1e-3) lookup = mix(q.xy / q.w * vec2(0.5, -0.5) + 0.5, previous, smoothstep(0.1, 0.3, surface.z));
		}
#endif
		if (all(greaterThanEqual(lookup, vec2(0.0))) && all(lessThanEqual(lookup, vec2(1.0))))
		{
			// The four texels around the point, those of the same surface only.
			vec2 size = vec2(textureSize(uHistory, 0));
			vec2 texel = (pc.rect.xy + lookup * pc.rect.zw) * pc.size.xy * size - 0.5;
			vec2 f = fract(texel);
			ivec2 base = ivec2(floor(texel));
			vec2 geometryScale = vec2(textureSize(uPreviousGeometry, 0)) / size;
			vec2 rectScale = pc.size.xy * size;
			ivec2 lo = ivec2(ceil(pc.rect.xy * rectScale)), hi = ivec2((pc.rect.xy + pc.rect.zw) * rectScale) - 1;
			float total = 0.0;
			bool perspective = uView.prevViewProj[0][3] != 0.0 || uView.prevViewProj[1][3] != 0.0 || uView.prevViewProj[2][3] != 0.0;
			for (int i = 0; i < 4; ++i)
			{
				ivec2 o = ivec2(i & 1, i >> 1);
				ivec2 q = clamp(base + o, lo, hi);
				vec4 g = texelFetch(uPreviousGeometry, ivec2((vec2(q) + 0.5) * geometryScale), 0);
				if (g.z <= 0.0) continue;
				float tolerance = motion == vec2(0.0) ? 0.03 : 0.15;
				if (perspective && abs(g.z - before.w) > tolerance * before.w) continue;
				if (dot(OctDecode(g.xy), normal) < 0.85) continue;
				float w = ((o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y)) + 1e-3;
				vec4 h = texelFetch(uHistory, q, 0);
				history += h * w;
				total += w;
			}
			history = total > 0.01 ? history / total : vec4(0.0);
		}
	}
#ifdef HRL_REFLECTION
	// What is reflected may change while the surface does not: the history
	// stays within the values around the pixel.
	if (history.a > 0.0)
	{
		vec3 m1 = vec3(0.0), m2 = vec3(0.0);
		ivec2 lo = ivec2(pc.rect.xy), hi = ivec2(pc.rect.xy + pc.rect.zw) - 1;
		int r = surface.z < 0.15 ? 1 : 2;
		float n = 0.0;
		for (int y = -2; y <= 2; ++y)
			for (int x = -2; x <= 2; ++x)
			{
				vec3 c = texelFetch(uCurrent, clamp(pixel + ivec2(x, y) * r, lo, hi), 0).rgb;
				m1 += c; m2 += c * c; n += 1.0;
			}
		m1 /= n;
		vec3 sigma = sqrt(max(m2 / n - m1 * m1, vec3(0.0)));
		history.rgb = clamp(history.rgb, m1 - 1.5 * sigma, m1 + 1.5 * sigma);
	}
	float limit = mix(8.0, pc.params.x, smoothstep(0.05, 0.4, surface.z));
#else
	float limit = pc.params.x;
#endif
	float count = min(history.a + 1.0, limit);
	outLight = vec4(mix(history.rgb, current.rgb, 1.0 / count), count);
}
