#ifndef HRL_OBJECT_TYPES
#define HRL_OBJECT_TYPES

#include "../hrl.h"

#include "id_map.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <cstdint>
#include <algorithm>
#include <array>

#include <glm/glm.hpp>
#include <stb/stb_truetype.h>

typedef uint64_t HRL_BackendHandle;

class HRL_Widget;

//Errors
struct HRL_Internal_Error {
  HRL_EError code;
  HRL_ESeverity severity;
  std::string detail;
};

//MESH
struct HRL_MeshLODData {
  std::vector<HRL_Vertex3D> vertices;
  std::vector<HRL_uint> indices;
};

struct HRL_Mesh {
  virtual ~HRL_Mesh()=default;

  HRL_id scene_;

  HRL_EMeshType type_;

  HRL_id material_=HRL_INVALID_ID;

  // User-owned opaque pointer associated with this mesh.
  // HRL never allocates, frees, or otherwise manages this pointer.
  void* user_handle_=nullptr;

  float draw_order_=0.f;

  glm::vec3 position_{0.f};
  glm::vec3 rotation_{0.f};
  glm::vec3 scale_{1.f};

  glm::vec3 pivot_point_{0.f};

  // Number of triangles represented by the original mesh (LOD 0).
  size_t triangle_count_ = 0;

  // Automatic LOD configuration/state.
  std::vector<HRL_MeshLODData> lods_;
  bool lod_automatic_ = false;
  HRL_ELODMode lod_mode_ = HRL_LOD_SCREEN_SIZE;
  HRL_uint lod_levels_ = 4;
  float lod_base_distance_ = 10.f;
  float lod_distance_scale_ = 2.f;
  float lod_min_distance_ = 0.f;
  float lod_max_distance_ = 1000000.f;
  float lod_screen_threshold_ = 0.25f;
  float lod_screen_scale_ = 0.5f;
  float lod_hysteresis_ = 0.05f;
  int lod_override_ = -1;
  int last_lod_level_ = 0;
  // Incremented by every LOD setting change (renderers cache LOD data).
  uint64_t lod_revision_ = 0;
  // Listed in hrl_scene_t::moved_meshes this frame.
  bool moved_ = false;

  // Conservative local-space bounding sphere used by the OpenGL CPU culler.
  glm::vec3 bounds_center_{0.f};
  float bounds_radius_ = 0.f;

  //Sprites are ordinary HRL_Mesh objects whose geometry is a 3D plane.
  //The region is only a texture-coordinate transform used by the sprite path.
  float region_[4] = {0.f, 0.f, 1.f, 1.f};
};

// Heightmap-driven landscape. The renderer samples the red channel of the
// referenced OpenGL texture and generates a regular grid lazily on the GPU.
struct HRL_Landscape final {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;
  HRL_id heightmap_ = HRL_INVALID_ID;
  HRL_id material_ = HRL_INVALID_ID;

  glm::vec3 position_{0.f};
  glm::vec3 rotation_{0.f};
  glm::vec3 scale_{1.f};

  // Width/depth in local world units. The grid is centered around the origin.
  glm::vec2 size_{100.f, 100.f};
  float height_scale_ = 20.f;

  // Number of cells. The generated vertex count is (x+1)*(z+1).
  HRL_uint resolution_x_ = 256;
  HRL_uint resolution_z_ = 256;
  glm::vec2 uv_scale_{1.f, 1.f};

  // Incremented whenever the CPU height samples or topology have to be rebuilt.
  uint64_t revision_ = 1;

  // Heights on the CPU (row-major, heights_w_ x heights_h_), in local units
  // before height_scale_. Filled from the heightmap texture (red channel,
  // 0..1) or given as floats. Used by the Vulkan renderer, the height queries
  // and the foliage scattering.
  std::vector<float> heights_;
  HRL_uint heights_w_ = 0, heights_h_ = 0;
  uint64_t heights_revision_ = 0;     // incremented by every change of heights_
  // Area changed since the renderer last uploaded the heights: x0, z0, x1, z1
  // (x1 / z1 exclusive), reset by the renderer. Empty when x0 >= x1.
  HRL_uint dirty_[4] = {0, 0, 0, 0};
  // Distance from the camera covered by the most detailed LOD (Vulkan), 0 : automatic.
  float lod_distance_ = 0.f;
};

// ---------------------------------------------------------------------------
// Foliage (see src/frontend/foliage.cpp)
// ---------------------------------------------------------------------------
constexpr float kFoliageCellSize = 32.f;   // world units per storage cell (X and Z)
constexpr HRL_uint kFoliageMaxParts = 4;
constexpr HRL_uint kFoliageMaxInteractors = 16;

// One instance as stored: 32 bytes, also the GPU layout.
struct HRL_FoliageInstanceData {
  glm::vec4 position_scale{0.f, 0.f, 0.f, 1.f}; // xyz : world position, w : uniform scale
  glm::vec4 rotation{0.f, 0.f, 0.f, 1.f};       // quaternion (x, y, z, w)
};

struct HRL_FoliageCell {
  glm::ivec2 key{0};
  std::vector<HRL_FoliageInstanceData> instances;
  glm::vec3 bounds_min{0.f}, bounds_max{0.f};      // of the instance spheres
  uint64_t revision = 1;                            // incremented by every change
};

