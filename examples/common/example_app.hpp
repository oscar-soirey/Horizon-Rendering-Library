// Shared by the Vulkan examples: window or off-screen loop, fly camera, models
// and textures of examples/assets (see examples/fetch_assets.py).
//
// Options of every example:
//   --screenshot out.png   renders off-screen and writes a PNG
//   --size W H   --frames N   --camera X Y Z PITCH YAW
//   --no-rt                without ray tracing
//   --bench                prints the mean time of a frame
// Controls: right mouse button + mouse to look, W A S D to move, Q / E down / up,
// Shift to move faster, R toggles ray tracing, P takes a screenshot, Escape quits.
#ifndef HRL_EXAMPLE_APP_HPP
#define HRL_EXAMPLE_APP_HPP

#include <hrl.h>
#include <hrl_vulkan.h>

#ifdef HRL_EXAMPLE_HAS_GLFW
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
// vulkan.h is not needed: the handles cross the HRL API as opaque values.
extern "C" int glfwCreateWindowSurface(void* instance, GLFWwindow* window, const void* allocator, void* surface);
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#ifdef _WIN32
// windows.h is not included: its macros (near, far, min...) would reach the examples.
extern "C" __declspec(dllimport) unsigned long __stdcall GetModuleFileNameW(void* module, wchar_t* path, unsigned long size);
#endif

#ifndef HRL_EXAMPLE_ASSETS
#define HRL_EXAMPLE_ASSETS "assets"
#endif

