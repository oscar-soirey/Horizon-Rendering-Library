// HRL example: a living room lit by the sun through its windows, with scanned
// models (glTF, physically based materials). See examples/common/example_app.hpp
// for the options and the controls.
//
//   python examples/fetch_assets.py       (once: downloads the models)
//   hrl_vulkan_pbr
//   hrl_vulkan_pbr --screenshot room.png --size 1920 1080
#include "../common/example_app.hpp"

using namespace example;

namespace
{
// Room: x -3..3, z -2.5..2.5, 2.8 high, two windows in the wall x = -3.
constexpr float kX = 3.f, kZ = 2.5f, kHeight = 2.8f, kWall = 0.25f;

void BuildRoom(HRL_id scene)
{
	const HRL_id plaster = TextureMaterial("white_plaster_02", 0.5f);
	HRL_MaterialSetVec3(plaster, "TintColor", 0.92f, 0.89f, 0.84f);
	const HRL_id accent = TextureMaterial("white_plaster_02", 0.5f);
	HRL_MaterialSetVec3(accent, "TintColor", 0.20f, 0.27f, 0.25f);
	const HRL_id parquet = TextureMaterial("herringbone_parquet", 0.55f);
	const HRL_id paint = ColorMaterial(0.86f, 0.85f, 0.82f, 0.35f); // window frames, skirting

	MeshData floor;
	floor.Box(-kX, -0.1f, -kZ, kX, 0.f, kZ);
	floor.Create(scene, parquet);

	MeshData walls;
	walls.Box(-kX - kWall, kHeight, -kZ - kWall, kX + kWall, kHeight + kWall, kZ + kWall); // ceiling
	walls.Box(kX, 0.f, -kZ - kWall, kX + kWall, kHeight, kZ + kWall);
	walls.Box(-kX - kWall, 0.f, kZ, kX + kWall, kHeight, kZ + kWall);
	// Wall of the windows: openings z -1.9..-0.4 and 0.4..1.9, y 0.5..2.4.
	walls.Box(-kX - kWall, 0.f, -kZ - kWall, -kX, 0.5f, kZ + kWall);
	walls.Box(-kX - kWall, 2.4f, -kZ - kWall, -kX, kHeight, kZ + kWall);
	walls.Box(-kX - kWall, 0.5f, -kZ - kWall, -kX, 2.4f, -1.9f);
	walls.Box(-kX - kWall, 0.5f, -0.4f, -kX, 2.4f, 0.4f);
	walls.Box(-kX - kWall, 0.5f, 1.9f, -kX, 2.4f, kZ + kWall);
	walls.Create(scene, plaster);

	MeshData back; // dark wall behind the furniture
	back.Box(-kX - kWall, 0.f, -kZ - kWall, kX + kWall, kHeight, -kZ);
	back.Create(scene, accent);

	MeshData trim;
	for (float side : {-1.f, 1.f})
	{
		const float z0 = side < 0.f ? -1.9f : 0.4f, z1 = z0 + 1.5f, x0 = -kX - 0.16f, x1 = -kX - 0.09f;
		trim.Box(x0, 0.5f, z0, x1, 0.57f, z1);
		trim.Box(x0, 2.33f, z0, x1, 2.4f, z1);
		trim.Box(x0, 0.57f, z0, x1, 2.33f, z0 + 0.07f);
		trim.Box(x0, 0.57f, z1 - 0.07f, x1, 2.33f, z1);
		trim.Box(x0 + 0.01f, 0.57f, (z0 + z1) * 0.5f - 0.03f, x1 - 0.01f, 2.33f, (z0 + z1) * 0.5f + 0.03f);
		trim.Box(x0 + 0.015f, 1.62f, z0 + 0.07f, x1 - 0.015f, 1.66f, z1 - 0.07f);
		trim.Box(-kX - 0.09f, 0.47f, z0 - 0.05f, -kX + 0.06f, 0.5f, z1 + 0.05f); // sill
	}
	trim.Box(-kX, 0.f, -kZ, kX, 0.1f, -kZ + 0.018f);
	trim.Box(-kX, 0.f, kZ - 0.018f, kX, 0.1f, kZ);
	trim.Box(kX - 0.018f, 0.f, -kZ, kX, 0.1f, kZ);
	trim.Box(-kX, 0.f, -kZ, -kX + 0.018f, 0.1f, kZ);
	trim.Create(scene, paint);
}

void Place(HRL_id scene, const char* name, float x, float y, float z, float yaw = 0.f, float scale = 1.f, const char* only = "")
{
	HRL_GLTFModel* model = LoadModel(name);
	if (!model) return;
	if (std::string(name) == "potted_plant_02") SetLeafMaterial(model, name, 1);
	PlaceModel(scene, model, x, y, z, yaw, scale, only);
	HRL_FreeGLTF(model);
}

void Build(App& app)
{
	CreateScene(app, "kloofendal_48d_partly_cloudy_puresky", 55.f);
	app.camera.x = 2.35f; app.camera.y = 1.3f; app.camera.z = 1.95f;
	app.camera.pitch = -7.f; app.camera.yaw = -142.f;

	const HRL_id sun = HRL_CreateLight(app.scene, HRL_DIRECTIONAL_LIGHT);
	HRL_SetLightRotation(sun, -32.f, 24.f, 0.f);
	HRL_SetLightColor(sun, 1.f, 0.92f, 0.80f);
	HRL_SetLightIntensity(sun, 22.f);
	HRL_SetLightCastShadows(sun, HRL_TRUE);
	HRL_SetLightShadowResolution(sun, 4096);
	HRL_Vulkan_SetShadowDistance(14.f);

	BuildRoom(app.scene);
	Place(app.scene, "vintage_cabinet_01", 1.2f, 0.f, -2.15f);
	Place(app.scene, "ArmChair_01", -1.25f, 0.f, -1.35f, 28.f);
	Place(app.scene, "ArmChair_01", 0.35f, 0.f, 1.05f, 160.f);
	Place(app.scene, "modern_coffee_table_01", -0.45f, 0.f, -0.25f, 90.f);
	Place(app.scene, "side_table_01", -2.15f, 0.f, -2.05f);
	Place(app.scene, "desk_lamp_arm_01", -2.15f, 0.55f, -2.08f, 120.f);
	Place(app.scene, "potted_plant_02", -2.45f, 0.f, 0.05f, 40.f);
	Place(app.scene, "marble_bust_01", 0.72f, 1.02f, -2.12f, 20.f, 0.7f);
	Place(app.scene, "tea_set_01", -0.3f, 0.39f, -0.25f, 0.f);
	Place(app.scene, "Camera_01", -0.85f, 0.39f, -0.2f, 150.f);
	Place(app.scene, "fancy_picture_frame_01", -1.25f, 1.55f, -2.48f, 0.f, 1.5f);
	Place(app.scene, "Ukulele_01", -0.55f, 0.f, -2.3f, 0.f, 1.3f);
	Place(app.scene, "ceramic_vase_01", 2.6f, 0.f, -0.9f, 0.f, 1.5f);
	Place(app.scene, "ceramic_vase_02", 2.55f, 0.f, -0.5f, 0.f, 1.2f);

	HRL_MaterialSetInt(app.post, "autoExposure", 1);
	HRL_MaterialSetInt(app.post, "toneMapper", 1); // AgX
	HRL_MaterialSetFloat(app.post, "exposure", 0.3f);
	HRL_MaterialSetFloat(app.post, "bloomStrength", 0.35f);
	HRL_MaterialSetFloat(app.post, "sharpenStrength", 0.35f);
}
} // namespace

int main(int argc, char** argv) { return Run(argc, argv, "HRL Vulkan - Living room", Build); }
