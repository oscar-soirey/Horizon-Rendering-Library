// HRL Vulkan renderer - lighting shared by the lit fragment shaders (meshes,
// landscapes, foliage, impostors, grass). Needs common.glsl, brdf.glsl, the
// bindless array `uTextures` and material_alpha.glsl.
#ifndef HRL_LIGHTING_GLSL
#define HRL_LIGHTING_GLSL
#ifdef HRL_RAY_QUERY
#extension GL_EXT_ray_query : require
#endif

#include "media.glsl"

layout(set = 0, binding = 4) uniform sampler2DArrayShadow uShadowMaps;
layout(set = 0, binding = 5) uniform samplerCube uIrradiance;
layout(set = 0, binding = 6) uniform samplerCube uPrefiltered;
layout(set = 0, binding = 7) uniform sampler2D uBrdfLut;
// Point light shadow maps without ray tracing: 6 faces per light.
layout(set = 0, binding = 12) uniform sampler2DArrayShadow uPointShadowMaps;
// Light of the emissive voxels of a 2D voxel world (vk_voxel.cpp).
layout(set = 0, binding = 15) uniform sampler2D uVoxelLight;
vec3 SampleVoxelLight(vec3 position)
{
	vec2 uv = (position.xy - uView.voxelLightRegion.xy) * uView.voxelLightRegion.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec3(0.0);
	float z = position.z / max(uView.voxelLight.x, 1e-4);
	return max(textureLod(uVoxelLight, uv, 0.0).rgb, vec3(0.0)) / (1.0 + z * z);
}
// Global illumination probes: 6 directional lobes per probe (+X -X +Y -Y +Z -Z), w = valid.
layout(set = 0, binding = 14, std430) readonly buffer GIProbes { vec4 giLobes[]; };

// Indirect diffuse light of the probe volume at a point (same rule as the CPU
// reference, core/gi_probes.cpp: trilinear over the valid probes, lobes
// weighted by the normal).
vec3 SampleProbeGI(vec3 position, vec3 normal)
{
	ivec3 res = ivec3(uView.giResolution.xyz);
	vec3 grid = (position - uView.giOrigin.xyz) / max(uView.giSpacing.xyz, vec3(1e-4));
	if (any(lessThan(grid, vec3(0.0))) || any(greaterThan(grid, vec3(res - 1)))) return vec3(0.0);
	ivec3 base = clamp(ivec3(floor(grid)), ivec3(0), res - 1);
	vec3 f = grid - vec3(base);
	vec3 lobeWeights[2] = vec3[](max(normal, vec3(0.0)), max(-normal, vec3(0.0)));
	vec3 result = vec3(0.0);
	float total = 0.0;
	for (int i = 0; i < 8; ++i)
	{
		ivec3 o = ivec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
		ivec3 p = min(base + o, res - 1);
		int index = (p.z * res.y + p.y) * res.x + p.x;
		if (giLobes[index * 6].w < 0.5) continue;
		vec3 w3 = mix(1.0 - f, f, vec3(o));
		float spatial = w3.x * w3.y * w3.z;
		if (spatial <= 0.0) continue;
		vec3 local = giLobes[index * 6 + 0].rgb * lobeWeights[0].x + giLobes[index * 6 + 1].rgb * lobeWeights[1].x +
			giLobes[index * 6 + 2].rgb * lobeWeights[0].y + giLobes[index * 6 + 3].rgb * lobeWeights[1].y +
			giLobes[index * 6 + 4].rgb * lobeWeights[0].z + giLobes[index * 6 + 5].rgb * lobeWeights[1].z;
		float directional = dot(lobeWeights[0] + lobeWeights[1], vec3(1.0));
		if (directional <= 1e-5) continue;
		result += local / directional * spatial;
		total += spatial;
	}
	return total > 1e-5 ? result / total : vec3(0.0);
}
#ifdef HRL_RAY_QUERY
layout(set = 0, binding = 8) uniform accelerationStructureEXT uTlas;
// Alpha tested shadow casters: their triangles are read to test the texture.
layout(set = 0, binding = 9, std430) readonly buffer RtVertices { float rtVertices[]; };   // HRL_Vertex3D, 14 floats
layout(set = 0, binding = 10, std430) readonly buffer RtIndices { uint rtIndices[]; };
struct RtGeometry { uint firstIndex; int vertexOffset; uint material; uint flags; }; // flags : RT_GEOMETRY_* of ray_common.glsl
layout(set = 0, binding = 11, std430) readonly buffer RtGeometries { RtGeometry rtGeometries[]; };
#endif
// Raw depths of the shadow maps: distance of the occluders (soft shadows).
layout(set = 0, binding = 18) uniform sampler2DArray uShadowDepths;
layout(set = 0, binding = 19) uniform sampler2DArray uPointShadowDepths;

