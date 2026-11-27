#ifndef MARBLE_HD_GPU_H
#define MARBLE_HD_GPU_H

#include "render_view.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef enum HdPreset {
    HD_PRESET_LOW = 0,     /* Stock 24-CU BC-250 fallback (720p internal, 1024 shadow) */
    HD_PRESET_DEFAULT = 1, /* Unlocked BC-250 target (1080p internal, 2048 shadow, native HUD) */
    HD_PRESET_HIGH = 2,    /* Native resolution internal, 2048 shadow */
} HdPreset;

typedef enum HdCameraProfile {
    /* Preserve the arcade's measured on-screen marble scale. */
    HD_CAMERA_ARCADE = 0,
    /* User-requested 30% pull-back for direct A/B review. */
    HD_CAMERA_WIDE = 1,
    /* Historical fixed camera distance, independent of marble radius. */
    HD_CAMERA_LEGACY = 2,
} HdCameraProfile;

typedef enum HdVisualStyle {
    HD_STYLE_NEON_HD = 0,
    HD_STYLE_RETRO_1984 = 1,
} HdVisualStyle;

/*
 * Scalar-only course mesh cache identity. Overlay contexts are borrowed and
 * must never be cached; only their semantic identity/current geometry epoch
 * survive beyond the synchronous rebuild call.
 */
typedef struct HdGpuCourseMeshKey {
    const NativeLevel *level;
    const NativeCourseAsset *course;
    uint64_t course_hash;
    uint64_t overlay_identity;
    uint64_t geometry_epoch;
    uint32_t goal_x_bits;
    uint32_t goal_y_bits;
    uint32_t goal_z_bits;
    uint32_t goal_radius_bits;
} HdGpuCourseMeshKey;

typedef struct HdGpuCourseMeshProbe {
    uint64_t content_hash;
    uint64_t topology_hash;
    uint32_t vertex_count;
    uint32_t index_count;
    uint32_t vertex_capacity;
    uint32_t index_capacity;
    uint32_t terrain_vertex_count;
    uint32_t terrain_index_count;
    uint32_t finish_vertex_count;
    uint32_t finish_index_count;
    float finish_height;
    float first_terrain_triangle_z[3];
    bool all_vertices_finite;
    bool indices_in_bounds;
    uint32_t terrain_step_riser_count;
    uint32_t explicit_wall_count;
    float explicit_wall_endpoints[10][6];
    float explicit_wall_aabb_min[10][3];
    float explicit_wall_aabb_max[10][3];
} HdGpuCourseMeshProbe;

typedef struct HdGpuMarbleDepthProbe {
    uint32_t sample_ray_count;
    uint32_t unbiased_occluded_rays;
    uint32_t biased_occluded_rays;
    float max_occlusion_depth_meters;
    float depth_bias_meters;
} HdGpuMarbleDepthProbe;

static inline uint32_t hd_gpu_float_bits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static inline HdGpuCourseMeshKey hd_gpu_course_mesh_key(
    const RenderView *view)
{
    HdGpuCourseMeshKey key = {0};
    const NativeCourseCornerOverlay *overlay;
    if (view == NULL) return key;
    key.level = view->level;
    if (view->level != NULL) {
        key.course = view->level->course;
        key.goal_x_bits = hd_gpu_float_bits(view->level->goal.x);
        key.goal_y_bits = hd_gpu_float_bits(view->level->goal.y);
        key.goal_z_bits = hd_gpu_float_bits(view->level->goal.z);
        key.goal_radius_bits = hd_gpu_float_bits(view->level->goal_radius);
    }
    if (key.course == NULL) return key;
    key.course_hash = key.course->content_hash != 0
                          ? key.course->content_hash
                          : native_course_content_hash(key.course);
    overlay = render_view_course_overlay(view, key.course, false);
    if (overlay != NULL) {
        key.overlay_identity = overlay->identity;
        key.geometry_epoch = overlay->generation;
    }
    return key;
}

