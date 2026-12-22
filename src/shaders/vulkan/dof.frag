#version 460
// Depth of field of a thin lens: every pixel gathers the neighbours whose
// circle of confusion covers it.
layout(set = 0, binding = 0) uniform sampler2D uScene;
layout(set = 0, binding = 1) uniform sampler2D uDepth; // reversed-Z
layout(push_constant) uniform Push
{
	vec4 rect;  // viewport, pixels
	vec4 lens;  // x : focus distance, y : circle of confusion scale (pixels), z : maximum radius (pixels), w : 1 : orthographic
	vec4 proj;  // P[2][2], P[3][2], 1 / image size
} pc;
layout(location = 0) out vec4 outColor;

const int SAMPLES = 56;

float ViewDepth(ivec2 p)
{
	float d = max(texelFetch(uDepth, p, 0).r, 1e-7);
	return pc.lens.w > 0.5 ? (pc.proj.y - d) / pc.proj.x : pc.proj.y / (d + pc.proj.x);
}
// Signed radius: negative in front of the focus.
float Radius(float depth) { return clamp(pc.lens.y * (1.0 - pc.lens.x / depth), -pc.lens.z, pc.lens.z); }

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	ivec2 lo = ivec2(pc.rect.xy), hi = ivec2(pc.rect.xy + pc.rect.zw) - 1;
	float depth = ViewDepth(pixel), radius = Radius(depth);
	vec3 center = texelFetch(uScene, pixel, 0).rgb;
	// Highlights keep their brightness in the blur, bounded.
	vec3 sum = center;
	float weights = 1.0;
	for (int i = 1; i < SAMPLES; ++i)
	{
		float r = sqrt((float(i) + 0.5) / float(SAMPLES)) * pc.lens.z;
		float a = float(i) * 2.39996323;
		ivec2 q = clamp(pixel + ivec2(round(r * vec2(cos(a), sin(a)))), lo, hi);
		float d = ViewDepth(q), s = Radius(d);
		// What is behind the pixel does not spread over it more than it is blurred itself.
		float reach = d > depth ? min(abs(s), abs(radius)) : abs(s);
		float w = smoothstep(r - 1.0, r + 1.0, reach) / max(reach * reach, 1.0) * max(radius * radius, 1.0);
		vec3 c = texelFetch(uScene, q, 0).rgb;
		sum += c * min(w, 4.0);
		weights += min(w, 4.0);
	}
	outColor = vec4(sum / weights, 1.0);
}