// Per pixel noise, different every frame when the image is accumulated over
// time (TAA); constant otherwise, so nothing flickers. y is independent of x.
vec2 ShadowNoise()
{
#ifndef HRL_COMPUTE_STAGE
	if (uView.frameInfo.x > 0.0)
	{
		vec2 p = gl_FragCoord.xy + 5.588238 * mod(uView.frameInfo.x, 64.0);
		float a = fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
		float b = fract(52.9829189 * fract(dot(p.yx + 17.0, vec2(0.06711056, 0.00583715))));
		return vec2(a, b);
	}
#endif
	return vec2(0.0, 0.5);
}
// Points of a disk (golden angle spiral).
vec2 DiskSample(int i, int count, float rotation, float offset)
{
	float r = sqrt((float(i) + offset) / float(count));
	float a = float(i) * 2.39996323 + rotation * 6.2831853;
	return r * vec2(cos(a), sin(a));
}

// Percentage closer soft shadows: the mean depth of the occluders gives the
// width of the penumbra, which is then filtered.
//   searchUV    : radius of the search of occluders
//   penumbra    : (receiver, occluder depth) -> radius, see PenumbraUV
struct PenumbraScale { float perWorld; float worldPerDepth; float size; float near; float far; }; // near 0 : orthographic
float LinearShadowDepth(PenumbraScale p, float z)
{
	return p.near > 0.0 ? p.near * p.far / max(p.far - z * (p.far - p.near), 1e-6) : z * p.worldPerDepth;
}
float PenumbraUV(PenumbraScale p, float receiver, float occluder)
{
	float r = LinearShadowDepth(p, receiver), o = LinearShadowDepth(p, occluder);
	float width = (r - o) * p.size;
	if (p.near > 0.0) width /= max(o, 1e-3);
	return width * p.perWorld;
}
float SoftShadow(sampler2DArray depths, sampler2DArrayShadow maps, vec2 uv, float layer, float z, float bias, float texel,
	float searchUV, float slope, PenumbraScale p)
{
	vec2 noise = ShadowNoise();
	const int SEARCH = 10, FILTER = 16;
	float sum = 0.0, count = 0.0;
	for (int i = 0; i < SEARCH; ++i)
	{
		vec2 o = DiskSample(i, SEARCH, noise.x, noise.y) * searchUV;
		float d = textureLod(depths, vec3(uv + o, layer), 0.0).r;
		if (d < z - bias - length(o) * slope) { sum += d; count += 1.0; }
	}
	if (count < 0.5) return 1.0;
	float radius = clamp(PenumbraUV(p, z, sum / count), 1.25 * texel, 32.0 * texel);
	float lit = 0.0;
	for (int i = 0; i < FILTER; ++i)
	{
		vec2 o = DiskSample(i, FILTER, noise.x, noise.y) * radius;
		lit += texture(maps, vec4(uv + o, layer, z - bias - length(o) * slope));
	}
	return lit / float(FILTER);
}
bool SoftShadowsEnabled() { return (uView.counts.y & VIEW_FLAG_SOFT_SHADOWS) != 0u; }
// Tangent of the angle between a surface and the shadow map, bounded.
float ShadowSlope(float NdotL)
{
	NdotL = clamp(NdotL, 0.15, 1.0);
	return sqrt(1.0 - NdotL * NdotL) / NdotL;
}