struct HRL_FoliagePart {
  HRL_id mesh_id = HRL_INVALID_ID;   // geometry in the renderer (not a scene mesh)
  HRL_Mesh mesh;                     // CPU copy and generated LODs
  HRL_id material = HRL_INVALID_ID;
};

struct HRL_Foliage final {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;
  std::vector<std::unique_ptr<HRL_FoliagePart>> parts;
  // Local bounds of all the parts.
  glm::vec3 bounds_min{0.f}, bounds_max{0.f};
  glm::vec3 bounds_center{0.f};
  float bounds_radius = 0.f;

  std::vector<HRL_FoliageCell> cells;
  std::unordered_map<uint64_t, uint32_t> cell_of_key;
  size_t instance_count = 0;
  uint64_t cells_revision = 1;      // a cell was added or removed
  uint64_t instances_revision = 1;  // any instance or cell bound changed
  uint64_t geometry_revision = 1;   // parts / materials changed (impostors are baked again)

  // Rendering settings.
  float draw_distance = 250.f;      // instances fade out over the last 10 %
  float lod_distance = 0.f;         // end of LOD 0, 0 : from the bounds
  float impostor_distance = 0.f;    // 0 : no impostor
  bool cast_shadows = true;
  float wind_response = 1.f;
};

// Procedural grass growing on a landscape (see src/frontend/foliage.cpp).
struct HRL_Grass final {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;
  HRL_id landscape_ = HRL_INVALID_ID;
  float density = 40.f;              // blades per square unit
  float blade_height = 0.6f, blade_width = 0.05f;
  float height_variation = 0.5f;     // share of blade_height, random per blade
  glm::vec3 base_color{0.05f, 0.18f, 0.03f}, tip_color{0.35f, 0.55f, 0.15f};
  float distance = 60.f;             // drawn up to this distance (fewer blades far away)
  float max_slope = 40.f;            // degrees
  HRL_id mask = HRL_INVALID_ID;      // density over the landscape (red channel), none : everywhere
  bool cast_shadows = false;
};

struct HRL_FoliageInteractor {
  glm::vec3 position{0.f};
  float radius = 0.f;               // 0 : unused slot
};

struct HRL_SkeletalBoneInternal {
  HRL_SkeletalBone public_;
  std::string name_storage_;
  HRL_SkeletalBoneTransform bind_local_{};
  glm::mat4 inverse_bind_{1.f};
  glm::mat4 bind_world_{1.f};
};

struct HRL_SkeletalAnimationInternal {
  HRL_SkeletalAnimation public_{};
  std::string name_storage_;
  std::vector<HRL_SkeletalBoneTransform> frames_;
  std::vector<glm::mat4> pose_frames_; // Final bone skin matrices sampled from ufbx evaluation.
  std::vector<float> pose_matrices_storage_; // Public poseMatrices backing storage.
};

struct HRL_SkeletalMesh final : HRL_Mesh {
  std::vector<HRL_SkeletalVertex> vertices_;
  std::vector<HRL_uint> indices_;
  std::vector<HRL_SkeletalBoneInternal> bones_;
  std::vector<HRL_SkeletalAnimationInternal> animations_;
  std::vector<glm::mat4> bone_matrices_;

  int current_animation_ = -1;
  float animation_time_ = 0.f;
  float animation_speed_ = 1.f;
  bool animation_loop_ = true;
  bool animation_playing_ = false;
  uint64_t pose_serial_ = 1;

  // Geometry transform from the imported FBX mesh node. Kept separate from
  // the user-controlled HRL object transform and applied in the renderer
  // model matrix so the skin matrices can remain mesh-local.
  glm::mat4 fbx_geometry_to_world_{1.f};

  void RefreshPublicPointers() {
    for (auto &bone : bones_) {
      bone.public_.name = bone.name_storage_.c_str();
    }
    for (auto &anim : animations_) {
      anim.public_.name = anim.name_storage_.c_str();
      anim.public_.frames = anim.frames_.empty() ? nullptr : anim.frames_.data();
      anim.public_.poseMatrices = anim.pose_matrices_storage_.empty() ? nullptr : anim.pose_matrices_storage_.data();
    }
  }
};

//LIGHT
struct HRL_Light {
  HRL_id scene_ = HRL_INVALID_ID;
  HRL_uint type_;
  float intensity_=2.f;
  float attenuation_=0.02f;

  //cos(angle intérieur)
  float innerCutoff=32.f;
  //cos(angle extérieur)
  float outerCutoff=40.f;

  /**
   * On utilise des vec4 pour eviter de poser des problemes de paddings pour certains backends
   */
  glm::vec3 position_{0.f};
  glm::vec3 rotation_{0.f};

  glm::vec3 color_{1.f};

  // Shadow settings. GPU shadow resources remain private to the backend.
  HRL_id id_ = HRL_INVALID_ID;
  bool cast_shadows_ = false;
  float shadow_bias_ = 0.0015f;
  float shadow_strength_ = 1.0f; // 0 = no shadow darkening, 1 = fully dark shadows
  int shadow_resolution_ = 2048;
  // Size of the source: angular diameter in degrees (directional), radius in
  // world units (point, spot). Negative: default of the type.
  float source_size_ = -1.f;
};

//POST PROCESS
struct HRL_PostProcess {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id material_ = HRL_INVALID_ID;
  int priority_ = 0;
};

