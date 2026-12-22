// Physically based rendering on Vulkan: glTF import, packed materials, ray
// traced global illumination and reflections, automatic exposure, tone mapping
// operators, depth of field, soft shadows, motion vectors with TAA.
#include "test_common.h"

#include <hrl_vulkan.h>

#include <algorithm>
#include <fstream>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

namespace
{
struct Image
{
	int w = 0, h = 0;
	std::vector<unsigned char> px;
	double Mean(int x0, int y0, int x1, int y1, int channel) const
	{
		double sum = 0.0;
		for (int y = y0; y < y1; ++y)
			for (int x = x0; x < x1; ++x) sum += px[((size_t)y * w + x) * 4 + channel];
		return sum / std::max((x1 - x0) * (y1 - y0), 1);
	}
};

Image Shot(HRL_id scene, const char* path, int frames)
{
	Frames(frames);
	HRL_BeginFrame();
	HRL_TakeScreenshot(scene, path);
	HRL_EndFrame();
	Frames(3);
	Image img;
	int c = 0;
	unsigned char* data = stbi_load(path, &img.w, &img.h, &c, 4);
	if (data) img.px.assign(data, data + (size_t)img.w * img.h * 4);
	stbi_image_free(data);
	CHECK(!img.px.empty());
	return img;
}

HRL_id Material(float r, float g, float b, float roughness, float metallic)
{
	const HRL_id m = HRL_CreateMaterial(HRL_MESH_3D_SHADER);
	HRL_MaterialSetVec3(m, "TintColor", r, g, b);
	HRL_MaterialSetInt(m, "RoughnessUseValue", 1);
	HRL_MaterialSetFloat(m, "RoughnessValue", roughness);
	HRL_MaterialSetInt(m, "MetallicUseValue", 1);
	HRL_MaterialSetFloat(m, "MetallicValue", metallic);
	return m;
}

// A unit square in the XY plane (counter-clockwise, facing +Z), scaled and moved by its node.
const char* kSquare = R"({
 "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
 "nodes": [{"name": "root", "translation": [0, 1, 0], "children": [1]}, {"name": "square", "mesh": 0, "scale": [2, 2, 2]}],
 "materials": [{"pbrMetallicRoughness": {"baseColorFactor": [1, 0, 0, 1], "metallicFactor": 0, "roughnessFactor": 0.25}, "alphaMode": "MASK", "alphaCutoff": 0.5}],
 "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1, "material": 0}]}],
 "accessors": [{"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3"}, {"bufferView": 1, "componentType": 5123, "count": 6, "type": "SCALAR"}],
 "bufferViews": [{"buffer": 0, "byteLength": 48}, {"buffer": 0, "byteOffset": 48, "byteLength": 12}],
 "buffers": [{"byteLength": 60, "uri": "data:application/octet-stream;base64,AAAAvwAAAL8AAAAAAAAAPwAAAL8AAAAAAAAAPwAAAD8AAAAAAAAAvwAAAD8AAAAAAAABAAIAAAACAAMA"}]
})";

void TestGLTF()
{
	std::ofstream("hrl_test_square.gltf") << kSquare;
	HRL_GLTFModel* model = HRL_LoadGLTF("hrl_test_square.gltf");
	CHECK(model != nullptr);
	if (!model) return;
	CHECK(HRL_GetGLTFPrimitiveCount(model) == 1);
	HRL_GLTFPrimitive p{};
	CHECK(HRL_GetGLTFPrimitive(model, 0, &p) == HRL_TRUE);
	CHECK(p.vertex_count == 4 && p.index_count == 6 && std::string(p.name) == "square");
	CHECK(std::abs(p.vertices[0].position[0] + 1.f) < 1e-5f && std::abs(p.vertices[0].position[1]) < 1e-5f); // scale, then parent
	CHECK(std::abs(p.vertices[0].normal[2] - 1.f) < 1e-5f); // computed from the triangles
	float lo[3], hi[3];
	CHECK(HRL_GetGLTFBounds(model, lo, hi) == HRL_TRUE);
	CHECK(std::abs(hi[1] - 2.f) < 1e-5f && std::abs(lo[1]) < 1e-5f);
	HRL_FreeGLTF(model);
	// Broken files are reported, not crashed on.
	const int errors = g_errors;
	for (const char* text : {"", "{}", "{\"asset\":{\"version\":\"2.0\"}}",
		"{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":9}}]}]}"})
	{
		std::ofstream("hrl_test_broken.gltf") << text;
		CHECK(HRL_LoadGLTF("hrl_test_broken.gltf") == nullptr);
	}
	CHECK(HRL_LoadGLTF("does_not_exist.gltf") == nullptr);
	CHECK(g_errors == errors + 5);
	g_errors = errors;
}
} // namespace