float SampleShadowLayer(vec4 clip, float layer, float bias)
{
	vec3 p = clip.xyz / clip.w;
	vec2 uv = p.xy * 0.5 + 0.5;
	if (p.z <= 0.0 || p.z >= 1.0 || any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))
		return 1.0;
	float texel = uView.shadowInfo.x;
	float sum = 0.0;
	// 3x3 PCF, each tap is a hardware 2x2 bilinear comparison.
	for (int y = -1; y <= 1; ++y)
		for (int x = -1; x <= 1; ++x)
			sum += texture(uShadowMaps, vec4(uv + vec2(x, y) * texel, layer, p.z - bias));
	return sum / 9.0;
}

// Cube face of a point light: the one of the major axis of the direction from the light.
float PointShadow(int index, vec3 lightPos, vec3 worldPos, vec3 N, float bias, float size)
{
	vec3 d = worldPos - lightPos;
	vec3 a = abs(d);
	int face = a.x >= a.y && a.x >= a.z ? (d.x > 0.0 ? 0 : 1) : (a.y >= a.z ? (d.y > 0.0 ? 2 : 3) : (d.z > 0.0 ? 4 : 5));
	// The normal offset follows the size of a texel at that distance.
	float texelWorld = 2.0 * max(a.x, max(a.y, a.z)) * uView.shadowInfo.z;
	vec3 offsetPos = worldPos + N * (0.01 + 1.5 * texelWorld);
	vec4 clip = uView.pointViewProj[index * 6 + face] * vec4(offsetPos, 1.0);
	vec3 p = clip.xyz / clip.w;
	vec2 uv = clamp(p.xy * 0.5 + 0.5, vec2(0.0), vec2(1.0));
	if (p.z <= 0.0 || p.z >= 1.0) return 1.0;
	float layer = float(index * 6 + face);
	float texel = uView.shadowInfo.z;
	if (SoftShadowsEnabled() && size > 0.0)
	{
		PenumbraScale scale = PenumbraScale(0.5 / max(clip.w, 1e-3), 1.0, size, POINT_SHADOW_NEAR, POINT_SHADOW_FAR);
		float search = clamp(size * scale.perWorld * 2.0, 2.0 * texel, 24.0 * texel);
		return SoftShadow(uPointShadowDepths, uPointShadowMaps, uv, layer, p.z, bias * 0.01, texel, search, 0.0, scale);
	}
	float sum = 0.0;
	for (int y = -1; y <= 1; ++y)
		for (int x = -1; x <= 1; ++x)
			sum += texture(uPointShadowMaps, vec4(uv + vec2(x, y) * texel, layer, p.z - bias * 0.01));
	return sum / 9.0;
}

