#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
// Albedo (premultiplied by coverage) and local normal + roughness of a part.
#include "common.glsl"
layout(set = 1, binding = 0) uniform sampler2D uTextures[];
#include "material_alpha.glsl"
layout(push_constant) uniform Push { vec4 right, up, dir, center; uint material; } pc;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec2 vUV;
layout(location = 2) in vec3 vTangent;
layout(location = 3) in vec3 vBitangent;
layout(location = 0) out vec4 outAlbedo;
layout(location = 1) out vec4 outNormal;

void main()
{
	Material mat = materials[pc.material];
	vec2 uv = vUV * mat.detail.w;
#ifdef HRL_ALPHA_TEST
	// A leaf is smaller than a pixel here: its small mips are mixed with the
	// background of the texture (grey plants), so the detailed ones are read.
	// The mips of the atlas average the leaves afterwards.
	vec4 albedo = textureLod(uTextures[nonuniformEXT(mat.tex0.x * 2u + 1u)], uv, 1.0);
	if (MaterialAlphaLod(mat, uv, albedo.a) < 0.5) discard;
#else
	vec4 albedo = texture(uTextures[nonuniformEXT(mat.tex0.x * 2u + 1u)], uv);
#endif
	vec3 N = normalize(vNormal);
	if (!gl_FrontFacing) N = -N;
	vec3 nt = texture(uTextures[nonuniformEXT(mat.tex0.y * 2u)], uv).xyz * 2.0 - 1.0;
	vec3 T = vTangent - N * dot(N, vTangent);
	if (dot(T, T) > 1e-8)
	{
		T = normalize(T);
		vec3 B = cross(N, T);
		if (dot(B, vBitangent) < 0.0) B = -B;
		N = normalize(T * nt.x + B * nt.y + N * nt.z);
	}
	float roughness = MaterialRoughness(mat, texture(uTextures[nonuniformEXT(mat.tex0.z * 2u)], uv));
	outAlbedo = vec4(albedo.rgb * mat.baseColor.rgb, 1.0);
	outNormal = vec4(N * 0.5 + 0.5, clamp(roughness, 0.0, 1.0));
}
