#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
// Ray traced global illumination: one diffuse path per pixel, at half
// resolution. The light the path finds (sky, emissive surfaces, surfaces lit
// by the lights) is accumulated and filtered by ray_temporal / ray_filter.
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
	vec4 rect;    // viewport, pixels of the scene
	vec4 size;    // xy : 1 / scene size, z : frame, w : 1 when the previous frame is usable
	vec4 params;  // x : bounces, y : maximum radiance of a path
} pc;
layout(location = 0) out vec4 outRadiance; // a : distance of the first hit

void main()
{
	float one = TouchTextures();
	ivec2 pixel = min(ivec2(gl_FragCoord.xy) * 2, ivec2(pc.rect.xy + pc.rect.zw) - 1);
	float depth = texelFetch(uDepth, pixel, 0).r;
	if (depth <= 0.0) { outRadiance = vec4(0.0); return; }
	vec2 uv = (vec2(pixel) + 0.5 - pc.rect.xy) / pc.rect.zw;
	vec4 p = uView.invViewProj * vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
	vec3 position = p.xyz / p.w;
	vec3 normal = OctDecode(texelFetch(uNormal, pixel, 0).xy);

	uint frame = uint(pc.size.z);
	vec2 xi = PixelSequence(ivec2(gl_FragCoord.xy), frame, 1u);
	SeedRandom(ivec2(gl_FragCoord.xy), frame, 2u);
	vec3 radiance = vec3(0.0), throughput = vec3(1.0);
	float firstHit = 1e4;
	int bounces = int(pc.params.x);
	for (int bounce = 0; bounce < bounces; ++bounce)
	{
		vec3 dir = CosineDirection(normal, xi);
		RayHit hit;
		if (!TraceSurface(RayOrigin(position, normal), dir, 1e4, 0.15, hit))
		{
			radiance += throughput * SkyRadiance(dir, 1.5);
			break;
		}
		if (bounce == 0) firstHit = hit.distance;
		vec3 origin = hit.position + hit.normal * (0.0015 + 0.002 * hit.distance);
		radiance += throughput * (hit.emissive + DirectAtHit(hit, origin));
		throughput *= hit.diffuse + hit.F0 * 0.5;
		// Visible in the last frame: its light already holds every further bounce.
		vec3 known;
		if (pc.size.w > 0.5 && PreviousIrradiance(hit.position, hit.normal, pc.rect, pc.size.xy, known))
		{
			radiance += throughput * known;
			break;
		}
		position = hit.position;
		normal = hit.normal;
		xi = vec2(Random(), Random());
	}
	// Rare very bright paths would leave spots for many frames.
	radiance *= min(1.0, pc.params.y / max(Luminance(radiance), 1e-4));
	outRadiance = vec4(any(isnan(radiance)) || any(isinf(radiance)) ? vec3(0.0) : radiance * one, firstHit);
}
