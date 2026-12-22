// HRL Vulkan renderer - data shared by every scene shader.
// Must match the structures of src/backend/vulkan/vk_renderer.cpp.
#ifndef HRL_COMMON_GLSL
#define HRL_COMMON_GLSL

#define HRL_MAX_CASCADES 4
#define HRL_MAX_SPOT_SHADOWS 4
#define HRL_MAX_POINT_SHADOWS 4

#define LIGHT_POINT 0
#define LIGHT_DIRECTIONAL 1
#define LIGHT_SPOT 2
#define LIGHT_SKY 3

#define VIEW_FLAG_IBL 1u
#define VIEW_FLAG_RT_SHADOWS 2u
#define VIEW_FLAG_FOG 4u
#define VIEW_FLAG_FOG_EXP 8u
#define VIEW_FLAG_SOFT_SHADOWS 16u
#define VIEW_FLAG_RAY_GI 32u          // ray traced diffuse light (indirect.frag)
#define VIEW_FLAG_REFLECTIONS 64u     // traced reflections

// Near and far planes of the spot and point light shadow maps.
#define SPOT_SHADOW_NEAR 0.1
#define SPOT_SHADOW_FAR 100.0
#define POINT_SHADOW_NEAR 0.05
#define POINT_SHADOW_FAR 100.0

#define MAT_ROUGHNESS_VALUE 1u
#define MAT_METALLIC_VALUE 2u
#define MAT_SPECULAR_VALUE 4u
#define MAT_OPACITY_VALUE 8u
#define MAT_ROUGHNESS_INVERT 16u
#define MAT_ALPHA_INVERT 32u
#define MAT_ROUGHNESS_G 64u  // roughness in the green channel (packed AO / roughness / metallic)
#define MAT_METALLIC_B 128u  // metallic in the blue channel

layout(set = 0, binding = 0, std140) uniform ViewData
{
	mat4 viewProj;
	mat4 view;
	mat4 invViewProj;
	vec4 camPos;          // w : time (s)
	vec4 viewportSize;    // xy : pixels, zw : 1 / pixels
	mat4 cascadeViewProj[HRL_MAX_CASCADES];
	vec4 cascadeSplits;   // view-space distance where each cascade ends
	mat4 spotViewProj[HRL_MAX_SPOT_SHADOWS];
	vec4 shadowInfo;      // x : shadow map texel size, y : cascade blend range, z : point shadow texel size
	vec4 fogColor;
	vec4 fogParams;       // x : start, y : end, z : density
	vec4 envParams;       // x : specular mip count - 1, y : intensity
	uvec4 counts;         // x : light count, y : VIEW_FLAG_*, z : debug view, w : interactor count
	vec4 wind;            // xy : direction (x, z), z : strength, w : gustiness
	vec4 interactors[16]; // xyz : centre, w : radius (foliage / grass bending)
	mat4 pointViewProj[HRL_MAX_POINT_SHADOWS * 6]; // cube faces of the point light shadow maps
	vec4 giOrigin;        // probe volume (HRL_GI_DDGI): xyz origin, w strength
	vec4 giSpacing;       // xyz : distance between probes
	vec4 giResolution;    // xyz : probes per axis, w : 1 when the volume is active
	vec4 voxelLightRegion; // light of the emissive voxels: xy world min, zw 1 / world size
	vec4 voxelLight;       // x : falloff (world), y : 1 when the light field is active
	vec4 mediaParams;      // participating media (media.glsl): x max distance, y exponent, z 1 when active, w 1 with a visibility volume
	mat4 prevViewProj;     // previous frame, without the anti-aliasing jitter
	vec4 frameInfo;        // x : frame number when the image is accumulated over time (0 otherwise)
} uView;

struct Instance
{
	mat4 model;
	mat4 normalMatrix;
	uvec4 ids;            // x : material index, y : object id, z : INSTANCE_*
	mat4 prevModel;       // transform of the previous frame (INSTANCE_MOVED)
};
// Sprite: the UV region (min u, min v, max u, max v) is in normalMatrix[3].
#define INSTANCE_SPRITE 1u
// Tint of the instance in ids.w (RGBA8): mesh particles.
#define INSTANCE_TINT 2u
// The transform changed since the previous frame: motion vectors.
#define INSTANCE_MOVED 4u
layout(set = 0, binding = 1, std430) readonly buffer Instances { Instance instances[]; };

struct Material
{
	vec4 baseColor;       // rgb : tint, a : base alpha
	vec4 emissive;        // rgb : linear radiance
	vec4 params;          // roughness, metallic, specular, opacity
	uvec4 tex0;           // albedo, normal, roughness, metallic
	uvec4 tex1;           // ao, alpha, specular, emissive
	uvec4 flags;          // x : MAT_*, y : first parameter of a custom shader
	vec4 detail;          // x : normal strength, y : clear coat, z : clear coat roughness, w : UV scale
	vec4 factors;         // x : roughness, y : metallic (multiply the textures), z : light passing through thin surfaces
};
layout(set = 0, binding = 2, std430) readonly buffer Materials { Material materials[]; };

struct Light
{
	vec4 position;        // xyz, w : type
	vec4 direction;       // xyz : direction the light travels, w : attenuation
	vec4 color;           // rgb : color * intensity, a : shadow slot (-1 none, 0 cascades, 1.. spot, 9 ray traced, 10.. point)
	vec4 spot;            // cos inner, cos outer, shadow strength, shadow bias
	vec4 shape;           // x : size of the source: tangent of the angular diameter (directional), radius in world units (others)
};
layout(set = 0, binding = 3, std430) readonly buffer Lights { Light lights[]; };

#endif