//PROGRAMMABLE RENDER PIPELINE (Vulkan)
struct HRL_RenderTarget {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;
  HRL_ERenderTargetFormat format_ = HRL_RENDER_TARGET_RGBA16F;
  // Fixed size, or follows each viewport (scale_ > 0): width / height = viewport * scale_.
  HRL_uint width_ = 1, height_ = 1, depth_ = 1;
  float scale_ = 0.f;
  bool history_ = false;
  bool linear_ = true;
  // Incremented by HRL_ResetRenderTargetHistory.
  uint64_t history_reset_ = 0;
};

struct HRL_RenderPassBinding {
  HRL_id target = HRL_INVALID_ID;
  HRL_ERenderPassAccess access = HRL_PASS_READ;
};
struct HRL_RenderPassBuffer {
  std::vector<unsigned char> data;
};
struct HRL_RenderPassOutput {
  HRL_id target = HRL_INVALID_ID;
  HRL_EPassBlend blend = HRL_PASS_BLEND_NONE;
};
struct HRL_RenderPass {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id viewport_ = HRL_INVALID_ID;
  HRL_ERenderStage stage_ = HRL_STAGE_AFTER_OPAQUE;
  int priority_ = 0;
  HRL_id material_ = HRL_INVALID_ID;
  bool enabled_ = true;
  std::unordered_map<std::string, HRL_RenderPassBinding> bindings_;
  std::unordered_map<std::string, HRL_RenderPassBuffer> buffers_;
  // Compute dispatch: per texel of a target, an explicit size, or (both unset) per viewport pixel.
  HRL_id dispatch_target_ = HRL_INVALID_ID;
  HRL_uint dispatch_size_[3] = {0, 0, 0};
  HRL_uint dispatch_divisor_[3] = {1, 1, 1};
  HRL_RenderPassOutput outputs_[4];
};

//MATERIAL
struct HRL_Material {
  HRL_id shader_;
  std::unordered_map<std::string, int> intParams_;
  std::unordered_map<std::string, HRL_id> textureParams_;
  std::unordered_map<std::string, float> floatParams_;
  std::unordered_map<std::string, glm::vec2> vec2Params_;
  std::unordered_map<std::string, glm::vec3> vec3Params_;
  std::unordered_map<std::string, glm::vec4> vec4Params_;

  // Textures created internally by HRL_CreateMaterialFromFBX*. Manual
  // HRL_MaterialSetTexture() bindings remain non-owning for compatibility.
  std::vector<HRL_id> owned_textures_;

  // Copies en cache de intParams_[HRL_MATERIAL_PARAM_TWO_SIDED] et
  // [HRL_MATERIAL_PARAM_SS_DISPLACEMENT_ENABLED], tenues a jour par
  // HRL_MaterialSetInt/Bool. Evitent une recherche par nom a chaque draw.
  bool two_sided_ = false;
  bool ss_displacement_enabled_ = false;

  // User-owned opaque pointer associated with this material.
  // HRL never allocates, frees, or dereferences this pointer.
  void* user_handle_ = nullptr;

  // Incremented by the frontend each time a parameter or a texture of the
  // material changes. Backends use it to keep packed material data up to date.
  uint64_t revision_ = 1;
};

//CAMERA
struct HRL_Camera {
  HRL_uint type_;

  glm::vec3 position_;
  glm::vec3 rotation_;

  float value_;
  float near_plane_;
  float far_plane_;

  HRL_id scene_ = HRL_INVALID_ID;

  // User-owned opaque pointer associated with this camera.
  // HRL never allocates, frees, or dereferences this pointer.
  void* user_handle_ = nullptr;
};

//VIEWPORT
struct HRL_Viewport {
  HRL_Camera* camera_;

  float x_;
  float y_;
  float width_;
  float height_;
  HRL_id scene_ = HRL_INVALID_ID;

  //Indexed by stable post-process ID. Priority is stored inside HRL_PostProcess.
  HRL_IdMap<HRL_PostProcess*> post_processes;

  // Programmable render pipeline (Vulkan): passes of this viewport and the
  // participating media volume its surfaces are shaded through.
  HRL_IdMap<HRL_RenderPass*> render_passes;
  HRL_id media_integrated_ = HRL_INVALID_ID;
  HRL_id media_visibility_ = HRL_INVALID_ID;
  float media_max_distance_ = 100.f;
  float media_exponent_ = 2.f;

  HRL_IdMap<HRL_Widget*> widgets;
};


//Debug//

struct DebugVertex {
  float x, y, z;
  float r, g, b;
};

struct DebugRenderer {
  //for example : lines = [ A, B, C, D, E, F ], it will draw lines : A->B   C->D   E->F
  //manage grouping at the draw moment (opengl is automatic for example)
  std::vector<DebugVertex> lines;
  //every vertex of triangles, each traingles grouped by 3 vertices
  std::vector<DebugVertex> triangles;
};


//usefull for text rendering
struct BitmapResult {
  std::vector<unsigned char> pixels; // RGBA
  int width;
  int height;
};



//texte - structure backend API only, pas besoin d'y acceder avec le backend
struct HRL_Font {
  stbtt_fontinfo             info;
  std::vector<unsigned char> ttf_buffer;
};

//Fog
struct hrl_fog_t {
  //mode
  bool enabled = false;
  HRL_uint mode = HRL_FOG_LINEAR;
  //color
  float r = 0.5f;
  float g = 0.5f;
  float b = 0.5f;
  //rendering
  float density = 0.1f;
  float range_start = 20.f;
  float range_end = 100.f;
};

