#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
// Ray traced reflections: one ray per pixel in the visible part of the GGX
// lobe, for the surfaces smoother than a limit.
#include "common.glsl"
#include "brdf.glsl"
layout(set = 1, binding = 0) uniform sampler2D uTextures[];
#include "material_alpha.glsl"
#include "lighting.glsl"
#include "gbuffer.glsl"
layout(set = 2, binding = 0) uniform sampler2D uDepth;
layout(set = 2, binding = 1) uniform sampler2D uNormal;
#include "ray_common.glsl"
layout(push_constant) uniform Push
{
	vec4 rect;
	vec4 size;    // xy : 1 / scene size, z : frame, w : 1 when the light of the previous frame is known
	vec4 params;  // x : maximum roughness, y : maximum radiance
} pc;
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outRadiance; // a : distance of the hit

// Visible normals of the GGX distribution, spherical caps (Dupuy and Benyoub 2023).
vec3 SampleVisibleNormal(vec3 view, float a, vec2 xi)
{
	vec3 v = normalize(vec3(view.xy * a, view.z));
	float phi = 6.2831853 * xi.x;
	float z = (1.0 - xi.y) * (1.0 + v.z) - v.z;
	float s = sqrt(clamp(1.0 - z * z, 0.0, 1.0));
	vec3 h = vec3(s * cos(phi), s * sin(phi), z) + v;
	return normalize(vec3(h.xy * a, max(h.z, 1e-6)));
}

void main()
{
	float one = TouchTextures();
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	float depth = texelFetch(uDepth, pixel, 0).r;
	vec4 surface = texelFetch(uNormal, pixel, 0);
	if (depth <= 0.0 || surface.z > pc.params.x) { outRadiance = vec4(0.0, 0.0, 0.0, 1e4); return; }
	vec4 p = uView.invViewProj * vec4(vUV.x * 2.0 - 1.0, 1.0 - vUV.y * 2.0, depth, 1.0);
	vec3 position = p.xyz / p.w;
	vec3 N = OctDecode(surface.xy);
	vec3 V = normalize(uView.camPos.xyz - position);
	uint frame = uint(pc.size.z);
	vec2 xi = PixelSequence(pixel, frame, 3u);
	SeedRandom(pixel, frame, 4u);
	xi.y *= 0.9; // the far tail of the lobe costs noise and brings little light
	vec3 t, b;
	Basis(N, t, b);
	float a = surface.z * surface.z;
	vec3 local = vec3(dot(V, t), dot(V, b), max(dot(V, N), 1e-3));
	vec3 h = SampleVisibleNormal(local, a, xi);
	vec3 dir = reflect(-V, normalize(t * h.x + b * h.y + N * h.z));
	if (dot(dir, N) < 1e-3) dir = normalize(dir - N * (dot(dir, N) - 1e-3));

	RayHit hit;
	vec3 radiance;
	float distance = 1e4;
	float spread = 0.002 + a * 0.5;
	if (!TraceSurface(RayOrigin(position, N), dir, 1e4, spread, hit))
		radiance = SkyRadiance(dir, surface.z * 2.0);
	else
	{
		distance = hit.distance;
		vec3 origin = hit.position + hit.normal * (0.0015 + 0.002 * hit.distance);
		radiance = hit.emissive + DirectAtHit(hit, origin);
		vec3 irradiance;
		if (pc.size.w < 0.5 || !PreviousIrradiance(hit.position, hit.normal, pc.rect, pc.size.xy, irradiance))
		{
			// Off screen: the environment, as visible from one more ray.
			vec3 up = CosineDirection(hit.normal, vec2(Random(), Random()));
			RayHit next;
			irradiance = vec3(0.0);
			if (!TraceSurface(origin, up, 1e4, 0.2, next)) irradiance = SkyRadiance(up, 2.0);
			else irradiance = next.emissive + DirectAtHit(next, next.position + next.normal * (0.002 + 0.002 * next.distance));
		}
		radiance += (hit.diffuse + hit.F0 * 0.6) * irradiance;
	}
	radiance *= min(1.0, pc.params.y / max(Luminance(radiance), 1e-4));
	outRadiance = vec4(any(isnan(radiance)) || any(isinf(radiance)) ? vec3(0.0) : radiance * one, distance);
}