static inline bool hd_gpu_course_mesh_key_equal(HdGpuCourseMeshKey left,
                                                 HdGpuCourseMeshKey right)
{
    return left.level == right.level && left.course == right.course &&
           left.course_hash == right.course_hash &&
           left.overlay_identity == right.overlay_identity &&
           left.geometry_epoch == right.geometry_epoch &&
           left.goal_x_bits == right.goal_x_bits &&
           left.goal_y_bits == right.goal_y_bits &&
           left.goal_z_bits == right.goal_z_bits &&
           left.goal_radius_bits == right.goal_radius_bits;
}

/* CPU-only deterministic diagnostic; performs no SDL/GPU operation. */
bool hd_gpu_probe_course_mesh(const RenderView *view,
                              HdGpuCourseMeshProbe *probe);

typedef enum HdGpuCameraFloorSource {
    HD_GPU_CAMERA_FLOOR_RENDERED = 0,
    HD_GPU_CAMERA_FLOOR_HELD = 1,
    HD_GPU_CAMERA_FLOOR_ANCHOR = 2,
} HdGpuCameraFloorSource;

typedef struct HdGpuCameraFloorProbe {
    float height;
    NativeFaceRef face;
    HdGpuCameraFloorSource source;
    bool dynamic_overlay;
} HdGpuCameraFloorProbe;

/*
 * Pure CPU presentation-floor resolver shared by gameplay camera, pose
 * preview, and splash framing. A missing rendered face holds an explicitly
 * supplied prior camera height; otherwise it falls back to the fixed level
 * spawn anchor, never to the airborne marble.
 */
bool hd_gpu_probe_camera_floor(const RenderView *view, float x, float y,
                               bool held_height_valid, float held_height,
                               HdGpuCameraFloorProbe *probe);
bool hd_gpu_camera_floor_hold_allowed(const NativeLevel *held_level,
                                      const RenderView *view,
                                      bool held_height_valid,
                                      bool presentation_override);

typedef struct HdGpuSplashProbe {
    Vec3 marble_position;
    float marble_radius;
    Quaternion marble_orientation;
    Vec3 camera_target;
    Vec3 camera_eye;
    Vec3 camera_eye_offset;
    float camera_distance_scale;
    bool steelie_active;
    Vec3 steelie_position;
    float steelie_radius;
    uint32_t active_hazard_count;
    uint32_t ui_vertex_count;
    uint32_t ui_vertex_capacity;
    uint64_t ui_content_hash;
    float ui_min_x;
    float ui_min_y;
    float ui_max_x;
    float ui_max_y;
    bool neon_quads_cover_discard;
    bool echo_quads_cover_discard;
} HdGpuSplashProbe;

bool hd_gpu_parse_splash_preview_time(const char *text, float *out_seconds);
bool hd_gpu_parse_pose_preview(const char *text,
                               float *out_x_cells,
                               float *out_y_cells,
                               float *out_z_world,
                               bool *out_has_z);
/*
 * Pure CPU ray-sphere vs course-triangle depth occlusion oracle for the
 * speed-zero marble-centered pose-preview camera (MARBLE_POSE_PREVIEW),
 * independent of gameplay camera lag or dead-zone state.
 */
float hd_gpu_marble_depth_bias_meters(float marble_radius);
bool hd_gpu_probe_marble_depth_occlusion(const RenderView *view,
                                         HdCameraProfile profile,
                                         Vec3 marble_center,
                                         float marble_radius,
                                         HdGpuMarbleDepthProbe *probe);
bool hd_gpu_probe_splash_scene(const RenderView *view,
                               HdCameraProfile profile,
                               float splash_time,
                               int width,
                               int height,
                               HdGpuSplashProbe *probe);

/*
 * Configure HDR10 ST2084 (PQ + BT.2020) output parameters.
 * Defaults: enable_hdr = true (auto-negotiated via SDL_WindowSupportsGPUSwapchainComposition),
 * peak_nits = 800.0f, paper_white_nits = 200.0f (matching KDE SDR brightness).
 * Can also be overridden via MARBLE_HDR=0|1, MARBLE_HDR_PEAK_NITS, MARBLE_HDR_PAPER_WHITE_NITS.
 */
