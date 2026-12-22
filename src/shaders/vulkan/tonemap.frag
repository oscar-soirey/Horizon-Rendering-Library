#version 460
// Tone mapping and the colour controls of the built-in post-process material
// (HRL_DEFAULT_POST_PROCESS_SHADER), with the same meaning as on OpenGL.
layout(set = 0, binding = 0) uniform sampler2D uScene;
layout(set = 0, binding = 1) uniform sampler2D uBloom;
layout(set = 0, binding = 2, std140) uniform Grading
{
	vec4 color;         // brightness, contrast, saturation, hue shift (degrees)
	vec4 tint;          // rgb, invert (0 / 1)
	vec4 vignette;      // strength, radius, softness, chromatic aberration (pixels)
	vec4 vignetteColor; // rgb, sharpen strength
	vec4 grain;         // strength, scale, time (s), fade amount
	vec4 fadeColor;     // rgb, 1 when any display control is active
	vec4 screen;        // image size in pixels, 1 / size
} uGrade;
layout(push_constant) uniform Push
{
	float exposure;     // stops
	uint encodeSRGB;    // 1 when the target is not an sRGB format
	float bloom;        // share of the blurred image, 0 : off
	uint toneMap;       // 0 : the image is only clamped (toneMappingEnabled = 0), 1 : ACES, 2 : AgX, 3 : neutral
} pc;
layout(set = 0, binding = 3) uniform sampler2D uExposure; // automatic exposure (1 texel)
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;

// ACES fitted (Stephen Hill): RRT + ODT approximation in linear sRGB.
const mat3 ACESInput = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
const mat3 ACESOutput = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);