// One cascade of the main directional light. size : tangent of the angular diameter of the light.
float CascadeLayer(vec3 worldPos, vec3 N, vec3 L, int cascade, float bias, float size)
{
	mat4 m = uView.cascadeViewProj[cascade];
	vec4 clip = m * vec4(worldPos, 1.0);
	if (!SoftShadowsEnabled() || size <= 0.0) return SampleShadowLayer(clip, float(cascade), bias);
	vec3 p = clip.xyz;
	vec2 uv = p.xy * 0.5 + 0.5;
	if (p.z <= 0.0 || p.z >= 1.0 || any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return 1.0;
	float texel = uView.shadowInfo.x;
	float perWorld = 0.5 * length(vec3(m[0][0], m[1][0], m[2][0]));
	float depthPerWorld = length(vec3(m[0][2], m[1][2], m[2][2]));
	PenumbraScale scale = PenumbraScale(perWorld, 1.0 / depthPerWorld, size * 0.5, 0.0, 0.0);
	float search = clamp(size * 15.0 * perWorld, 2.0 * texel, 24.0 * texel);
	float slope = ShadowSlope(dot(N, L)) / perWorld * depthPerWorld;
	return SoftShadow(uShadowDepths, uShadowMaps, uv, float(cascade), p.z, bias * 0.25, texel, search, slope, scale);
}

float CascadeShadow(vec3 worldPos, vec3 N, vec3 L, float bias, float size)
{
	float viewDepth = -(uView.view * vec4(worldPos, 1.0)).z;
	int cascade = HRL_MAX_CASCADES - 1;
	for (int i = 0; i < HRL_MAX_CASCADES; ++i)
		if (viewDepth < uView.cascadeSplits[i]) { cascade = i; break; }
	if (viewDepth >= uView.cascadeSplits[HRL_MAX_CASCADES - 1]) return 1.0;

	// Normal offset grows with the cascade texel footprint and the grazing angle.
	float slope = 1.0 - clamp(dot(N, L), 0.0, 1.0);
	float cascadeScale = uView.cascadeSplits[cascade] / uView.cascadeSplits[0];
	vec3 offsetPos = worldPos + N * (0.02 + 0.06 * slope) * cascadeScale;
	float shadow = CascadeLayer(offsetPos, N, L, cascade, bias, size);

	// Blend into the next cascade near the split to hide the resolution change.
	float range = uView.shadowInfo.y * uView.cascadeSplits[cascade];
	float t = (viewDepth - (uView.cascadeSplits[cascade] - range)) / max(range, 1e-4);
	if (t > 0.0 && cascade < HRL_MAX_CASCADES - 1)
	{
		float next = CascadeLayer(offsetPos, N, L, cascade + 1, bias, size);
		shadow = mix(shadow, next, clamp(t, 0.0, 1.0));
	}
	return shadow;
}

#ifdef HRL_RAY_QUERY
vec2 RtVertexUV(uint vertex)
{
	return vec2(rtVertices[vertex * 14u + 6u], rtVertices[vertex * 14u + 7u]);
}

float TraceShadow(vec3 origin, vec3 dir, float tMax)
{
#ifndef HRL_COMPUTE_STAGE
	// Helper invocations (quad padding) produce no pixel: no ray for them.
	if (gl_HelperInvocation) return 1.0;
#endif
	rayQueryEXT rq;
	rayQueryInitializeEXT(rq, uTlas, gl_RayFlagsTerminateOnFirstHitEXT, 0xFF, origin, 0.0, dir, tMax);
	// Opaque geometry is committed by the hardware; alpha tested instances
	// (non opaque) come here to test their texture at the hit point.
	while (rayQueryProceedEXT(rq))
	{
		if (rayQueryGetIntersectionTypeEXT(rq, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
		RtGeometry g = rtGeometries[rayQueryGetIntersectionInstanceCustomIndexEXT(rq, false)];
		// Opaque geometry (entry 0) should not come here; accept it if it does.
		if (g.material == 0xFFFFFFFFu) { rayQueryConfirmIntersectionEXT(rq); continue; }
		uint base = g.firstIndex + uint(rayQueryGetIntersectionPrimitiveIndexEXT(rq, false)) * 3u;
		vec2 b = rayQueryGetIntersectionBarycentricsEXT(rq, false);
		vec2 uv = RtVertexUV(uint(int(rtIndices[base]) + g.vertexOffset)) * (1.0 - b.x - b.y) +
			RtVertexUV(uint(int(rtIndices[base + 1u]) + g.vertexOffset)) * b.x +
			RtVertexUV(uint(int(rtIndices[base + 2u]) + g.vertexOffset)) * b.y;
		Material mat = materials[g.material];
		uv *= mat.detail.w;
		float albedoAlpha = textureLod(uTextures[nonuniformEXT(mat.tex0.x * 2u + 1u)], uv, 0.0).a;
		if (MaterialAlphaLod(mat, uv, albedoAlpha) >= 0.5) rayQueryConfirmIntersectionEXT(rq);
	}
	return rayQueryGetIntersectionTypeEXT(rq, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}
#endif

float LightShadow(Light light, vec3 worldPos, vec3 N, vec3 L, float lightDistance)
{
	float slot = light.color.a;
	if (slot < -0.5) return 1.0;
	float shadow = 1.0;
#ifdef HRL_RAY_QUERY
	if ((uView.counts.y & VIEW_FLAG_RT_SHADOWS) != 0u)
	{
		vec3 origin = worldPos + N * (0.002 + 0.002 * length(worldPos - uView.camPos.xyz));
		// A random point of the light, accumulated over time: penumbra.
		if (SoftShadowsEnabled() && uView.frameInfo.x > 0.0 && light.shape.x > 0.0)
		{
			vec2 noise = ShadowNoise();
			vec2 d = sqrt(noise.y) * vec2(cos(noise.x * 6.2831853), sin(noise.x * 6.2831853)) * light.shape.x;
			vec3 T = normalize(cross(abs(L.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), L));
			vec3 B = cross(L, T);
			bool directional = int(light.position.w) == LIGHT_DIRECTIONAL;
			vec3 target = directional ? L + 0.5 * (T * d.x + B * d.y) : L * lightDistance + T * d.x + B * d.y;
			L = normalize(target);
		}
		shadow = TraceShadow(origin, L, lightDistance);
	}
	else
#endif
	if (slot < 0.5)
		shadow = CascadeShadow(worldPos, N, L, light.spot.w, light.shape.x);
	else if (slot < float(HRL_MAX_SPOT_SHADOWS) + 0.5)
	{
		int s = int(slot) - 1;
		vec3 offsetPos = worldPos + N * 0.02;
		mat4 m = uView.spotViewProj[s];
		vec4 clip = m * vec4(offsetPos, 1.0);
		vec3 p = clip.xyz / clip.w;
		vec2 uv = p.xy * 0.5 + 0.5;
		if (SoftShadowsEnabled() && light.shape.x > 0.0 && p.z > 0.0 && p.z < 1.0 && all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0))))
		{
			float texel = uView.shadowInfo.x;
			PenumbraScale scale = PenumbraScale(0.5 * length(vec3(m[0][0], m[1][0], m[2][0])) / max(clip.w, 1e-3), 1.0,
				light.shape.x, SPOT_SHADOW_NEAR, SPOT_SHADOW_FAR);
			float search = clamp(light.shape.x * scale.perWorld * 2.0, 2.0 * texel, 24.0 * texel);
			shadow = SoftShadow(uShadowDepths, uShadowMaps, uv, float(HRL_MAX_CASCADES + s), p.z, light.spot.w, texel, search, 0.0, scale);
		}
		else shadow = SampleShadowLayer(clip, float(HRL_MAX_CASCADES + s), light.spot.w);
	}
	else if (slot > 9.5)
		shadow = PointShadow(int(slot + 0.5) - 10, light.position.xyz, worldPos, N, light.spot.w, light.shape.x);
	return mix(1.0, shadow, clamp(light.spot.z, 0.0, 1.0));
}

struct ShadedSurface
{
	vec3 position;      // shaded point
	vec3 shadowPosition; // origin of the shadow lookups / rays
	vec3 normal;
	vec3 baseColor;
	float roughness, metallic, specular, ao;
	vec3 emissive;
	float transmission; // light passing through thin surfaces (leaves, grass blades), 0..1
	float clearCoat, clearCoatRoughness; // varnish, car paint
};

// Colours of the metallic-roughness model.
vec3 SurfaceDiffuse(ShadedSurface s) { return s.baseColor * (1.0 - s.metallic); }
vec3 SurfaceF0(ShadedSurface s) { return mix(vec3(0.04) * clamp(s.specular, 0.0, 1.0), s.baseColor, s.metallic); }

// Light reflected from an environment: diffuse irradiance (/ pi) and radiance
// around the reflection, with multiple scattering compensation (Fdez-Aguera 2019).
vec3 IndirectBRDF(vec3 N, vec3 V, vec3 diffuseColor, vec3 F0, float roughness, vec3 irradiance, vec3 specularRadiance)
{
	float NdotV = max(dot(N, V), 1e-4);
	vec2 brdf = texture(uBrdfLut, vec2(NdotV, roughness)).rg;
	vec3 FssEss = F0 * brdf.x + brdf.y;
	float Ems = 1.0 - (brdf.x + brdf.y);
	vec3 Favg = F0 + (1.0 - F0) / 21.0;
	vec3 FmsEms = Ems * FssEss * Favg / (1.0 - Favg * Ems);
	vec3 kD = diffuseColor * (1.0 - FssEss - FmsEms);
	return FssEss * specularRadiance + (FmsEms + kD) * irradiance;
}

// Share of the fog colour at a distance from the camera.
float FogAmount(float d)
{
	if ((uView.counts.y & VIEW_FLAG_FOG) == 0u) return 0.0;
	return (uView.counts.y & VIEW_FLAG_FOG_EXP) != 0u
		? 1.0 - exp(-uView.fogParams.z * d)
		: clamp((d - uView.fogParams.x) / max(uView.fogParams.y - uView.fogParams.x, 1e-4), 0.0, 1.0);
}

// Direct lights, emission, debug views and fog. The indirect light is included
// only without HRL_GBUFFER (see indirect.frag).
vec3 ShadeSurface(ShadedSurface s)
{
	vec3 N = s.normal;
	vec3 V = normalize(uView.camPos.xyz - s.position);
	vec3 diffuseColor = SurfaceDiffuse(s);
	vec3 F0 = SurfaceF0(s);
	float roughness = clamp(s.roughness, 0.045, 1.0);
	float NdotV = max(dot(N, V), 1e-4);
	// Light that bounces between the microfacets is not lost (rough metals keep their energy).
	vec2 dfg = texture(uBrdfLut, vec2(NdotV, roughness)).rg;
	vec3 energy = 1.0 + F0 * (1.0 / max(dfg.x + dfg.y, 1e-3) - 1.0);
	float coatRoughness = clamp(s.clearCoatRoughness, 0.045, 1.0);

	vec3 color = vec3(0.0);
	vec3 ambient = vec3(0.0);
	bool firstDirectional = true;
	uint lightCount = uView.counts.x;
	for (uint i = 0u; i < lightCount; ++i)
	{
		Light light = lights[i];
		int type = int(light.position.w);
		if (type == LIGHT_SKY)
		{
#ifndef HRL_GBUFFER
			ambient += diffuseColor * light.color.rgb;
#endif
			continue;
		}
		vec3 L;
		float attenuation = 1.0;
		float dist = 1e4;
		if (type == LIGHT_DIRECTIONAL)
		{
			L = normalize(-light.direction.xyz);
			// Volumes of the participating media shadow the main directional light.
			if (firstDirectional) attenuation = HRL_MediaVisibility(s.position);
			firstDirectional = false;
		}
		else
		{
			vec3 toLight = light.position.xyz - s.position;
			dist = length(toLight);
			L = toLight / max(dist, 1e-4);
			attenuation = 1.0 / (1.0 + light.direction.w * dist * dist);
			if (type == LIGHT_SPOT)
				attenuation *= smoothstep(light.spot.y, light.spot.x, dot(L, normalize(-light.direction.xyz)));
		}
		float NdotL = dot(N, L);
		if (attenuation <= 1e-5 || (NdotL <= 0.0 && s.transmission <= 0.0)) continue;
		// Thin surfaces lit from behind are shadowed with the normal facing the light.
		vec3 shadowNormal = NdotL >= 0.0 ? N : -N;
		float shadow = LightShadow(light, s.shadowPosition, shadowNormal, L, dist);
		if (shadow <= 0.0) continue;
		vec3 radiance = light.color.rgb * attenuation * shadow;
		if (NdotL > 0.0)
		{
			// Sphere lights: the highlight has the size of the source (Karis 2013).
			float r = type == LIGHT_DIRECTIONAL ? 0.0 : clamp(light.shape.x / (3.0 * max(dist, 1e-3)), 0.0, 0.5);
			float lit = sqrt(clamp(roughness * roughness + r, 0.0, 1.0));
			vec3 lobe = EvalBRDF(N, V, L, diffuseColor, F0, lit, energy);
			if (s.clearCoat > 0.0)
			{
				float Fc = F_Schlick(max(dot(V, normalize(V + L)), 0.0), vec3(0.04)).x * s.clearCoat;
				lobe = lobe * (1.0 - Fc) + EvalSpecular(N, V, L, vec3(0.04), coatRoughness) * s.clearCoat;
			}
			color += lobe * radiance;
		}
		else color += diffuseColor * s.transmission * (-NdotL) * (1.0 / 3.14159265) * radiance;
	}

#ifndef HRL_GBUFFER
	// Forward path (translucent surfaces, particles, voxels): no screen space
	// information, the environment lights the surface directly.
	if ((uView.counts.y & VIEW_FLAG_IBL) != 0u)
	{
		vec3 irradiance = texture(uIrradiance, N).rgb;
		vec3 prefiltered = textureLod(uPrefiltered, reflect(-V, N), roughness * uView.envParams.x).rgb;
#ifdef HRL_RAY_QUERY
		// Ray traced light: a glass pane inside a room does not reflect the sky through the walls.
		if ((uView.counts.y & VIEW_FLAG_RAY_GI) != 0u)
		{
			vec3 origin = s.position + N * (0.002 + 0.002 * length(s.position - uView.camPos.xyz));
			prefiltered *= TraceShadow(origin, reflect(-V, N), 1e4);
			irradiance *= TraceShadow(origin, N, 1e4);
		}
#endif
		ambient += IndirectBRDF(N, V, diffuseColor, F0, roughness, irradiance, prefiltered) * uView.envParams.y;
		if (s.clearCoat > 0.0)
		{
			float Fc = F_Schlick(NdotV, vec3(0.04)).x * s.clearCoat;
			ambient = ambient * (1.0 - Fc) + textureLod(uPrefiltered, reflect(-V, N), coatRoughness * uView.envParams.x).rgb * Fc * uView.envParams.y;
		}
	}
	if (uView.giResolution.w > 0.5)
		ambient += diffuseColor * SampleProbeGI(s.position, N) * uView.giOrigin.w;
	if (uView.voxelLight.y > 0.5)
		ambient += diffuseColor * SampleVoxelLight(s.position);
#endif
	color += ambient * s.ao + s.emissive;

	uint debugView = uView.counts.z;
	if (debugView == 1u) color = s.baseColor;
	else if (debugView == 2u) color = N * 0.5 + 0.5;

	color = mix(color, uView.fogColor.rgb, FogAmount(length(uView.camPos.xyz - s.position)));
	// Participating media of the viewport (froxels written by render passes).
	if (HRL_MediaActive() && debugView == 0u) color = HRL_ApplyMedia(color, s.position);
	return color;
}

#ifdef HRL_GBUFFER
#include "gbuffer.glsl"
void WriteGBuffer(ShadedSurface s, out vec4 normal, out vec4 diffuse, out vec4 specular)
{
	// The debug views show a flat colour: no indirect light.
	bool lit = uView.counts.z == 0u;
	normal = vec4(OctEncode(s.normal), clamp(s.roughness, 0.045, 1.0), s.clearCoat);
	diffuse = lit ? vec4(SurfaceDiffuse(s), s.ao) : vec4(0.0);
	specular = lit ? vec4(SurfaceF0(s), clamp(s.clearCoatRoughness, 0.045, 1.0)) : vec4(0.0);
}
#endif

#endif
