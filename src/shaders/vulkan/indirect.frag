#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
// Indirect light of the opaque surfaces, added to their direct light: sky
// lights, environment, probes and light of the voxels, or ray traced light when
// it is enabled (vk_ray_lighting.cpp).
#include "common.glsl"
#include "brdf.glsl"
layout(set = 1, binding = 0) uniform sampler2D uTextures[];
#include "material_alpha.glsl"
#include "lighting.glsl"
#include "gbuffer.glsl"
layout(set = 2, binding = 0) uniform sampler2D uDepth;     // reversed-Z
layout(set = 2, binding = 1) uniform sampler2D uNormal;
layout(set = 2, binding = 2) uniform sampler2D uDiffuse;
layout(set = 2, binding = 3) uniform sampler2D uSpecular;

layout(set = 2, binding = 4) uniform sampler2D uAO;        // screen space ambient occlusion
layout(set = 2, binding = 5) uniform sampler2D uRayDiffuse;    // half resolution, irradiance / pi
layout(set = 2, binding = 6) uniform sampler2D uRayGeometry;   // half resolution: normal, view depth
layout(set = 2, binding = 7) uniform sampler2D uRayReflection; // full resolution
layout(push_constant) uniform Push { vec4 params; } pc; // x : strength of the ray traced light, y : maximum roughness of the reflections

float Luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// Half resolution light brought to the pixel from the texels of its surface.
vec3 RayIrradiance(vec3 position, vec3 N)
{
	float z = max(-(uView.view * vec4(position, 1.0)).z, 1e-3);
	vec2 texel = gl_FragCoord.xy * 0.5 - 0.25; // texel i holds the pixel 2 i
	vec2 f = fract(texel);
	ivec2 base = ivec2(floor(texel)), size = textureSize(uRayDiffuse, 0);
	vec3 sum = vec3(0.0), nearest = vec3(0.0);
	float weights = 0.0, best = -1.0;
	for (int i = 0; i < 4; ++i)
	{
		ivec2 o = ivec2(i & 1, i >> 1);
		ivec2 q = clamp(base + o, ivec2(0), size - 1);
		vec4 g = texelFetch(uRayGeometry, q, 0);
		if (g.z <= 0.0) continue;
		vec3 light = texelFetch(uRayDiffuse, q, 0).rgb;
		float similar = exp(-abs(g.z - z) / (0.02 * z)) * pow(max(dot(OctDecode(g.xy), N), 0.0), 8.0);
		float w = ((o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) + 0.01) * similar;
		sum += light * w;
		weights += w;
		if (similar > best) { best = similar; nearest = light; }
	}
	return weights > 1e-4 ? sum / weights : nearest;
}

layout(location = 0) in vec2 vUV; // 0..1 over the viewport, origin top-left
layout(location = 0) out vec4 outColor;

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	float depth = texelFetch(uDepth, pixel, 0).r;
	vec4 diffuse = texelFetch(uDiffuse, pixel, 0);
	vec4 specular = texelFetch(uSpecular, pixel, 0);
	if (depth <= 0.0 || diffuse.rgb + specular.rgb == vec3(0.0)) discard;
	vec4 normal = texelFetch(uNormal, pixel, 0);
	vec4 p = uView.invViewProj * vec4(vUV.x * 2.0 - 1.0, 1.0 - vUV.y * 2.0, depth, 1.0);
	vec3 position = p.xyz / p.w;
	vec3 N = OctDecode(normal.xy);
	vec3 V = normalize(uView.camPos.xyz - position);
	float roughness = normal.z;

	// Light bounces inside the crevices of bright surfaces (Jimenez et al. 2016).
	float visibility = min(diffuse.a, textureLod(uAO, gl_FragCoord.xy / vec2(textureSize(uDepth, 0)), 0.0).r);
	vec3 a = 2.0404 * diffuse.rgb - 0.3324, b = -4.7951 * diffuse.rgb + 0.6417, c = 2.7552 * diffuse.rgb + 0.6903;
	vec3 diffuseAO = max(vec3(visibility), ((visibility * a + b) * visibility + c) * visibility);
	// Reflections are occluded in a narrower cone on smooth surfaces (Lagarde).
	float NdotV = max(dot(N, V), 1e-4);
	float specularAO = clamp(pow(NdotV + visibility, exp2(-16.0 * roughness - 1.0)) - 1.0 + visibility, 0.0, 1.0);

	bool ibl = (uView.counts.y & VIEW_FLAG_IBL) != 0u;
	bool rayGI = (uView.counts.y & VIEW_FLAG_RAY_GI) != 0u;
	vec3 R = reflect(-V, N);
	vec3 irradiance = ibl ? texture(uIrradiance, N).rgb * uView.envParams.y : vec3(0.0);
	vec3 radiance = ibl ? textureLod(uPrefiltered, R, roughness * uView.envParams.x).rgb * uView.envParams.y : vec3(0.0);
	vec3 coatRadiance = ibl && normal.w > 0.0 ? textureLod(uPrefiltered, R, specular.a * uView.envParams.x).rgb * uView.envParams.y : vec3(0.0);
	float environmentShare = 1.0;
	if (rayGI)
	{
		// The rays saw the sky, the lit surfaces and what hides them. The screen
		// space occlusion only adds the contacts lost by the filter.
		vec3 traced = RayIrradiance(position, N) * pc.params.x;
		environmentShare = clamp(Luminance(traced) / max(Luminance(irradiance), 1e-4), 0.0, 1.0);
		irradiance = traced;
		diffuseAO = sqrt(diffuseAO);
		// Without a reflection ray: the environment as far as it is visible, and
		// for rough surfaces the light around.
		radiance = mix(radiance * environmentShare, traced, smoothstep(0.35, 0.8, roughness));
		coatRadiance *= environmentShare;
	}
	else
	{
		for (uint i = 0u; i < uView.counts.x; ++i)
			if (int(lights[i].position.w) == LIGHT_SKY) irradiance += lights[i].color.rgb;
		if (uView.giResolution.w > 0.5) irradiance += SampleProbeGI(position, N) * uView.giOrigin.w;
	}
	if ((uView.counts.y & VIEW_FLAG_REFLECTIONS) != 0u)
	{
		vec4 reflection = texelFetch(uRayReflection, pixel, 0);
		float share = 1.0 - smoothstep(pc.params.y - 0.15, pc.params.y, roughness);
		radiance = mix(radiance, reflection.rgb, share);
		specularAO = mix(specularAO, 1.0, share);
	}

	vec3 color = IndirectBRDF(N, V, diffuse.rgb * diffuseAO, specular.rgb, roughness, irradiance, radiance * specularAO);
	if (normal.w > 0.0)
	{
		float Fc = F_Schlick(NdotV, vec3(0.04)).x * normal.w;
		color = color * (1.0 - Fc) + coatRadiance * Fc * specularAO;
	}
	if (uView.voxelLight.y > 0.5) color += diffuse.rgb * diffuseAO * SampleVoxelLight(position);

	// Seen through the same fog and media as the direct light.
	color *= 1.0 - FogAmount(length(uView.camPos.xyz - position));
	if (HRL_MediaActive()) color *= HRL_SampleMedia(position).a;
	outColor = vec4(color, 0.0);
}