// Localized volumetric fog is a regular scene object with its own stable HRL ID.
struct HRL_VolumetricFog final {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;

  bool enabled = false;
  glm::vec3 position = glm::vec3(0.0f);
  float radius = 10.0f;
  glm::vec3 color = glm::vec3(0.65f, 0.72f, 0.80f);
  float density = 0.5f;
  HRL_uint steps = 16;
};

struct HRL_Decal final {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;
  bool enabled = true;
  glm::vec3 position = glm::vec3(0.0f);
  glm::vec3 rotation = glm::vec3(0.0f);
  glm::vec3 size = glm::vec3(2.0f, 1.0f, 2.0f);
  HRL_id texture = HRL_INVALID_ID;
  glm::vec3 color = glm::vec3(1.0f);
  float opacity = 1.0f;
  float normal_fade_min = 0.15f;
  float normal_fade_max = 0.65f;
};

// Scene-wide volumetric fog. This is intentionally not an object because it
// has no position/radius and affects the entire scene uniformly.
struct hrl_global_volumetric_fog_t {
  bool enabled = false;
  glm::vec3 color = glm::vec3(0.65f, 0.72f, 0.80f);
  float density = 0.05f;
  HRL_uint steps = 16;
};

// Screen-space radial light scattering / god rays. The position is the
// world-space location of the light source used for the radial origin.
struct hrl_god_rays_t {
  bool enabled = false;
  glm::vec3 position = glm::vec3(0.0f, 5.0f, 0.0f);
  glm::vec3 color = glm::vec3(1.0f);
  float density = 0.8f;
  float decay = 0.95f;
  float weight = 0.2f;
  HRL_uint samples = 48;
};


// VFX / particle system
struct HRL_VFXFloatKey {
  float time = 0.f;
  float value = 0.f;
};

struct HRL_VFXColorKey {
  float time = 0.f;
  glm::vec4 value = glm::vec4(1.f);
};

struct HRL_VFXCurve {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id emitter_ = HRL_INVALID_ID;
  bool color_ = false;
  std::vector<HRL_VFXFloatKey> float_keys_;
  std::vector<HRL_VFXColorKey> color_keys_;
};

struct HRL_VFXBurst {
  float time = 0.f;
  HRL_uint count = 0;
};

struct HRL_VFXParticle {
  glm::vec3 position{0.f};
  glm::vec3 velocity{0.f};
  glm::vec3 rotation{0.f};
  glm::vec3 base_rotation{0.f};
  glm::vec3 angular_velocity{0.f};
  glm::vec2 size{1.f};
  glm::vec4 color{1.f};
  float age = 0.f;
  float lifetime = 1.f;
  uint32_t seed = 1u;
};

struct HRL_VFXEmitter {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id system_ = HRL_INVALID_ID;
  bool enabled_ = true;

  glm::vec3 position_{0.f};
  glm::vec3 rotation_{0.f};

  HRL_uint max_particles_ = 4096;
  float spawn_rate_ = 20.f;
  float spawn_accumulator_ = 0.f;
  uint64_t spawned_total_ = 0;
  uint32_t random_seed_ = 0x13579BDFu;

  float min_lifetime_ = 1.f;
  float max_lifetime_ = 1.f;

  HRL_EVFXSpawnShape spawn_shape_ = HRL_VFX_SHAPE_POINT;
  float shape_radius_ = 1.f;
  glm::vec3 shape_size_{1.f};
  float shape_angle_degrees_ = 25.f;

  glm::vec3 min_initial_velocity_{0.f};
  glm::vec3 max_initial_velocity_{0.f};
  float min_initial_speed_ = 0.f;
  float max_initial_speed_ = 0.f;
  glm::vec3 min_initial_rotation_{0.f};
  glm::vec3 max_initial_rotation_{0.f};
  glm::vec3 min_angular_velocity_{0.f};
  glm::vec3 max_angular_velocity_{0.f};

  glm::vec3 gravity_{0.f};
  float drag_ = 0.f;
  glm::vec3 force_{0.f};
  float noise_strength_ = 0.f;
  float noise_frequency_ = 0.5f;
  float noise_scroll_speed_ = 1.f;

  HRL_EVFXRenderMode render_mode_ = HRL_VFX_RENDER_BILLBOARD;
  HRL_EVFXBlendMode blend_mode_ = HRL_VFX_BLEND_ALPHA;
  HRL_EVFXSimulationSpace simulation_space_ = HRL_VFX_SIMULATION_LOCAL;
  HRL_id texture_ = HRL_INVALID_ID;
  HRL_id material_ = HRL_INVALID_ID;
  HRL_id mesh_ = HRL_INVALID_ID;
  glm::vec3 mesh_scale_{1.f};
  glm::vec3 mesh_rotation_offset_{0.f};
  glm::vec2 particle_size_{0.1f, 0.1f};
  float stretch_ = 0.f;

  HRL_id color_curve_ = HRL_INVALID_ID;
  HRL_id size_curve_ = HRL_INVALID_ID;
  HRL_id rotation_curve_ = HRL_INVALID_ID;

  bool collision_enabled_ = false;
  float collision_restitution_ = 0.2f;
  float collision_friction_ = 0.25f;
  HRL_id collision_scene_ = HRL_INVALID_ID;

  std::vector<HRL_VFXBurst> bursts_;
  size_t next_burst_ = 0;
  std::vector<HRL_VFXParticle> particles_;
};