namespace example
{
constexpr float kPi = 3.14159265358979f;
inline int g_errors = 0;

inline void OnError(HRL_EError code, HRL_ESeverity severity, const char* detail)
{
	std::fprintf(stderr, "[HRL %s] %s: %s\n", HRL_SeverityEnumToString(severity), HRL_ErrorEnumToString(code), detail ? detail : "");
	if (severity == HRL_SEVERITY_ERROR || severity == HRL_SEVERITY_FATAL) ++g_errors;
}

struct Options
{
	int width = 1600, height = 900;
	std::string screenshot;
	int frames = 0;       // 0: until the window is closed (48 off-screen: the image converges)
	bool rayTracing = true;
	bool bench = false;
	bool cameraSet = false;
};

struct Camera
{
	HRL_id id = HRL_INVALID_ID;
	float x = 0.f, y = 1.6f, z = 0.f, pitch = 0.f, yaw = -90.f;
	void Apply() const
	{
		HRL_SetCameraLocation(id, x, y, z);
		HRL_SetCameraRotation(id, pitch, yaw, 0.f);
	}
};

struct App
{
	Options options;
	HRL_id scene = HRL_INVALID_ID, viewport = HRL_INVALID_ID, post = HRL_INVALID_ID;
	Camera camera;
	float speed = 2.f;                        // units per second
	std::function<void(float)> update;        // called every frame with the time step
};

// ---- Assets --------------------------------------------------------------------
inline std::filesystem::path ExecutableFolder()
{
	std::error_code error;
#ifdef _WIN32
	std::vector<wchar_t> path(32768);
	const unsigned long length = GetModuleFileNameW(nullptr, path.data(), (unsigned long)path.size());
	if (length > 0 && length < path.size()) return std::filesystem::path(std::wstring(path.data(), length)).parent_path();
#elif defined(__linux__)
	const std::filesystem::path path = std::filesystem::read_symlink("/proc/self/exe", error);
	if (!error) return path.parent_path();
#endif
	return std::filesystem::current_path(error);
}

// Folder of the models. The program may have been built on another machine: it is
// looked for around the executable and the working directory first, then in the
// sources it was built from. The variable HRL_EXAMPLE_ASSETS chooses another one.
inline const std::string& AssetFolder()
{
	static const std::string folder = []
	{
		namespace fs = std::filesystem;
		std::error_code error;
		std::vector<fs::path> candidates;
		if (const char* chosen = std::getenv("HRL_EXAMPLE_ASSETS")) candidates.push_back(chosen);
		for (fs::path at : {ExecutableFolder(), fs::current_path(error)})
			for (int level = 0; level < 6 && !at.empty(); ++level)
			{
				candidates.insert(candidates.end(), {at / "assets", at / "examples" / "assets", at});
				if (at == at.parent_path()) break;
				at = at.parent_path();
			}
		candidates.push_back(HRL_EXAMPLE_ASSETS);
		for (const fs::path& c : candidates)
			if (fs::is_directory(c / "models", error) && fs::is_directory(c / "textures", error) && fs::is_directory(c / "hdri", error))
				return c.string();
		return std::string();
	}();
	return folder;
}

inline std::string AssetPath(const std::string& name) { return AssetFolder() + "/" + name; }

inline bool AssetsAvailable()
{
	if (!AssetFolder().empty() && std::ifstream(AssetPath("hdri/kloofendal_48d_partly_cloudy_puresky.hdr"))) return true;
	const std::string here = ExecutableFolder().string();
	std::fprintf(stderr,
		"The models of the examples are missing. Download them once with\n"
		"    python fetch_assets.py          (next to the program, or examples/fetch_assets.py in the sources)\n"
		"The folder \"assets\" (hdri, models, textures) is expected in\n    %s\n"
		"or in a folder above it; the environment variable HRL_EXAMPLE_ASSETS can name another one.\n", here.c_str());
	return false;
}

inline HRL_id LoadTexture(const std::string& name)
{
	std::ifstream f(AssetPath(name), std::ios::binary);
	const std::vector<char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	if (data.empty()) { std::fprintf(stderr, "cannot read %s\n", AssetPath(name).c_str()); return HRL_INVALID_ID; }
	return HRL_CreateTexture(data.data(), data.size());
}

inline HRL_GLTFModel* LoadModel(const std::string& name)
{
	return HRL_LoadGLTF(AssetPath("models/" + name + "/" + name + ".gltf").c_str());
}

// Leaves: the opacity of the Poly Haven plants is a separate map (alpha.jpg).
// `transmission`: light passing through the leaves.
inline void SetLeafMaterial(const HRL_GLTFModel* model, const std::string& name, size_t primitive, float transmission = 0.5f)
{
	HRL_GLTFPrimitive p;
	if (!HRL_GetGLTFPrimitive(model, primitive, &p)) return;
	HRL_MaterialSetTexture(p.material, HRL_T_ALPHA, LoadTexture("models/" + name + "/alpha.jpg"));
	HRL_MaterialSetInt(p.material, "OpacityUseValue", 0);
	HRL_MaterialSetBool(p.material, HRL_MATERIAL_PARAM_TRANSLUCENT, HRL_FALSE);
	HRL_MaterialSetBool(p.material, HRL_MATERIAL_PARAM_TWO_SIDED, HRL_TRUE);
	HRL_MaterialSetFloat(p.material, HRL_MATERIAL_PARAM_TRANSMISSION, transmission);
}

// Foliage kind made of a model, or of one of its nodes.
inline HRL_id FoliageFromModel(HRL_id scene, const HRL_GLTFModel* model, const std::string& only = "")
{
	const HRL_id foliage = HRL_CreateFoliage(scene);
	HRL_GLTFPrimitive p;
	for (size_t i = 0; i < HRL_GetGLTFPrimitiveCount(model); ++i)
		if (HRL_GetGLTFPrimitive(model, i, &p) && (only.empty() || only == p.name))
			HRL_AddFoliageMesh(foliage, p.vertices, p.vertex_count, p.indices, p.index_count, p.material);
	return foliage;
}

// Places a model on the ground at (x, y, z), turned around the vertical axis (degrees).
// `only`: name of the node to take, empty for the whole model.
inline std::vector<HRL_id> PlaceModel(HRL_id scene, const HRL_GLTFModel* model, float x, float y, float z, float yaw = 0.f, float scale = 1.f,
	const std::string& only = "", float pitch = 0.f, float roll = 0.f)
{
	std::vector<HRL_id> out;
	HRL_GLTFPrimitive p;
	for (size_t i = 0; i < HRL_GetGLTFPrimitiveCount(model); ++i)
	{
		if (!HRL_GetGLTFPrimitive(model, i, &p) || (!only.empty() && only != p.name)) continue;
		const HRL_id mesh = HRL_CreateMesh3D(scene, p.vertices, p.vertex_count, p.indices, p.index_count);
		HRL_SetMeshMaterial(mesh, p.material);
		HRL_SetMeshLocation(mesh, x, y, z);
		HRL_SetMeshRotation(mesh, pitch, yaw, roll);
		HRL_SetMeshScale(mesh, scale, scale, scale);
		out.push_back(mesh);
	}
	return out;
}

// Material of a texture set of examples/assets/textures (diffuse, normal, AO + roughness + metallic).
inline HRL_id TextureMaterial(const std::string& name, float uvScale = 1.f)
{
	const HRL_id m = HRL_CreateMaterial(HRL_MESH_3D_SHADER);
	HRL_MaterialSetTexture(m, HRL_T_ALBEDO, LoadTexture("textures/" + name + "/diff.jpg"));
	HRL_MaterialSetTexture(m, HRL_T_NORMAL, LoadTexture("textures/" + name + "/nor_gl.jpg"));
	const HRL_id arm = LoadTexture("textures/" + name + "/arm.jpg");
	HRL_MaterialSetTexture(m, HRL_T_AMBIENT_OCCLUSION, arm);
	HRL_MaterialSetTexture(m, HRL_T_ROUGHNESS, arm);
	HRL_MaterialSetTexture(m, HRL_T_METALLIC, arm);
	HRL_MaterialSetInt(m, HRL_MATERIAL_PARAM_PACKED_ORM, 1);
	HRL_MaterialSetFloat(m, HRL_MATERIAL_PARAM_UV_SCALE, uvScale);
	return m;
}

inline HRL_id ColorMaterial(float r, float g, float b, float roughness, float metallic = 0.f)
{
	const HRL_id m = HRL_CreateMaterial(HRL_MESH_3D_SHADER);
	HRL_MaterialSetVec3(m, "TintColor", r, g, b);
	HRL_MaterialSetInt(m, "RoughnessUseValue", 1);
	HRL_MaterialSetFloat(m, "RoughnessValue", roughness);
	HRL_MaterialSetInt(m, "MetallicUseValue", 1);
	HRL_MaterialSetFloat(m, "MetallicValue", metallic);
	return m;
}

// ---- Geometry -------------------------------------------------------------------
struct MeshData
{
	std::vector<HRL_Vertex3D> vertices;
	std::vector<HRL_uint> indices;

