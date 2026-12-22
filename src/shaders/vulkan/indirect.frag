#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
// Indirect light of the opaque surfaces, added to their direct light: sky
// lights, environment, probes and light of the voxels, read from the G-buffer.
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

	vec3 color = vec3(0.0);
	for (uint i = 0u; i < uView.counts.x; ++i)
		if (int(lights[i].position.w) == LIGHT_SKY) color += diffuse.rgb * diffuseAO * lights[i].color.rgb;
	if ((uView.counts.y & VIEW_FLAG_IBL) != 0u)
	{
		vec3 irradiance = texture(uIrradiance, N).rgb;
		vec3 prefiltered = textureLod(uPrefiltered, reflect(-V, N), roughness * uView.envParams.x).rgb;
		color += IndirectBRDF(N, V, diffuse.rgb * diffuseAO, specular.rgb, roughness, irradiance, prefiltered * specularAO) * uView.envParams.y;
		if (normal.w > 0.0)
		{
			float Fc = F_Schlick(NdotV, vec3(0.04)).x * normal.w;
			color = color * (1.0 - Fc) + textureLod(uPrefiltered, reflect(-V, N), specular.a * uView.envParams.x).rgb * Fc * specularAO * uView.envParams.y;
		}
	}
	if (uView.giResolution.w > 0.5) color += diffuse.rgb * diffuseAO * SampleProbeGI(position, N) * uView.giOrigin.w;
	if (uView.voxelLight.y > 0.5) color += diffuse.rgb * diffuseAO * SampleVoxelLight(position);

	// Seen through the same fog and media as the direct light.
	color *= 1.0 - FogAmount(length(uView.camPos.xyz - position));
	if (HRL_MediaActive()) color *= HRL_SampleMedia(position).a;
	outColor = vec4(color, 0.0);
}