struct HRL_VFXSystem {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;
  bool enabled_ = true;
  bool playing_ = false;
  bool paused_ = false;
  bool looping_ = true;
  bool auto_update_ = true;
  float time_scale_ = 1.f;
  float duration_ = 0.f;
  float time_ = 0.f;
  glm::vec3 position_{0.f};
  glm::vec3 rotation_{0.f};
  glm::vec3 scale_{1.f};
  HRL_IdMap<HRL_VFXEmitter*> emitters_;
};

//GIZMO
struct HRL_Gizmo {
  HRL_id id_ = HRL_INVALID_ID;
  HRL_id scene_ = HRL_INVALID_ID;
  HRL_id viewport_ = HRL_INVALID_ID;

  glm::vec3 position_{0.f};
  glm::vec3 rotation_{0.f};
  glm::vec3 scale_{1.f};

  HRL_EGizmoMode mode_ = HRL_GIZMO_MODE_TRANSLATE;
  HRL_EGizmoSpace space_ = HRL_GIZMO_SPACE_WORLD;

  bool visible_ = true;
  bool enabled_ = true;
  bool show_translate_ = true;
  bool show_rotate_ = true;
  bool show_scale_ = true;
  int translate_axes_ = HRL_GIZMO_AXIS_X | HRL_GIZMO_AXIS_Y | HRL_GIZMO_AXIS_Z;
  int rotate_axes_ = HRL_GIZMO_AXIS_X | HRL_GIZMO_AXIS_Y | HRL_GIZMO_AXIS_Z;
  int scale_axes_ = HRL_GIZMO_AXIS_X | HRL_GIZMO_AXIS_Y | HRL_GIZMO_AXIS_Z;

  float world_size_ = 1.f;
  float screen_size_pixels_ = 96.f;
  bool use_screen_size_ = true;

  glm::vec4 axis_colors_[3] = {
    glm::vec4(1.f, 0.2f, 0.2f, 1.f),
    glm::vec4(0.25f, 1.f, 0.25f, 1.f),
    glm::vec4(0.3f, 0.55f, 1.f, 1.f)
  };
  glm::vec4 center_color_{1.f, 0.85f, 0.2f, 1.f};
  glm::vec4 hover_color_{1.f, 0.95f, 0.35f, 1.f};
  float rotate_arc_degrees_ = 90.f;

  HRL_EGizmoPart hovered_part_ = HRL_GIZMO_PART_NONE;
  HRL_EGizmoPart active_part_ = HRL_GIZMO_PART_NONE;
  HRL_EGizmoOperation hovered_operation_ = HRL_GIZMO_OPERATION_NONE;
  HRL_EGizmoOperation active_operation_ = HRL_GIZMO_OPERATION_NONE;
  bool dragging_ = false;

  glm::vec3 drag_start_position_{0.f};
  glm::vec3 drag_start_rotation_{0.f};
  glm::vec3 drag_start_scale_{1.f};
  glm::vec3 drag_start_axis_{1.f, 0.f, 0.f};
  glm::vec3 drag_start_vector_{1.f, 0.f, 0.f};
  glm::vec3 drag_plane_normal_{0.f, 1.f, 0.f};
  float drag_start_axis_value_ = 0.f;
  float drag_start_angle_ = 0.f;
  float drag_start_radius_ = 0.f;
  HRL_id drag_viewport_ = HRL_INVALID_ID;

  HRL_CGizmoChanged changed_callback_ = nullptr;
  void* changed_user_data_ = nullptr;
};

//Widget
struct hrl_widget_t {
  glm::vec2 position;
  glm::vec2 size;
};


// Screen-space debug messages (Unreal-style stacked on-screen messages).
struct HRL_ScreenMessage
{
  HRL_id id = HRL_INVALID_ID;
  std::string text;
  float remaining_seconds = 0.0f;
  float size = 16.0f;
  glm::vec4 color = glm::vec4(1.0f);
  HRL_id font = HRL_INVALID_ID;
};

// Internal 2D voxel-world storage.
  //
  // Voxel data is sparse at chunk granularity: an absent chunk is implicitly
  // filled with type 0. This is important for large mostly-empty worlds:
  // dimensions no longer imply a width*height allocation.
struct HRL_VoxelWorld final {
  using VoxelChunk = std::vector<HRL_Voxel>;

  int width_ = 0;
  int height_ = 0;
  int chunk_size_ = 32;
  float voxel_size_ = 1.0f;

  std::unordered_map<uint64_t, VoxelChunk> voxel_chunks_;

  static uint64_t MakeVoxelChunkKey(int chunkX, int chunkY)
  {
    return (static_cast<uint64_t>(static_cast<uint32_t>(chunkX)) << 32u) |
      static_cast<uint64_t>(static_cast<uint32_t>(chunkY));
  }

  const VoxelChunk* FindVoxelChunk(int chunkX, int chunkY) const
  {
    const auto it = voxel_chunks_.find(MakeVoxelChunkKey(chunkX, chunkY));
    return it != voxel_chunks_.end() ? &it->second : nullptr;
  }

  VoxelChunk* FindVoxelChunk(int chunkX, int chunkY)
  {
    auto it = voxel_chunks_.find(MakeVoxelChunkKey(chunkX, chunkY));
    return it != voxel_chunks_.end() ? &it->second : nullptr;
  }

