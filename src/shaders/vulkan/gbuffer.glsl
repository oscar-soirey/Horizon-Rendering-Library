// HRL Vulkan renderer - thin G-buffer written by the opaque surfaces along with
// their direct light (HRL_GBUFFER). The indirect light is added afterwards by
// indirect.frag, once ambient occlusion, reflections and global illumination
// are known. Formats: kGBufferFormats in vk_renderer_internal.h.
#ifndef HRL_GBUFFER_GLSL
#define HRL_GBUFFER_GLSL

vec2 OctEncode(vec3 n)
{
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	vec2 e = n.xy;
	if (n.z < 0.0) e = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
	return e;
}
vec3 OctDecode(vec2 e)
{
	vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	float t = max(-n.z, 0.0);
	n.xy += vec2(n.x >= 0.0 ? -t : t, n.y >= 0.0 ? -t : t);
	return normalize(n);
}

#ifdef HRL_GBUFFER
layout(location = 2) out vec4 outNormal;   // xy : octahedral normal, z : roughness, w : clear coat
layout(location = 3) out vec4 outDiffuse;  // rgb : diffuse colour, a : material ambient occlusion
layout(location = 4) out vec4 outSpecular; // rgb : F0, a : clear coat roughness
layout(location = 5) out vec2 outMotion;   // screen motion of the object alone (UV, previous - current)
#endif

#endif
