#version 460
#extension GL_GOOGLE_include_directive : require
// Half resolution geometry of the ray traced passes, kept for the next frame:
// xy : octahedral normal, z : view depth (0 : sky).
#include "common.glsl"
#include "gbuffer.glsl"
layout(set = 2, binding = 0) uniform sampler2D uDepth;
layout(set = 2, binding = 1) uniform sampler2D uNormal;
layout(push_constant) uniform Push { vec4 rect; vec4 size; vec4 params; } pc;
layout(location = 0) out vec4 outGeometry;

void main()
{
	ivec2 pixel = min(ivec2(gl_FragCoord.xy) * 2, ivec2(pc.rect.xy + pc.rect.zw) - 1);
	float depth = texelFetch(uDepth, pixel, 0).r;
	if (depth <= 0.0) { outGeometry = vec4(0.0); return; }
	vec2 uv = (vec2(pixel) + 0.5 - pc.rect.xy) / pc.rect.zw;
	vec4 p = uView.invViewProj * vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
	outGeometry = vec4(texelFetch(uNormal, pixel, 0).xy, max(-(uView.view * vec4(p.xyz / p.w, 1.0)).z, 1e-3), 0.0);
}