  VoxelChunk& EnsureVoxelChunk(int chunkX, int chunkY)
  {
    const uint64_t key = MakeVoxelChunkKey(chunkX, chunkY);
    auto [it, inserted] = voxel_chunks_.try_emplace(key);
    if (inserted)
    {
      const int minX = chunkX * chunk_size_;
      const int minY = chunkY * chunk_size_;
      const int chunkW = std::min(chunk_size_, width_ - minX);
      const int chunkH = std::min(chunk_size_, height_ - minY);
      it->second.assign(
        static_cast<size_t>(std::max(0, chunkW)) * static_cast<size_t>(std::max(0, chunkH)),
        HRL_Voxel{0});
    }
    return it->second;
  }

  HRL_VoxelType GetVoxelType(int x, int y) const
  {
    if (x < 0 || y < 0 || x >= width_ || y >= height_)
      return 0;

    const int chunkX = x / chunk_size_;
    const int chunkY = y / chunk_size_;
    const VoxelChunk* chunk = FindVoxelChunk(chunkX, chunkY);
    if (!chunk)
      return 0;

    const int localX = x - chunkX * chunk_size_;
    const int localY = y - chunkY * chunk_size_;
    const int chunkW = std::min(chunk_size_, width_ - chunkX * chunk_size_);
    const size_t index = static_cast<size_t>(localY) * static_cast<size_t>(chunkW) +
      static_cast<size_t>(localX);
    return (*chunk)[index].type;
  }

  HRL_VoxelType* GetVoxelTypeMutable(int x, int y)
  {
    if (x < 0 || y < 0 || x >= width_ || y >= height_)
      return nullptr;

    const int chunkX = x / chunk_size_;
    const int chunkY = y / chunk_size_;
    VoxelChunk& chunk = EnsureVoxelChunk(chunkX, chunkY);
    const int localX = x - chunkX * chunk_size_;
    const int localY = y - chunkY * chunk_size_;
    const int chunkW = std::min(chunk_size_, width_ - chunkX * chunk_size_);
    return &chunk[static_cast<size_t>(localY) * static_cast<size_t>(chunkW) +
      static_cast<size_t>(localX)].type;
  }

  // HRL_VoxelType tient sur un octet : des tables directes de 256 entrees
  // remplacent les unordered_map (acces sans hash dans le maillage des chunks
  // et dans la recherche des emetteurs). ~8 Ko par monde.
  //  - couleur par defaut : blanc opaque (meme resultat qu'une entree absente) ;
  //  - flags de collision par defaut : 0 ;
  //  - emissif par defaut : noir (= pas d'emission).
  static std::array<glm::vec4, 256> DefaultVoxelTypeColors()
  {
    std::array<glm::vec4, 256> colors;
    colors.fill(glm::vec4(1.f));
    return colors;
  }
  static std::array<glm::vec3, 256> DefaultVoxelEmissiveColors()
  {
    std::array<glm::vec3, 256> colors;
    colors.fill(glm::vec3(0.f));
    return colors;
  }

  std::array<glm::vec4, 256> type_colors_ = DefaultVoxelTypeColors();

  std::array<uint32_t, 256> type_collision_flags_{};

  std::array<glm::vec3, 256> type_emissive_colors_ = DefaultVoxelEmissiveColors();
  // Nombre de types ayant une couleur emissive non nulle.
  uint32_t emissive_type_count_ = 0;

  // Textures des types (HRL_SetVoxelTypeTexture). HRL_INVALID_ID : couleur
  // seule. La texture est repetee tous les `tile` voxels (coordonnees monde,
  // continue d'un voxel a l'autre) et multipliee par la couleur du type.
  // type_texture_layers_ : couche du texture array OpenGL (-1 : aucune),
  // attribuee dans l'ordre croissant des types textures.
  static std::array<HRL_id, 256> DefaultVoxelTypeTextures()
  {
    std::array<HRL_id, 256> textures;
    textures.fill(HRL_INVALID_ID);
    return textures;
  }
  static std::array<int16_t, 256> DefaultVoxelTypeTextureLayers()
  {
    std::array<int16_t, 256> layers;
    layers.fill(static_cast<int16_t>(-1));
    return layers;
  }
  static std::array<float, 256> DefaultVoxelTypeTextureTiles()
  {
    std::array<float, 256> tiles;
    tiles.fill(1.f);
    return tiles;
  }
  std::array<HRL_id, 256> type_textures_ = DefaultVoxelTypeTextures();
  std::array<float, 256> type_texture_tiles_ = DefaultVoxelTypeTextureTiles();
  std::array<int16_t, 256> type_texture_layers_ = DefaultVoxelTypeTextureLayers();
  uint32_t textured_type_count_ = 0;
  // Incremente quand la liste des textures change (texture array a refaire).
  uint64_t texture_revision_ = 1;

  // Eclairage des voxels emissifs (HRL_SetVoxelEmissiveLighting) : champ de
  // lumiere calcule sur GPU, cout independant du nombre d'emetteurs.
  bool emissive_lighting_enabled_ = true;
  float emissive_light_intensity_ = 1.f;
  // Distance (voxels) a laquelle la lumiere d'un emetteur tombe a ~1/2 de sa
  // valeur sans la decroissance de proximite. Portee utile ~ 4x cette valeur.
  float emissive_light_falloff_ = 8.f;

  // Mode de rendu de la surface (HRL_SetVoxelRenderMode). Hors FLAT, la
  // geometrie d'un chunk depend des voxels de ses voisins.
  HRL_EVoxelRenderMode render_mode_ = HRL_VOXEL_FLAT;