	// Box between two corners; texture coordinates in world units.
	void Box(float x0, float y0, float z0, float x1, float y1, float z1)
	{
		const float lo[3] = {x0, y0, z0}, hi[3] = {x1, y1, z1};
		for (int axis = 0; axis < 3; ++axis)
			for (int side = 0; side < 2; ++side)
			{
				// Tangent u and bitangent v with u x v = outward normal.
				int u = (axis + 1) % 3, v = (axis + 2) % 3;
				if (axis != 1) std::swap(u, v); // walls: v is vertical
				if (axis == 0) { u = 2; v = 1; }
				if (axis == 2) { u = 0; v = 1; }
				if (axis == 1) { u = 0; v = 2; }
				float n[3] = {}, t[3] = {}, b[3] = {};
				n[axis] = side ? 1.f : -1.f;
				b[v] = axis == 1 ? -n[1] : 1.f;
				// t = b x n
				t[0] = b[1] * n[2] - b[2] * n[1];
				t[1] = b[2] * n[0] - b[0] * n[2];
				t[2] = b[0] * n[1] - b[1] * n[0];
				const HRL_uint base = (HRL_uint)vertices.size();
				for (int c = 0; c < 4; ++c)
				{
					const bool right = c == 1 || c == 2, up = c >= 2;
					HRL_Vertex3D p{};
					p.position[axis] = side ? hi[axis] : lo[axis];
					p.position[u] = (right == (t[u] > 0.f)) ? hi[u] : lo[u];
					p.position[v] = (up == (b[v] > 0.f)) ? hi[v] : lo[v];
					for (int k = 0; k < 3; ++k) { p.normal[k] = n[k]; p.tangent[k] = t[k]; p.bitangent[k] = b[k]; }
					p.uv[0] = p.position[u] * t[u];
					p.uv[1] = p.position[v] * b[v];
					vertices.push_back(p);
				}
				indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
			}
	}

