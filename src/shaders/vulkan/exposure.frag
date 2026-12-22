#version 460
// Automatic exposure: histogram of the luminance of the image (logarithmic,
// centre weighted). The darkest and brightest parts are ignored, and the eye
// adapts over time. Output: 1 texel, exposure multiplier.
layout(set = 0, binding = 0) uniform sampler2D uScene;
layout(set = 0, binding = 1) uniform sampler2D uPrevious;
layout(push_constant) uniform Push
{
	vec4 params; // x : adaptation of this frame (1 : immediate), y, z : exposure limits (stops), w : noise
} pc;
layout(location = 0) out vec4 outExposure;

const int BINS = 64;
const float MIN_LOG = -14.0, MAX_LOG = 12.0;

void main()
{
	float bins[BINS];
	for (int i = 0; i < BINS; ++i) bins[i] = 0.0;
	float total = 0.0;
	const int N = 48;
	vec2 jitter = fract(vec2(0.7548776662, 0.5698402910) * pc.params.w);
	for (int y = 0; y < N; ++y)
		for (int x = 0; x < N; ++x)
		{
			vec2 uv = (vec2(x, y) + jitter) / float(N);
			float l = dot(textureLod(uScene, uv, 0.0).rgb, vec3(0.2126, 0.7152, 0.0722));
			if (!(l > 1e-5)) continue; // no light at all: not exposed for
			vec2 d = uv - 0.5;
			float w = exp(-dot(d, d) * 3.0);
			float bin = clamp((log2(l) - MIN_LOG) / (MAX_LOG - MIN_LOG), 0.0, 1.0) * float(BINS - 1);
			bins[int(bin)] += w * (1.0 - fract(bin));
			bins[min(int(bin) + 1, BINS - 1)] += w * fract(bin);
			total += w;
		}
	float previous = texelFetch(uPrevious, ivec2(0), 0).r;
	if (total <= 0.0) { outExposure = vec4(pc.params.x >= 1.0 ? 1.0 : previous); return; }
	// Mean between the 45th and the 92nd percentile.
	float low = total * 0.45, high = total * 0.92, seen = 0.0, sum = 0.0, weight = 0.0;
	for (int i = 0; i < BINS; ++i)
	{
		float a = max(seen, low), b = min(seen + bins[i], high);
		if (b > a) { sum += (b - a) * (MIN_LOG + (MAX_LOG - MIN_LOG) * float(i) / float(BINS - 1)); weight += b - a; }
		seen += bins[i];
	}
	float target = log2(0.18) - sum / max(weight, 1e-4);
	target = clamp(target, pc.params.y, pc.params.z);
	float current = pc.params.x >= 1.0 ? target : mix(log2(max(previous, 1e-6)), target, pc.params.x);
	outExposure = vec4(exp2(current));
}