  // Chunks whose baked topology no longer matches the CPU data.
  std::unordered_set<uint64_t> dirty_chunks_;

  // Chunks edites depuis la derniere mise a jour des emetteurs voxel du
  // renderer OpenGL : seuls ceux-ci sont rescannes (au lieu du monde entier
  // a chaque edition). Taille bornee par le nombre de chunks.
  std::unordered_set<uint64_t> light_dirty_chunks_;

  // Chunks whose GPU representation needs rebuilding. This is deliberately
  // separate from dirty_chunks_: the latter must remain dirty until the
  // changes have actually been persisted to disk.
  std::unordered_set<uint64_t> render_dirty_chunks_;

  // Serialized chunk records retained after a lazy world load.  The payload
  // stays compressed in serialized_source_ until a chunk becomes visible or
  // is explicitly accessed. This keeps large worlds cheap to load.
  struct SerializedChunkRecord
  {
    uint8_t encoding = 0;
    uint8_t bits = 0;
    std::vector<uint8_t> palette;
    size_t payload_offset = 0;
    size_t payload_size = 0;
    bool deleted = false;
  };
  std::vector<uint8_t> serialized_source_;
  std::unordered_map<uint64_t, SerializedChunkRecord> serialized_chunks_;

  // Incremented whenever all chunk geometry must be regenerated (world load or
  // a geometry-affecting configuration change).
  uint64_t geometry_revision_ = 1;

  // Incremented when voxel contents or voxel-space transforms change. Unlike
  // geometry_revision_, this revision is only used to invalidate derived
  // voxel-light data and therefore does not force every visible chunk to rebuild.
  uint64_t voxel_revision_ = 1;

  // Voxel edits can be grouped so a brush stroke invalidates derived lighting
  // once instead of once per modified voxel.
  uint32_t voxel_edit_depth_ = 0;
  bool voxel_edit_dirty_ = false;

  // Incremented when a voxel type color changes. The OpenGL backend compares
  // this with each loaded chunk because colors are baked into chunk vertices.
  uint64_t color_revision_ = 1;
};

// Loads a serialized chunk on demand. Implemented in frontend/voxel.cpp and used by
// rendering backends so disk-loaded worlds stay lazy on the CPU side.
bool HRL_EnsureVoxelChunkLoaded(HRL_VoxelWorld* world, int chunkX, int chunkY);

//objects//
struct hrl_scene_t {
  int draw_on_screen;

  //color picking
  bool using_color_picking = true;

  //objects
  HRL_IdMap<HRL_Mesh*> meshes;
  // Renderer caches: mesh_revision changes when a mesh is added, removed or
  // given another material or other LOD settings; moved_meshes lists the
  // meshes whose transform changed since the last frame (cleared by HRL_EndFrame).
  uint64_t mesh_revision = 1;
  std::vector<HRL_id> moved_meshes;

  // Optional 2D voxel world owned by this scene. The public API exposes only
  // HRL_Voxel; chunking and GPU resources remain backend/internal details.
  HRL_VoxelWorld* voxel_world = nullptr;
  HRL_IdMap<HRL_Landscape*> landscapes;
  HRL_IdMap<HRL_Foliage*> foliage;
  HRL_IdMap<HRL_Grass*> grass;
  // Wind for foliage and grass: direction (x, z), strength, gustiness.
  glm::vec4 wind{1.f, 0.f, 0.f, 0.f};
  HRL_FoliageInteractor foliage_interactors[kFoliageMaxInteractors];
  HRL_IdMap<HRL_Light*> lights;
  HRL_IdMap<HRL_VolumetricFog*> volumetric_fogs;
  HRL_IdMap<HRL_Decal*> decals;
  HRL_IdMap<HRL_Gizmo*> gizmos;
  HRL_IdMap<HRL_VFXSystem*> vfx_systems;
  HRL_IdMap<HRL_RenderTarget*> render_targets;

  //Per-scene diagnostic rendering state.
  HRL_EDebugView debug_view = HRL_DEBUG_VIEW_NONE;

  // SDF mesh-info debug overlay settings.
  HRL_id debug_mesh_info_font = HRL_INVALID_ID;
  float debug_mesh_info_text_size = 14.0f;
  glm::vec4 debug_mesh_info_text_color = glm::vec4(1.0f, 0.95f, 0.25f, 1.0f);

  // Unreal-style on-screen debug messages. Settings affect only messages
  // created after the setting is changed.
  float screen_message_text_size = 16.0f;
  glm::vec4 screen_message_text_color = glm::vec4(1.0f);
  HRL_id screen_message_font = HRL_INVALID_ID;
  HRL_id next_screen_message_id = 1;
  std::vector<HRL_ScreenMessage> screen_messages;

  // Procedural sky sphere. Disabled by default to preserve existing scenes.
  bool sky_sphere_enabled = false;
  glm::vec3 sky_top_color = glm::vec3(0.08f, 0.24f, 0.65f);
  glm::vec3 sky_horizon_color = glm::vec3(0.55f, 0.72f, 0.95f);
  glm::vec3 sky_bottom_color = glm::vec3(0.08f, 0.10f, 0.16f);
  glm::vec3 sky_rotation = glm::vec3(0.f);
  HRL_id sky_texture = HRL_INVALID_ID;