	HRL_id Create(HRL_id scene, HRL_id material) const
	{
		const HRL_id mesh = HRL_CreateMesh3D(scene, vertices.data(), vertices.size(), indices.data(), indices.size());
		HRL_SetMeshMaterial(mesh, material);
		return mesh;
	}
};

// ---- Scene ----------------------------------------------------------------------
// Scene, camera, viewport and a post-process material, with an HDR sky that also lights the scene.
inline void CreateScene(App& app, const std::string& sky, float fov)
{
	app.scene = HRL_CreateScene(HRL_TRUE);
	app.camera.id = HRL_CreateCamera(app.scene, HRL_PERSPECTIVE);
	HRL_SetCameraPerspectiveFov(app.camera.id, fov);
	HRL_SetCameraNearPlane(app.camera.id, 0.05f);
	HRL_SetCameraFarPlane(app.camera.id, 2000.f);
	app.viewport = HRL_CreateViewport(app.scene, app.camera.id, 0.f, 0.f, 1.f, 1.f);
	app.post = HRL_CreateMaterial(HRL_DEFAULT_POST_PROCESS_SHADER);
	HRL_CreatePostProcess(app.viewport, app.post, 0);
	if (!sky.empty()) HRL_SetSkySphereTexture(app.scene, LoadTexture("hdri/" + sky + ".hdr"));
	HRL_SetSkySphereEnabled(app.scene, HRL_TRUE);
	HRL_SetEnvironmentMappingEnabled(app.scene, HRL_TRUE);
}

// ---- Main loop --------------------------------------------------------------------
inline bool ParseOptions(int argc, char** argv, App& app)
{
	Options& opt = app.options;
	for (int i = 1; i < argc; ++i)
	{
		const std::string a = argv[i];
		if (a == "--screenshot" && i + 1 < argc) opt.screenshot = argv[++i];
		else if (a == "--size" && i + 2 < argc) { opt.width = std::atoi(argv[++i]); opt.height = std::atoi(argv[++i]); }
		else if (a == "--frames" && i + 1 < argc) opt.frames = std::atoi(argv[++i]);
		else if (a == "--no-rt") opt.rayTracing = false;
		else if (a == "--bench") opt.bench = true;
		else if (a == "--camera" && i + 5 < argc)
		{
			float* v[5] = {&app.camera.x, &app.camera.y, &app.camera.z, &app.camera.pitch, &app.camera.yaw};
			for (float* p : v) *p = (float)std::atof(argv[++i]);
			opt.cameraSet = true;
		}
		else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return false; }
	}
	if (opt.width >= 16 && opt.height >= 16 && opt.frames >= 0) return true;
	std::fprintf(stderr, "invalid size or frame count\n");
	return false;
}

// Ray traced shadows, global illumination and reflections, or shadow maps and environment light.
inline void SetRayTracing(const App& app, bool enabled)
{
	HRL_Vulkan_SetRayTracedShadows(enabled ? HRL_TRUE : HRL_FALSE);
	HRL_SetGlobalIlluminationMethod(app.scene, enabled ? HRL_GI_RAY_TRACING : HRL_GI_NONE);
	HRL_SetGlobalIlluminationEnabled(app.scene, enabled ? HRL_TRUE : HRL_FALSE);
}

