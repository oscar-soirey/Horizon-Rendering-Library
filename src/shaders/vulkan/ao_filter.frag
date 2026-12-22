#version 460
// Edge-aware filter of the ambient occlusion: removes its noise without
// crossing the depth discontinuities.
layout(set = 2, binding = 0) uniform sampler2D uDepth;
layout(set = 2, binding = 1) uniform sampler2D uAO;
layout(push_constant) uniform Push { mat4 view; vec4 proj; vec4 rect; vec4 params; } pc;
layout(location = 0) in vec2 vUV;
layout(location = 0) out float outVisibility;

float ViewZ(float depth) { return pc.params.z > 0.5 ? (depth - pc.proj.w) / pc.proj.z : -pc.proj.w / (depth + pc.proj.z); }

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	float depth = texelFetch(uDepth, pixel, 0).r;
	if (depth <= 0.0) { outVisibility = 1.0; return; }
	float z = ViewZ(depth);
	// Slope of the surface: neighbours on the same plane are kept.
	float zx = abs(ViewZ(max(texelFetch(uDepth, pixel + ivec2(1, 0), 0).r, 1e-7)) - z);
	float zy = abs(ViewZ(max(texelFetch(uDepth, pixel + ivec2(0, 1), 0).r, 1e-7)) - z);
	float zx2 = abs(ViewZ(max(texelFetch(uDepth, pixel - ivec2(1, 0), 0).r, 1e-7)) - z);
	float zy2 = abs(ViewZ(max(texelFetch(uDepth, pixel - ivec2(0, 1), 0).r, 1e-7)) - z);
	float slope = max(min(zx, zx2), min(zy, zy2));
	ivec2 lo = ivec2(pc.rect.xy), hi = ivec2(pc.rect.xy + pc.rect.zw) - 1;
	float sum = 0.0, weights = 0.0;
	for (int y = -2; y <= 2; ++y)
		for (int x = -2; x <= 2; ++x)
		{
			ivec2 q = clamp(pixel + ivec2(x, y), lo, hi);
			float d = texelFetch(uDepth, q, 0).r;
			if (d <= 0.0) continue;
			float dz = abs(ViewZ(d) - z);
			float w = exp(-dz / (abs(z) * 0.002 + slope * 3.0 + 1e-4)) * (3.0 - max(abs(x), abs(y)));
			sum += texelFetch(uAO, q, 0).r * w;
			weights += w;
		}
	outVisibility = sum / max(weights, 1e-4);
}