int main()
{
	HRL_RegisterErrorCallback(OnError);
	HRL_Init(HRL_VULKAN);
	HRL_InitContext(160, 120, nullptr);
	if (g_errors) { std::fprintf(stderr, "Vulkan initialisation failed\n"); return 1; }
	const bool rt = HRL_Vulkan_IsRayTracingSupported() != 0;
	std::printf("GPU: %s, ray tracing: %s\n", HRL_Vulkan_GetDeviceName(), rt ? "yes" : "no");
	std::printf("glTF error reports are expected below\n");
	TestGLTF();
	HRL_Vulkan_SetAntiAliasing(HRL_VULKAN_AA_TAA);

	// White ground, red wall on the left, a sun that lights both, no sky light.
	const HRL_id scene = HRL_CreateScene(HRL_FALSE);
	const HRL_id camera = HRL_CreateCamera(scene, HRL_PERSPECTIVE);
	HRL_SetCameraPerspectiveFov(camera, 60.f);
	HRL_SetCameraLocation(camera, 0.f, 2.f, 6.f);
	HRL_SetCameraRotation(camera, -15.f, -90.f, 0.f);
	const HRL_id viewport = HRL_CreateViewport(scene, camera, 0.f, 0.f, 1.f, 1.f);
	const HRL_id sun = HRL_CreateLight(scene, HRL_DIRECTIONAL_LIGHT);
	HRL_SetLightRotation(sun, -40.f, 180.f, 0.f); // travels towards -X
	HRL_SetLightIntensity(sun, 3.f);
	HRL_SetLightCastShadows(sun, HRL_TRUE);
	HRL_SetLightSize(sun, 2.f);
	const HRL_id ground = AddMesh(scene, MakeGround(10.f), Material(0.8f, 0.8f, 0.8f, 0.9f, 0.f), 0.f, 0.f, 0.f);
	(void)ground;
	const HRL_id wall = AddMesh(scene, MakeGround(3.f), Material(0.9f, 0.03f, 0.03f, 0.9f, 0.f), -2.f, 1.5f, 0.f);
	HRL_SetMeshRotation(wall, 0.f, 0.f, -90.f); // faces +X
	const HRL_id mirror = AddMesh(scene, MakeSphere(0.8f, 24, 32), Material(1.f, 1.f, 1.f, 0.05f, 1.f), 1.6f, 0.8f, 0.f);
	const HRL_id post = HRL_CreateMaterial(HRL_DEFAULT_POST_PROCESS_SHADER);
	HRL_MaterialSetFloat(post, "bloomStrength", 0.f);
	HRL_CreatePostProcess(viewport, post, 0);

	const Image direct = Shot(scene, "hrl_test_pbr_direct.png", 12);
	CHECK(HRL_IsGlobalIlluminationMethodSupported(HRL_GI_RAY_TRACING) == (rt ? HRL_TRUE : HRL_FALSE));
	// ---- Global illumination: the ground next to the wall turns red ----
	if (rt)
	{
		HRL_Vulkan_SetRayTracedShadows(HRL_TRUE);
		HRL_SetGlobalIlluminationMethod(scene, HRL_GI_RAY_TRACING);
		HRL_SetGlobalIlluminationEnabled(scene, HRL_TRUE);
		const Image gi = Shot(scene, "hrl_test_pbr_gi.png", 32);
		// Ground in front of the wall: x 45..65, y 85..100.
		const double before = direct.Mean(45, 85, 65, 100, 0) - direct.Mean(45, 85, 65, 100, 1);
		const double after = gi.Mean(45, 85, 65, 100, 0) - gi.Mean(45, 85, 65, 100, 1);
		std::printf("red over green on the ground: %.1f -> %.1f\n", before, after);
		CHECK(after > before + 3.0);
		// The mirror ball had nothing to reflect: it now shows the lit ground and the wall.
		const double dark = direct.Mean(98, 60, 112, 78, 0), lit = gi.Mean(98, 60, 112, 78, 0);
		std::printf("mirror: %.1f -> %.1f\n", dark, lit);
		CHECK(lit > dark + 20.0);
		// Moving objects, viewport changes: validation only.
		for (int i = 0; i < 4; ++i)
		{
			HRL_SetMeshLocation(mirror, 1.6f - 0.2f * (float)i, 0.8f, 0.f);
			HRL_SetMeshLocation(mirror, 1.6f - 0.25f * (float)i, 0.8f, 0.f); // twice in a frame
			Frames(1);
		}
		HRL_ResizeSceneTexture(scene, 131, 97);
		Frames(3);
		HRL_VulkanRenderSettings s;
		HRL_Vulkan_GetRenderSettings(&s);
		s.reflections = 0;
		HRL_Vulkan_SetRenderSettings(&s);
		Frames(2);
		s.reflections = 1;
		HRL_Vulkan_SetRenderSettings(&s);
		HRL_ResizeSceneTexture(scene, 160, 120);
	}

	// ---- Automatic exposure: the same image for lights 64 times apart ----
	HRL_MaterialSetInt(post, "autoExposure", 1);
	HRL_MaterialSetFloat(post, "exposureSpeed", 1000.f);
	const Image normal = Shot(scene, "hrl_test_pbr_exposure.png", 24);
	HRL_SetLightIntensity(sun, 192.f);
	const Image bright = Shot(scene, "hrl_test_pbr_exposure_bright.png", 40);
	const double a = normal.Mean(20, 90, 140, 118, 1), b = bright.Mean(20, 90, 140, 118, 1);
	std::printf("exposed ground: %.1f, 64 times more light: %.1f\n", a, b);
	CHECK(a > 60.0 && a < 250.0 && std::abs(a - b) < 14.0);
	HRL_SetLightIntensity(sun, 3.f);
	HRL_MaterialSetInt(post, "autoExposure", 0);

	// ---- Tone mapping operators and depth of field ----
	for (int mapper = 0; mapper < 3; ++mapper)
	{
		HRL_MaterialSetInt(post, "toneMapper", mapper);
		const Image m = Shot(scene, "hrl_test_pbr_tone.png", 8);
		const double g = m.Mean(60, 100, 100, 118, 1);
		std::printf("tone mapper %d: %.1f\n", mapper, g);
		CHECK(g > 60.0 && g < 254.0);
	}
	const Image sharp = Shot(scene, "hrl_test_pbr_sharp.png", 8);
	HRL_MaterialSetFloat(post, "focusDistance", 1.f);
	HRL_MaterialSetFloat(post, "fStop", 0.15f); // the image is only 120 pixels high
	const Image blurred = Shot(scene, "hrl_test_pbr_dof.png", 8);
	auto contrast = [](const Image& i)
	{
		double sum = 0.0;
		for (int y = 40; y < 100; ++y)
			for (int x = 1; x < i.w; ++x)
			{
				// Squared: a blurred edge has the same total change, spread over more pixels.
				const double d = (double)i.px[((size_t)y * i.w + x) * 4] - (double)i.px[((size_t)y * i.w + x - 1) * 4];
				sum += d * d;
			}
		return sum;
	};
	std::printf("edges: %.0f sharp, %.0f out of focus\n", contrast(sharp), contrast(blurred));
	CHECK(contrast(blurred) < contrast(sharp) * 0.8);

	HRL_Shutdown();
	std::printf("%d errors, %d failures\n", g_errors, g_failures);
	return g_errors || g_failures ? 1 : 0;
}
