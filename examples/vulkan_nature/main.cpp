// HRL example: a forest clearing made of scanned plants, rocks and dead wood
// (glTF models). See examples/common/example_app.hpp for the options and the
// controls.
//
//   * a landscape with continuous LOD and a scanned ground material;
//   * trees, ferns, shrubs, stones: foliage culled and LOD-selected on the GPU,
//     impostors far away, wind;
//   * procedural grass around the camera, that bends under it;
//   * sun with soft shadows through the leaves, ray traced light under the trees.
//
//   python examples/fetch_assets.py       (once: downloads the models)
//   hrl_vulkan_nature
#include "../common/example_app.hpp"

using namespace example;

namespace
{
uint32_t Hash(uint32_t x)
{
	x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
	return x;
}
float Hash2(int x, int y) { return (float)(Hash((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u) & 0xFFFFFF) / 16777215.f; }
float ValueNoise(float x, float y)
{
	const int ix = (int)std::floor(x), iy = (int)std::floor(y);
	float fx = x - (float)ix, fy = y - (float)iy;
	fx = fx * fx * (3.f - 2.f * fx);
	fy = fy * fy * (3.f - 2.f * fy);
	const float a = Hash2(ix, iy), b = Hash2(ix + 1, iy), c = Hash2(ix, iy + 1), d = Hash2(ix + 1, iy + 1);
	return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
float Fbm(float x, float y, int octaves)
{
	float sum = 0.f, amplitude = 0.5f;
	for (int o = 0; o < octaves; ++o)
	{
		sum += amplitude * ValueNoise(x, y);
		x = x * 2.03f + 17.f;
		y = y * 2.03f - 9.f;
		amplitude *= 0.5f;
	}
	return sum;
}

constexpr int kSamples = 513;
constexpr float kSize = 384.f;

// Soft hills around a clearing at the origin.
std::vector<float> MakeHeights()
{
	std::vector<float> h((size_t)kSamples * kSamples);
	for (int z = 0; z < kSamples; ++z)
		for (int x = 0; x < kSamples; ++x)
		{
			const float wx = ((float)x / (kSamples - 1) - 0.5f) * kSize, wz = ((float)z / (kSamples - 1) - 0.5f) * kSize;
			const float d = std::sqrt(wx * wx + wz * wz);
			const float hills = Fbm(wx / 70.f + 5.f, wz / 70.f, 5) * 16.f * std::clamp((d - 10.f) / 60.f, 0.f, 1.f);
			h[(size_t)z * kSamples + x] = hills + Fbm(wx / 6.f, wz / 6.f, 4) * 0.7f;
		}
	return h;
}

float Ground(HRL_id land, float x, float z)
{
	float y = 0.f;
	HRL_GetLandscapeHeightAt(land, x, z, &y);
	return y;
}

struct Kind { float density, minScale, maxScale, spacing, slope, sink, tilt, align; HRL_uint seed; };
void Scatter(HRL_id foliage, HRL_id land, const Kind& k)
{
	HRL_FoliageScatter s = HRL_DefaultFoliageScatter();
	s.density = k.density;
	s.min_scale = k.minScale;
	s.max_scale = k.maxScale;
	s.min_spacing = k.spacing;
	s.max_slope = k.slope;
	s.sink = k.sink;
	s.random_tilt = k.tilt;
	s.align_to_normal = k.align;
	s.seed = k.seed;
	HRL_ScatterFoliage(foliage, land, &s);
}

void Build(App& app)
{
	CreateScene(app, "kloofendal_48d_partly_cloudy_puresky", 50.f);
	app.speed = 3.f;
	const HRL_id sun = HRL_CreateLight(app.scene, HRL_DIRECTIONAL_LIGHT);
	HRL_SetLightRotation(sun, -30.f, 38.f, 0.f);
	HRL_SetLightColor(sun, 1.f, 0.90f, 0.74f);
	HRL_SetLightIntensity(sun, 14.f);
	HRL_SetLightCastShadows(sun, HRL_TRUE);
	HRL_SetLightShadowResolution(sun, 4096);
	HRL_Vulkan_SetShadowDistance(90.f);
	HRL_SetFogEnabled(app.scene, HRL_TRUE);
	HRL_SetFogMode(app.scene, HRL_FOG_EXPONENTIAL);
	HRL_SetFogColor(app.scene, 0.34f, 0.42f, 0.52f);
	HRL_SetFogDensity(app.scene, 0.0018f);

	const std::vector<float> heights = MakeHeights();
	const HRL_id land = HRL_CreateLandscapeFromHeights(app.scene, heights.data(), kSamples, kSamples);
	HRL_SetLandscapeSize(land, kSize, kSize);
	HRL_SetLandscapeUVScale(land, kSize / 2.6f, kSize / 2.6f);
	const HRL_id soil = TextureMaterial("brown_mud_leaves_01");
	HRL_MaterialSetVec3(soil, "TintColor", 0.85f, 0.80f, 0.70f);
	HRL_SetLandscapeMaterial(land, soil);

	const HRL_id grass = HRL_CreateGrass(land);
	HRL_SetGrassDensity(grass, 500.f);
	HRL_SetGrassBladeSize(grass, 0.17f, 0.009f, 0.75f);
	HRL_SetGrassColors(grass, 0.022f, 0.032f, 0.010f, 0.13f, 0.155f, 0.045f);
	HRL_SetGrassDistance(grass, 35.f);
	HRL_SetGrassMaxSlope(grass, 32.f);
	HRL_SetGrassCastShadows(grass, HRL_FALSE);

	// ---- Trees ----
	if (HRL_GLTFModel* model = LoadModel("island_tree_02"))
	{
		SetLeafMaterial(model, "island_tree_02", 1, 0.6f);
		const HRL_id trees = FoliageFromModel(app.scene, model);
		HRL_SetFoliageDrawDistance(trees, 380.f);
		HRL_SetFoliageLODDistance(trees, 9.f);
		HRL_SetFoliageImpostorDistance(trees, 36.f);
		HRL_SetFoliageWindResponse(trees, 0.35f);
		Scatter(trees, land, {0.016f, 2.0f, 3.4f, 4.5f, 30.f, 0.1f, 4.f, 0.f, 4});
		HRL_EraseFoliage(trees, 0.f, 0.f, 9.f); // the clearing
		HRL_FreeGLTF(model);
	}
	// ---- Undergrowth: every plant of the scans is a kind of its own ----
	if (HRL_GLTFModel* model = LoadModel("fern_02"))
	{
		SetLeafMaterial(model, "fern_02", 0, 0.6f);
		const char* nodes[4] = {"fern_02_a", "fern_02_b", "fern_02_c", "fern_02_d"};
		for (HRL_uint i = 0; i < 4; ++i)
		{
			const HRL_id ferns = FoliageFromModel(app.scene, model, nodes[i]);
			HRL_SetFoliageDrawDistance(ferns, 60.f);
			HRL_SetFoliageLODDistance(ferns, 12.f);
			HRL_SetFoliageImpostorDistance(ferns, 0.f);
			Scatter(ferns, land, {0.09f, 0.9f, 1.8f, 0.6f, 40.f, 0.01f, 8.f, 0.7f, 20 + i});
			HRL_EraseFoliage(ferns, 0.f, 0.f, 2.5f);
		}
		HRL_FreeGLTF(model);
	}
	if (HRL_GLTFModel* model = LoadModel("shrub_02"))
	{
		SetLeafMaterial(model, "shrub_02", 0, 0.6f);
		const char* nodes[2] = {"shrub_02_a", "shrub_02_c"};
		for (HRL_uint i = 0; i < 2; ++i)
		{
			const HRL_id shrubs = FoliageFromModel(app.scene, model, nodes[i]);
			HRL_SetFoliageDrawDistance(shrubs, 120.f);
			HRL_SetFoliageLODDistance(shrubs, 16.f);
			HRL_SetFoliageImpostorDistance(shrubs, 0.f);
			Scatter(shrubs, land, {0.012f, 0.6f, 1.1f, 2.f, 35.f, 0.03f, 6.f, 0.4f, 40 + i});
			HRL_EraseFoliage(shrubs, 0.f, 0.f, 5.f);
		}
		HRL_FreeGLTF(model);
	}
	// ---- Stones ----
	if (HRL_GLTFModel* model = LoadModel("rock_moss_set_01"))
	{
		const char* nodes[3] = {"rock_moss_set_01_rock01", "rock_moss_set_01_rock03", "rock_moss_set_01_rock05"};
		for (HRL_uint i = 0; i < 3; ++i)
		{
			const HRL_id rocks = FoliageFromModel(app.scene, model, nodes[i]);
			HRL_SetFoliageWindResponse(rocks, 0.f);
			HRL_SetFoliageDrawDistance(rocks, 150.f);
			HRL_SetFoliageImpostorDistance(rocks, 0.f);
			Scatter(rocks, land, {0.012f, 0.4f, 1.3f, 2.f, 60.f, 0.08f, 25.f, 1.f, 60 + i});
		}
		HRL_FreeGLTF(model);
	}
	// ---- Placed by hand in the clearing ----
	auto place = [&](const char* name, float x, float z, float yaw, float scale, float sink, float pitch = 0.f, float roll = 0.f)
	{
		if (HRL_GLTFModel* model = LoadModel(name))
		{
			PlaceModel(app.scene, model, x, Ground(land, x, z) - sink, z, yaw, scale, "", pitch, roll);
			HRL_FreeGLTF(model);
		}
	};
	place("boulder_01", 1.9f, -2.2f, 30.f, 1.0f, 0.12f);
	place("namaqualand_boulder_02", -3.6f, -4.6f, 15.f, 1.3f, 0.15f);
	place("dead_tree_trunk_02", -1.1f, -1.4f, 24.f, 0.85f, 0.08f, 0.f, 2.f);
	place("tree_stump_01", 3.6f, -5.6f, 80.f, 1.0f, 0.05f);

	HRL_SetWind(app.scene, 1.f, 0.4f, 0.25f, 0.5f);
	app.camera.x = 0.6f; app.camera.z = 4.2f;
	app.camera.y = Ground(land, app.camera.x, app.camera.z) + 1.25f;
	app.camera.pitch = -6.f; app.camera.yaw = -96.f;
	// The walker bends the plants, and does not go through the ground.
	app.update = [&app, land](float)
	{
		float y = 0.f;
		if (!HRL_GetLandscapeHeightAt(land, app.camera.x, app.camera.z, &y)) return;
		app.camera.y = std::max(app.camera.y, y + 0.4f);
		HRL_SetFoliageInteractor(app.scene, 0, app.camera.x, y, app.camera.z, 0.6f);
	};

	HRL_MaterialSetInt(app.post, "autoExposure", 1);
	HRL_MaterialSetInt(app.post, "toneMapper", 1); // AgX
	HRL_MaterialSetFloat(app.post, "exposure", 0.1f);
	HRL_MaterialSetFloat(app.post, "bloomStrength", 0.4f);
	HRL_MaterialSetFloat(app.post, "sharpenStrength", 0.3f);
}
} // namespace

int main(int argc, char** argv) { return Run(argc, argv, "HRL Vulkan - Forest", Build); }