void hd_gpu_set_hdr_config(bool enable_hdr, float peak_nits, float paper_white_nits);
const char *hd_gpu_get_swapchain_composition_name(void);

/*
 * Common presentation-space vertical projection contract:
 * In the arcade isometric projection (sx = -8x + 8y, sy = 4x + 4y - z),
 * 1 world meter (4 cells) projects to 32*sqrt(2) px horizontally, 16*sqrt(2) px
 * along the ground forward axis (sin 30° = 0.5), and 32.0 px vertically.
 * Under our 30°-elevation 3D camera, 1 world meter of unscaled Z projects to
 * 32*sqrt(2)*cos(30°) = 16*sqrt(6) px. Scaling presentation-space world height
 * by sqrt(2/3) = 0.816496580927726f maps every world point (x, y, z) to the
 * exact arcade vertical screen offset while keeping spheres circular and
 * anchored to their scaled floor contact point (z_center_render - R ==
 * hd_gpu_render_z(z_center_world - R)).
 */
#define HD_GPU_RENDER_Z_SCALE 0.816496580927726f

static inline float hd_gpu_render_z(float world_z)
{
    return world_z * HD_GPU_RENDER_Z_SCALE;
}

static inline float hd_gpu_render_sphere_center_z(float world_center_z,
                                                  float radius)
{
    return hd_gpu_render_z(world_center_z - radius) + radius;
}

static inline Vec3 hd_gpu_render_point(Vec3 world_point)
{
    return (Vec3){
        world_point.x,
        world_point.y,
        hd_gpu_render_z(world_point.z),
    };
}

static inline Vec3 hd_gpu_render_sphere_center(Vec3 world_center, float radius)
{
    return (Vec3){
        world_center.x,
        world_center.y,
        hd_gpu_render_sphere_center_z(world_center.z, radius),
    };
}

/*
 * Select race framing before rendering. The pure scale helper is exposed for
 * deterministic CPU tests and visual-review tooling; it performs no GPU work.
 */
void hd_gpu_set_camera_profile(HdCameraProfile profile);
void hd_gpu_set_visual_style(HdVisualStyle style);
HdVisualStyle hd_gpu_get_visual_style(void);
float hd_gpu_camera_distance_scale(HdCameraProfile profile,
                                   float marble_radius, float speed);
Vec3 hd_gpu_camera_eye_offset(HdCameraProfile profile, float scale);
float hd_gpu_camera_follow_alpha(float frame_seconds, float response);

/*
 * Direct SDL_GPU window swapchain lifecycle (zero CPU readback).
 * Negotiates HDR10_ST2084 (PQ BT.2020) when supported, falling back to SDR.
 * Note: The SDL_Window must NOT have an SDL_Renderer attached.
 */
bool hd_gpu_init_window(SDL_Window *window, HdPreset preset);
bool hd_gpu_render_window(SDL_Window *window, const RenderView *view);

/*
 * Offscreen SDL_GPU rendering for SDL_Renderer bridge and --preview capture (always SDR).
 * Works under SDL_VIDEODRIVER=offscreen as well as desktop windows.
 */
bool hd_gpu_render_to_sdl_renderer(SDL_Renderer *renderer, const RenderView *view);
bool hd_gpu_render_rgba_frame(const RenderView *view, int width, int height,
                              HdPreset preset, uint8_t *rgba_out);
bool hd_gpu_save_preview_bmp(const RenderView *view, int width, int height,
                             HdPreset preset, const char *bmp_path);

/*
 * Deterministic M1/M5 GPU benchmark on Practice Race (or any NativeLevel).
 * Prints GPU device name, driver info, composition, internal/output resolution,
 * preset, average, 1% low, and worst frame time. Returns false on GPU/pipeline failure.
 */
bool hd_gpu_run_benchmark(const NativeLevel *level, int width, int height,
                          HdPreset preset, unsigned frames);

void hd_gpu_shutdown(void);

#endif