inline void Start(App& app, const std::function<void(App&)>& build)
{
	std::printf("GPU: %s | hardware ray tracing: %s\n", HRL_Vulkan_GetDeviceName(), HRL_Vulkan_IsRayTracingSupported() ? "yes" : "no");
	HRL_Vulkan_SetAntiAliasing(HRL_VULKAN_AA_TAA);
	const Camera chosen = app.camera;
	build(app);
	if (app.options.cameraSet) { const HRL_id id = app.camera.id; app.camera = chosen; app.camera.id = id; }
	app.camera.Apply();
	HRL_WaitForAllAsyncResources();
	SetRayTracing(app, app.options.rayTracing && HRL_Vulkan_IsRayTracingSupported());
}

inline int RunOffscreen(App& app, const std::function<void(App&)>& build)
{
	const Options& opt = app.options;
	HRL_RegisterErrorCallback(OnError);
	HRL_Init(HRL_VULKAN);
	HRL_InitContext((HRL_uint)opt.width, (HRL_uint)opt.height, nullptr);
	if (g_errors) return 1;
	Start(app, build);
	const int frames = opt.frames > 0 ? opt.frames : 48;
	auto begin = std::chrono::steady_clock::now();
	for (int i = 0; i < frames; ++i)
	{
		if (i == 4) begin = std::chrono::steady_clock::now(); // first frames: loading
		if (app.update) app.update(1.f / 60.f);
		app.camera.Apply();
		HRL_BeginFrame();
		if (i == frames - 1 && !opt.screenshot.empty()) HRL_TakeScreenshot(app.scene, opt.screenshot.c_str());
		HRL_EndFrame();
	}
	if (opt.bench && frames > 4)
		std::printf("%.2f ms per frame\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() / (frames - 4));
	HRL_Shutdown(); // pending screenshots are written here at the latest
	if (!opt.screenshot.empty()) std::printf("wrote %s\n", opt.screenshot.c_str());
	return g_errors ? 1 : 0;
}

#ifdef HRL_EXAMPLE_HAS_GLFW
inline int CreateSurface(void* instance, void* surfaceOut, void* user)
{
	return glfwCreateWindowSurface(instance, static_cast<GLFWwindow*>(user), nullptr, surfaceOut);
}

inline int RunWindow(const char* title, App& app, const std::function<void(App&)>& build)
{
	const Options& opt = app.options;
	if (!glfwInit()) { std::fprintf(stderr, "GLFW initialisation failed\n"); return 1; }
	if (!glfwVulkanSupported()) { std::fprintf(stderr, "No Vulkan loader / driver found\n"); glfwTerminate(); return 1; }
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	GLFWwindow* window = glfwCreateWindow(opt.width, opt.height, title, nullptr, nullptr);
	if (!window) { glfwTerminate(); return 1; }
	uint32_t extensionCount = 0;
	const char** extensions = glfwGetRequiredInstanceExtensions(&extensionCount);
	HRL_RegisterErrorCallback(OnError);
	HRL_Vulkan_SetInstanceExtensions(extensions, extensionCount);
	HRL_Vulkan_SetSurfaceCallback(CreateSurface, window);
	HRL_Init(HRL_VULKAN);
	int fbw = 0, fbh = 0;
	glfwGetFramebufferSize(window, &fbw, &fbh);
	HRL_InitContext((HRL_uint)fbw, (HRL_uint)fbh, nullptr);
	if (g_errors) { glfwTerminate(); return 1; }
	Start(app, build);

	double lastTime = glfwGetTime(), lastX = 0, lastY = 0, titleTime = lastTime;
	bool looking = false, rWasDown = false, pWasDown = false;
	int shot = 0, frame = 0, titleFrames = 0;
	while (!glfwWindowShouldClose(window) && (opt.frames == 0 || frame++ < opt.frames))
	{
		glfwPollEvents();
		const double now = glfwGetTime();
		const float dt = (float)std::min(now - lastTime, 0.1);
		lastTime = now;
		if (++titleFrames; now - titleTime >= 1.0)
		{
			char text[160];
			std::snprintf(text, sizeof(text), "%s - %.0f FPS (%.2f ms)", title, titleFrames / (now - titleTime), 1000.0 * (now - titleTime) / titleFrames);
			glfwSetWindowTitle(window, text);
			titleTime = now;
			titleFrames = 0;
		}
		int w = 0, h = 0;
		glfwGetFramebufferSize(window, &w, &h);
		if (w != fbw || h != fbh) { fbw = w; fbh = h; HRL_WindowResizeCallback(w, h); }
		if (w == 0 || h == 0) { glfwWaitEvents(); continue; }

		auto down = [&](int k) { return glfwGetKey(window, k) == GLFW_PRESS; };
		if (down(GLFW_KEY_ESCAPE)) glfwSetWindowShouldClose(window, 1);
		Camera& cam = app.camera;
		double mx = 0, my = 0;
		glfwGetCursorPos(window, &mx, &my);
		const bool rmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
		if (rmb && looking)
		{
			cam.yaw += (float)(mx - lastX) * 0.12f;
			cam.pitch = std::clamp(cam.pitch - (float)(my - lastY) * 0.12f, -89.f, 89.f);
		}
		looking = rmb;
		lastX = mx; lastY = my;
		const float p = cam.pitch * kPi / 180.f, y = cam.yaw * kPi / 180.f;
		const float step = app.speed * (down(GLFW_KEY_LEFT_SHIFT) ? 4.f : 1.f) * dt;
		const float forward = (float)down(GLFW_KEY_W) - (float)down(GLFW_KEY_S), right = (float)down(GLFW_KEY_D) - (float)down(GLFW_KEY_A);
		cam.x += (std::cos(p) * std::cos(y) * forward - std::sin(y) * right) * step;
		cam.y += (std::sin(p) * forward + (float)down(GLFW_KEY_E) - (float)down(GLFW_KEY_Q)) * step;
		cam.z += (std::cos(p) * std::sin(y) * forward + std::cos(y) * right) * step;

		if (down(GLFW_KEY_R) && !rWasDown && HRL_Vulkan_IsRayTracingSupported())
		{
			SetRayTracing(app, !HRL_Vulkan_GetRayTracedShadows());
			std::printf("ray tracing: %s\n", HRL_Vulkan_GetRayTracedShadows() ? "on" : "off");
		}
		rWasDown = down(GLFW_KEY_R);
		if (down(GLFW_KEY_P) && !pWasDown)
		{
			const std::string path = "hrl_screenshot_" + std::to_string(shot++) + ".png";
			HRL_TakeScreenshot(app.scene, path.c_str());
			std::printf("screenshot: %s\n", path.c_str());
		}
		pWasDown = down(GLFW_KEY_P);

		if (app.update) app.update(dt);
		cam.Apply();
		HRL_BeginFrame();
		HRL_EndFrame();
	}
	HRL_Shutdown();
	glfwDestroyWindow(window);
	glfwTerminate();
	return g_errors ? 1 : 0;
}
#endif

// Entry point of an example: `build` creates the scene.
inline int Run(int argc, char** argv, const char* title, const std::function<void(App&)>& build)
{
	App app;
	if (!ParseOptions(argc, argv, app) || !AssetsAvailable()) return 1;
	if (!app.options.screenshot.empty() || app.options.bench) return RunOffscreen(app, build);
#ifdef HRL_EXAMPLE_HAS_GLFW
	return RunWindow(title, app, build);
#else
	(void)title;
	std::fprintf(stderr, "built without GLFW: use --screenshot <file.png>\n");
	return 1;
#endif
}
} // namespace example

#endif