vec3 RRTAndODTFit(vec3 v)
{
	vec3 a = v * (v + 0.0245786) - 0.000090537;
	vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
	return a / b;
}
// AgX (Troy Sobotka), analytic fit by Benjamin Wrensch: highlights lose their
// saturation progressively, as on film. Returns linear display values.
vec3 AgX(vec3 color)
{
	const mat3 inset = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
		0.0784335999999992, 0.878468636469772, 0.0784336, 0.0792237451477643, 0.0791661274605434, 0.879142973793104);
	const mat3 outset = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
		-0.0980208811401368, 1.15190312990417, -0.0980434501171241, -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
	vec3 v = clamp((log2(max(inset * color, vec3(1e-10))) + 12.47393) / (4.026069 + 12.47393), 0.0, 1.0);
	vec3 v2 = v * v, v4 = v2 * v2;
	v = 15.5 * v4 * v2 - 40.14 * v4 * v + 31.96 * v4 - 6.868 * v2 * v + 0.4298 * v2 + 0.1191 * v - 0.00232;
	// Contrast and saturation close to a photograph.
	float luma = dot(v, vec3(0.2126, 0.7152, 0.0722));
	v = pow(max(v, vec3(0.0)), vec3(1.1));
	v = max(mix(vec3(luma > 0.0 ? pow(luma, 1.1) : 0.0), v, 1.15), vec3(0.0));
	return pow(max(outset * v, vec3(0.0)), vec3(2.2));
}
// Khronos PBR neutral: keeps the base colours exactly (product visualisation).
vec3 Neutral(vec3 color)
{
	const float start = 0.8 - 0.04, desaturation = 0.15;
	float x = min(color.r, min(color.g, color.b));
	float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
	color -= offset;
	float peak = max(color.r, max(color.g, color.b));
	if (peak < start) return color;
	const float d = 1.0 - start;
	float newPeak = 1.0 - d * d / (peak + d - start);
	color *= newPeak / peak;
	float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
	return mix(color, vec3(newPeak), g);
}
vec3 Encode(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }
vec3 Decode(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }
float Hash12(vec2 p)
{
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

vec3 SceneColor(vec2 uv)
{
	vec3 c = texture(uScene, uv).rgb;
	if (pc.bloom > 0.0) c = mix(c, texture(uBloom, uv).rgb, pc.bloom);
	return c;
}

void main()
{
	vec2 uv = vUV;
	vec3 color;
	// Chromatic aberration: red and blue sampled apart from the centre.
	float aberration = uGrade.vignette.w;
	if (aberration > 0.0001)
	{
		vec2 centered = uv - 0.5;
		float len = length(centered);
		vec2 offset = (len > 0.0001 ? centered / len : vec2(0.0)) * aberration * uGrade.screen.zw;
		color = vec3(SceneColor(clamp(uv + offset, 0.0, 1.0)).r, SceneColor(uv).g, SceneColor(clamp(uv - offset, 0.0, 1.0)).b);
	}
	else color = SceneColor(uv);
	// Sharpening against the 4 neighbours.
	float sharpen = uGrade.vignetteColor.w;
	if (sharpen > 0.0001)
	{
		// On compressed values, within the range of the neighbours: no dark or
		// bright outline around the highlights.
		vec2 t = uGrade.screen.zw;
		float scale = exp2(pc.exposure) * uGrade.color.x * texelFetch(uExposure, ivec2(0), 0).r;
		vec3 c[5] = vec3[](color, SceneColor(uv + vec2(-t.x, 0.0)), SceneColor(uv + vec2(t.x, 0.0)),
			SceneColor(uv + vec2(0.0, -t.y)), SceneColor(uv + vec2(0.0, t.y)));
		vec3 lo = vec3(1.0), hi = vec3(0.0), sum = vec3(0.0);
		for (int i = 0; i < 5; ++i)
		{
			c[i] = max(c[i], vec3(0.0)) * scale;
			c[i] /= 1.0 + c[i];
			lo = min(lo, c[i]);
			hi = max(hi, c[i]);
			if (i > 0) sum += c[i] * 0.25;
		}
		vec3 sharp = clamp(c[0] + (c[0] - sum) * sharpen, lo, min(hi, vec3(0.9999)));
		color = sharp / (1.0 - sharp) / max(scale, 1e-6);
	}
	color *= exp2(pc.exposure) * uGrade.color.x * texelFetch(uExposure, ivec2(0), 0).r;
	if (pc.toneMap == 1u) color = ACESOutput * RRTAndODTFit(ACESInput * color);
	else if (pc.toneMap == 2u) color = AgX(color);
	else if (pc.toneMap == 3u) color = Neutral(color);
	color = clamp(color, 0.0, 1.0);

	// Display controls, applied to display values as on OpenGL.
	if (uGrade.fadeColor.w > 0.5)
	{
		vec3 d = Encode(color);
		d = (d - 0.5) * uGrade.color.y + 0.5;
		float luma = dot(d, vec3(0.2126, 0.7152, 0.0722));
		d = mix(vec3(luma), d, uGrade.color.z);
		if (abs(uGrade.color.w) > 0.0001)
		{
			float angle = radians(uGrade.color.w), c = cos(angle), s = sin(angle);
			const vec3 axis = vec3(0.57735027);
			d = d * c + cross(axis, d) * s + axis * dot(axis, d) * (1.0 - c);
		}
		d *= uGrade.tint.rgb;
		d = mix(d, 1.0 - d, uGrade.tint.w);
		if (uGrade.vignette.x > 0.0001)
		{
			float dist = length((uv - 0.5) * 2.0);
			float radius = max(uGrade.vignette.y, 0.0001), softness = max(uGrade.vignette.z, 0.0001);
			float mask = smoothstep(radius, radius + softness, dist);
			d = mix(d, uGrade.vignetteColor.rgb, clamp(mask * clamp(uGrade.vignette.x, 0.0, 1.0), 0.0, 1.0));
		}
		if (uGrade.grain.x > 0.0001)
		{
			vec2 grainUV = uv * max(uGrade.grain.y, 0.0001) * uGrade.screen.xy;
			d += (Hash12(grainUV + vec2(uGrade.grain.z * 17.13, uGrade.grain.z * 9.71)) - 0.5) * uGrade.grain.x;
		}
		d = mix(d, uGrade.fadeColor.rgb, clamp(uGrade.grain.w, 0.0, 1.0));
		color = Decode(clamp(d, 0.0, 1.0));
	}
	if (pc.encodeSRGB != 0u) color = Encode(color);
	outColor = vec4(color, 1.0);
}
