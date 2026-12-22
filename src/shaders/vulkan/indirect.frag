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

	vec3 color = vec3(0.0);
	for (uint i = 0u; i < uView.counts.x; ++i)
		if (int(lights[i].position.w) == LIGHT_SKY) color += diffuse.rgb * lights[i].color.rgb;
	if ((uView.counts.y & VIEW_FLAG_IBL) != 0u)
	{
		vec3 irradiance = texture(uIrradiance, N).rgb;
		vec3 prefiltered = textureLod(uPrefiltered, reflect(-V, N), roughness * uView.envParams.x).rgb;
		color += IndirectBRDF(N, V, diffuse.rgb, specular.rgb, roughness, irradiance, prefiltered) * uView.envParams.y;
	}
	if (uView.giResolution.w > 0.5) color += diffuse.rgb * SampleProbeGI(position, N) * uView.giOrigin.w;
	if (uView.voxelLight.y > 0.5) color += diffuse.rgb * SampleVoxelLight(position);
	color *= diffuse.a;

	// Seen through the same fog and media as the direct light.
	color *= 1.0 - FogAmount(length(uView.camPos.xyz - position));
	if (HRL_MediaActive()) color *= HRL_SampleMedia(position).a;
	outColor = vec4(color, 0.0);
}