  // Equirectangular environment used by reflective 3D materials.
  bool environment_mapping_enabled = false;
  HRL_id environment_texture = HRL_INVALID_ID;

  HRL_IdMap<HRL_Viewport*> viewports;
  HRL_IdMap<HRL_Camera*> cameras;

  //Effects
  hrl_fog_t fog;
  hrl_global_volumetric_fog_t global_volumetric_fog;
  hrl_god_rays_t god_rays;

  bool ambient_occlusion_enabled = false;
  float ambient_occlusion_strength = 0.65f;
  float ambient_occlusion_radius = 1.0f;
  float ambient_occlusion_bias = 0.03f;
  float ambient_occlusion_power = 1.4f;

  // Screen-space reflections. Disabled by default.
  bool screen_space_reflections_enabled = false;
  float screen_space_reflections_strength = 0.65f;
  float screen_space_reflections_max_distance = 80.0f;
  float screen_space_reflections_thickness = 0.25f;
  float screen_space_reflections_fade_start = 0.55f;
  float screen_space_reflections_fade_end = 1.0f;
  HRL_uint screen_space_reflections_steps = 48;

  // Volumetric cloud layer. OpenGL-only renderer feature; disabled by default.
  bool volumetric_cloud_enabled = false;
  float volumetric_cloud_coverage = 0.58f;
  float volumetric_cloud_density = 1.15f;
  float volumetric_cloud_height_min = 80.0f;
  float volumetric_cloud_height_max = 180.0f;
  float volumetric_cloud_scale = 0.0040f;
  float volumetric_cloud_detail = 0.65f;
  glm::vec2 volumetric_cloud_wind = glm::vec2(0.35f, 0.18f);
  float volumetric_cloud_wind_speed = 8.0f;
  glm::vec3 volumetric_cloud_color = glm::vec3(0.93f, 0.95f, 1.0f);
  glm::vec3 volumetric_cloud_light_color = glm::vec3(1.0f, 0.96f, 0.90f);
  float volumetric_cloud_light_absorption = 1.25f;
  float volumetric_cloud_light_intensity = 1.15f;
  HRL_uint volumetric_cloud_steps = 32;
  float volumetric_cloud_max_distance = 4000.0f;

  // Global illumination. Opt-in only; default keeps the existing renderer untouched.
  bool global_illumination_enabled = false;
  HRL_EGlobalIlluminationMethod global_illumination_method = HRL_GI_DDGI;
  float global_illumination_intensity = 1.0f;

  // Shadow maps are static until geometry or a shadow-relevant light changes.
  bool shadows_dirty = true;

  // Explicit DDGI invalidation revisions. This avoids hashing/scanning the full
  // scene every frame just to detect static changes.
  uint64_t gi_geometry_revision = 1;
  uint64_t gi_lighting_revision = 1;
};


struct HRL_Context {
  //errors
  HRL_Internal_Error last_error;
  HRL_CErrorCallback error_callback;

  //window dimensions
  uint32_t window_width;
  uint32_t window_height;

  //scenes
  HRL_IdMap<hrl_scene_t*> scenes;

  //ressources copié des scenes (pour favoriser l'acces)
  HRL_IdMap<HRL_Mesh*> meshes;
  HRL_IdMap<HRL_Landscape*> landscapes;
  HRL_IdMap<HRL_Foliage*> foliage;
  HRL_IdMap<HRL_Grass*> grass;
  HRL_IdMap<HRL_Light*> lights;
  HRL_IdMap<HRL_VolumetricFog*> volumetric_fogs;
  HRL_IdMap<HRL_Decal*> decals;
  HRL_IdMap<HRL_Gizmo*> gizmos;
  HRL_IdMap<HRL_VFXSystem*> vfx_systems;
  HRL_IdMap<HRL_VFXEmitter*> vfx_emitters;
  HRL_IdMap<HRL_VFXCurve*> vfx_curves;
  HRL_IdMap<HRL_Viewport*> viewports;
  HRL_IdMap<HRL_Camera*> cameras;
  HRL_IdMap<HRL_PostProcess*> post_processes;
  HRL_IdMap<HRL_Widget*> widgets;
  HRL_IdMap<HRL_RenderTarget*> render_targets;
  HRL_IdMap<HRL_RenderPass*> render_passes;

  //global ressources
  HRL_IdMap<HRL_Material*> materials;
  HRL_IdMap<HRL_Font*> fonts;

  // 0=pending, 1=ready, 2=failed, 3=cancelled.
  std::unordered_map<HRL_id, int> async_resource_states;

  // Screenshot requests are consumed after the corresponding scene finishes
  // rendering in HRL_EndFrame().
  std::unordered_map<HRL_id, std::string> pending_screenshots;

  //debug
  //sorted by scenes
  std::unordered_map<HRL_id, DebugRenderer> debug_renderers;
  float debug_line_thickness = 1.f;


  //HUD / widget input
  float mouseX = 0.0f;
  float mouseY = 0.0f;
  bool mouseLeftDown = false;
  bool mouseLeftPressed = false;
  bool mouseLeftReleased = false;
  HRL_id mouseCaptureWidget = HRL_INVALID_ID;
  HRL_id mouseCaptureGizmo = HRL_INVALID_ID;
  HRL_EGizmoPart mouseCaptureGizmoPart = HRL_GIZMO_PART_NONE;

  double vfx_last_frame_time = 0.0;
  bool vfx_has_frame_time = false;
};


#endif