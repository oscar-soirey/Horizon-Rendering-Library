#version 460
#extension GL_GOOGLE_include_directive : require
// Ambient occlusion: horizon based, cosine weighted (GTAO, Jimenez et al. 2016).
// For a few slices around the view direction, the highest horizon on each side
// is searched in the depth buffer and the visible arc is integrated.
#include "gbuffer.glsl"
layout(set = 2, binding = 0) uniform sampler2D uDepth;  // reversed-Z
layout(set = 2, binding = 1) uniform sampler2D uNormal; // G-buffer
layout(push_constant) uniform Push
{
	mat4 view;
	vec4 proj;   // P[0][0], P[1][1], P[2][2], P[3][2]
	vec4 rect;   // viewport in pixels: x, y, width, height
	vec4 params; // radius (world), intensity, 1 : orthographic, noise frame
} pc;
layout(location = 0) in vec2 vUV;
layout(location = 0) out float outVisibility;

const float PI = 3.14159265;
const int SLICES = 2;
const int STEPS = 5;

float ViewZ(float depth)
{
	return pc.params.z > 0.5 ? (depth - pc.proj.w) / pc.proj.z : -pc.proj.w / (depth + pc.proj.z);
}
vec3 ViewPosition(vec2 pixel, float depth)
{
	float z = ViewZ(max(depth, 1e-7));
	vec2 uv = (pixel - pc.rect.xy) / pc.rect.zw;
	vec2 ndc = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	return vec3(ndc / pc.proj.xy * (pc.params.z > 0.5 ? 1.0 : -z), z);
}

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	float depth = texelFetch(uDepth, pixel, 0).r;
	if (depth <= 0.0) { outVisibility = 1.0; return; }
	vec3 P = ViewPosition(gl_FragCoord.xy, depth);
	P *= 0.9995; // towards the camera: no self occlusion from the depth precision
	vec3 V = pc.params.z > 0.5 ? vec3(0.0, 0.0, 1.0) : normalize(-P);
	vec3 N = normalize(mat3(pc.view) * OctDecode(texelFetch(uNormal, pixel, 0).xy));

	float radius = pc.params.x;
	float radiusPixels = radius * pc.proj.y * 0.5 * pc.rect.w / (pc.params.z > 0.5 ? 1.0 : -P.z);
	if (radiusPixels < 1.5) { outVisibility = 1.0; return; }
	radiusPixels = min(radiusPixels, pc.rect.w * 0.25);
	vec2 np = gl_FragCoord.xy + 5.588238 * mod(pc.params.w, 64.0);
	float noise = fract(52.9829189 * fract(dot(np, vec2(0.06711056, 0.00583715))));
	float stepNoise = fract(noise * 7.0 + 0.61803 * mod(pc.params.w, 64.0));
	vec2 lo = pc.rect.xy, hi = pc.rect.xy + pc.rect.zw - 1.0;

	float visibility = 0.0;
	for (int s = 0; s < SLICES; ++s)
	{
		float phi = (float(s) + noise) * PI / float(SLICES);
		vec2 omega = vec2(cos(phi), sin(phi));
		vec3 direction = vec3(omega, 0.0);
		vec3 ortho = direction - V * dot(direction, V);
		vec3 axis = normalize(cross(ortho, V));
		vec3 projected = N - axis * dot(N, axis);
		float lengthN = length(projected);
		float cosN = clamp(dot(projected, V) / max(lengthN, 1e-4), 0.0, 1.0);
		float n = sign(dot(ortho, projected)) * acos(cosN);
		for (int side = 0; side < 2; ++side)
		{
			float sgn = side == 0 ? -1.0 : 1.0;
			float low = cos(n + sgn * PI * 0.5);
			float horizon = low;
			for (int i = 0; i < STEPS; ++i)
			{
				float t = (float(i) + stepNoise) / float(STEPS);
				float offset = max(t * t * radiusPixels, 1.0 + float(i));
				vec2 q = clamp(floor(gl_FragCoord.xy + sgn * vec2(omega.x, -omega.y) * offset), lo, hi);
				float d = texelFetch(uDepth, ivec2(q), 0).r;
				if (d <= 0.0) continue;
				vec3 delta = ViewPosition(q + 0.5, d) - P;
				float dist = length(delta);
				float c = dot(delta, V) / max(dist, 1e-5);
				// Occluders fade out towards the radius: thin objects in front do not darken the background.
				float w = clamp(2.0 - 2.0 * dist / radius, 0.0, 1.0);
				horizon = max(horizon, mix(low, c, w));
			}
			float h = sgn * acos(clamp(horizon, -1.0, 1.0));
			h = n + clamp(h - n, -PI * 0.5, PI * 0.5);
			visibility += lengthN * 0.25 * (cosN + 2.0 * h * sin(n) - cos(2.0 * h - n));
		}
	}
	visibility = clamp(visibility / float(SLICES), 0.0, 1.0);
	outVisibility = pow(visibility, pc.params.y);
}
