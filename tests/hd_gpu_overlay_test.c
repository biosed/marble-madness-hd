#include "hd_gpu.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, message)                                           \
    do {                                                                     \
        if (condition) {                                                     \
            printf("  ok    %s\n", message);                                \
        } else {                                                             \
            printf("  FAIL  %s\n", message);                                \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

typedef struct ProbeOverlay {
    int32_t delta_q[4];
    bool resolved;
} ProbeOverlay;

static NativeCourseCornerOverlayResult probe_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    const ProbeOverlay *overlay = context;
    if (overlay == NULL || delta_q == NULL || patch_id != 17 ||
        cell_index != 0 || corner_index >= 4) {
        return NATIVE_COURSE_CORNER_UNBOUND;
    }
    if (!overlay->resolved) return NATIVE_COURSE_CORNER_UNRESOLVED;
    *delta_q = overlay->delta_q[corner_index];
    return NATIVE_COURSE_CORNER_VALUE;
}

static const NativeCourseType types[] = {
    {.id = 0},
    {.id = 1, .render_style_id = 1,
     .flags = NATIVE_COURSE_TYPE_RENDER_TOP |
              NATIVE_COURSE_TYPE_TOP_COLLISION |
              NATIVE_COURSE_TYPE_GOAL},
};

static const NativeCourseCell cells[] = {
    {.region_id = 1, .type_id = 1, .triangle_mask = 3, .diagonal = 0},
};

static const NativeCoursePatch patches[] = {
    {.id = 17, .columns = 1, .rows = 1, .cell_size_q = 256,
     .style_id = 1, .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
     .corner_height_count = 4, .cell_count = 1},
};

static const int32_t corners[] = {0, 0, 0, 0};
static const uint8_t render_masks[] = {3};
static const NativeCoursePatchExtension patch_extensions[] = {{0, 0, 0}};
static const NativeCourseExtension extension = {
    .byte_size = sizeof(NativeCourseExtension),
    .cell_corner_deltas_q32 = corners,
    .cell_corner_delta_q32_count = 4,
    .render_triangle_masks = render_masks,
    .render_triangle_mask_count = 1,
    .patch_extensions = patch_extensions,
    .patch_extension_count = 1,
};

static NativeCourseAsset asset = {
    .magic = NATIVE_COURSE_MAGIC,
    .version_major = NATIVE_COURSE_VERSION_MAJOR,
    .version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .q_shift = NATIVE_COURSE_Q_SHIFT,
    .region_count = 1,
    .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                         NATIVE_COURSE_FEATURE_RENDER_MASKS,
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .name = "GPU OVERLAY PROBE",
    .name_length = 17,
    .bounds_max_x_q = 256,
    .bounds_max_y_q = 256,
    .bounds_max_z_q = 512,
    .types = types,
    .type_count = 2,
    .patches = patches,
    .patch_count = 1,
    .cells = cells,
    .cell_count = 1,
    .extension = &extension,
};

static NativeLevel level = {
    .name = "GPU OVERLAY PROBE",
    .spawn = {0.5f, 0.5f, 0.72f},
    .goal = {0.5f, 0.5f, 0.0f},
    .goal_radius = 0.5f,
    .time_limit = 10.0f,
    .course = &asset,
};

static RenderView overlay_view(ProbeOverlay *context, uint64_t epoch)
{
    RenderView view = {0};
    view.level = &level;
    view.course_overlays_valid = true;
    view.course_overlay_asset_hash = asset.content_hash;
    view.course_overlay_course_id = asset.course_id;
    view.course_overlay_version_major = asset.version_major;
    view.course_overlay_version_minor = asset.version_minor;
    view.course_overlay_current = (NativeCourseCornerOverlay){
        context, probe_lookup, UINT64_C(0x1122334455667788), epoch,
    };
    view.course_overlay_previous = (NativeCourseCornerOverlay){
        context, probe_lookup, UINT64_C(0x1122334455667788), epoch,
    };
    return view;
}

int main(void)
{
    ProbeOverlay overlay = {{0, 64, 128, 192}, true};
    RenderView immutable = {0};
    RenderView current;
    RenderView repeated;
    RenderView unresolved;
    HdGpuCourseMeshProbe immutable_probe;
    HdGpuCourseMeshProbe current_probe;
    HdGpuCourseMeshProbe repeated_probe;
    HdGpuCourseMeshProbe unresolved_probe;
    HdGpuCourseMeshKey key;
    HdGpuCourseMeshKey repeated_key;
    Vec3 arcade_eye;
    Vec3 wide_eye;
    Vec3 legacy_eye;
    float arcade_range;
    float legacy_range;

    puts("HD GPU overlay-aware CPU mesh probe");
    CHECK(fabsf(hd_gpu_camera_distance_scale(
                    HD_CAMERA_ARCADE, 0.155f, 0.0f) -
                (0.155f / 0.535f)) < 0.000001f,
          "arcade camera compensates for the preview marble radius");
    CHECK(fabsf(hd_gpu_camera_distance_scale(
                    HD_CAMERA_WIDE, 0.155f, 0.0f) -
                (0.155f / 0.535f) * 1.30f) < 0.000001f,
          "wide camera is an exact 30 percent pull-back A/B");
    CHECK(hd_gpu_camera_distance_scale(
              HD_CAMERA_ARCADE, 0.72f, 0.0f) == 1.0f &&
              hd_gpu_camera_distance_scale(
                  HD_CAMERA_LEGACY, 0.155f, 0.0f) == 1.0f,
          "legacy races and the legacy A/B retain the historical distance");
    CHECK(fabsf(hd_gpu_camera_distance_scale(
                    HD_CAMERA_ARCADE, 0.155f, 100.0f) -
                (0.155f / 0.535f) * 1.06f) < 0.000001f,
          "speed pull-back remains capped and composes with arcade framing");
    arcade_eye = hd_gpu_camera_eye_offset(HD_CAMERA_ARCADE, 1.0f);
    wide_eye = hd_gpu_camera_eye_offset(HD_CAMERA_WIDE, 1.0f);
    legacy_eye = hd_gpu_camera_eye_offset(HD_CAMERA_LEGACY, 1.0f);
    arcade_range = hypotf(hypotf(arcade_eye.x, arcade_eye.y), arcade_eye.z);
    legacy_range = hypotf(hypotf(legacy_eye.x, legacy_eye.y), legacy_eye.z);
    CHECK(fabsf(arcade_range - legacy_range) < 0.00001f &&
              fabsf(arcade_eye.z / arcade_range - 0.5f) < 0.000001f,
          "arcade pitch gives the measured 0.5 ground-axis screen slope "
          "without changing scale");
    CHECK(fabsf(wide_eye.x - arcade_eye.x) < 0.000001f &&
              fabsf(wide_eye.y - arcade_eye.y) < 0.000001f &&
              fabsf(wide_eye.z - arcade_eye.z) < 0.000001f,
          "wide framing keeps the measured arcade view direction");
    CHECK(hd_gpu_camera_eye_offset(HD_CAMERA_LEGACY, 1.0f).x == 31.0f &&
              hd_gpu_camera_eye_offset(HD_CAMERA_LEGACY, 1.0f).z == 36.5f,
          "legacy framing retains its historical camera pitch");
    {
        float one_tenth = hd_gpu_camera_follow_alpha(0.1f, 8.0f);
        float one_twentieth = hd_gpu_camera_follow_alpha(0.05f, 8.0f);
        float two_twentieths =
            one_twentieth + (1.0f - one_twentieth) * one_twentieth;
        CHECK(fabsf(one_tenth - two_twentieths) < 0.000001f,
              "camera follow composes identically across frame rates");
        CHECK(one_tenth > one_twentieth &&
                  hd_gpu_camera_follow_alpha(0.30f, 8.0f) ==
                      hd_gpu_camera_follow_alpha(0.25f, 8.0f),
              "low-frame-rate elapsed time is consumed up to the stall bound");
        CHECK(hd_gpu_camera_follow_alpha(NAN, 8.0f) == 0.0f &&
                  hd_gpu_camera_follow_alpha(0.1f, -1.0f) == 0.0f,
              "invalid camera timing inputs fail closed");
    }
    asset.content_hash = native_course_content_hash(&asset);
    immutable.level = &level;
    current = overlay_view(&overlay, 7);
    repeated = overlay_view(&overlay, 7);
    repeated.course_overlay_previous.generation = 99;

    CHECK(hd_gpu_probe_course_mesh(&immutable, &immutable_probe),
          "immutable mesh probe builds without a GPU device");
    CHECK(hd_gpu_probe_course_mesh(&current, &current_probe),
          "current overlay mesh probe builds without a GPU device");
    CHECK(hd_gpu_probe_course_mesh(&repeated, &repeated_probe),
          "same-epoch overlay mesh probe repeats");
    printf("  probe immutable=%016llx/%016llx/%u/%u "
           "overlay=%016llx/%016llx/%u/%u\n",
           (unsigned long long)immutable_probe.content_hash,
           (unsigned long long)immutable_probe.topology_hash,
           immutable_probe.vertex_count, immutable_probe.index_count,
           (unsigned long long)current_probe.content_hash,
           (unsigned long long)current_probe.topology_hash,
           current_probe.vertex_count, current_probe.index_count);
    printf("  terrain immutable=%u/%u z=%.3f,%.3f,%.3f "
           "overlay=%u/%u z=%.3f,%.3f,%.3f\n",
           immutable_probe.terrain_vertex_count,
           immutable_probe.terrain_index_count,
           immutable_probe.first_terrain_triangle_z[0],
           immutable_probe.first_terrain_triangle_z[1],
           immutable_probe.first_terrain_triangle_z[2],
           current_probe.terrain_vertex_count,
           current_probe.terrain_index_count,
           current_probe.first_terrain_triangle_z[0],
           current_probe.first_terrain_triangle_z[1],
           current_probe.first_terrain_triangle_z[2]);
    CHECK(immutable_probe.vertex_count == 570 &&
              immutable_probe.index_count == 852 &&
              current_probe.vertex_count == 570 &&
              current_probe.index_count == 852 &&
              immutable_probe.topology_hash ==
                  UINT64_C(0xb9c95d74d2fe400d) &&
              current_probe.topology_hash ==
                  UINT64_C(0xb9c95d74d2fe400d) &&
              immutable_probe.terrain_vertex_count == 194 &&
              immutable_probe.terrain_index_count == 288 &&
              current_probe.terrain_vertex_count == 194 &&
              current_probe.terrain_index_count == 288,
          "immutable and resolved-overlay CPU mesh counts are pinned");
    CHECK(immutable_probe.finish_vertex_count == 376 &&
              immutable_probe.finish_index_count == 564 &&
              current_probe.finish_vertex_count == 376 &&
              current_probe.finish_index_count == 564 &&
              fabsf(immutable_probe.finish_height - 0.650f) < 0.000001f &&
              fabsf(current_probe.finish_height - 0.650f) < 0.000001f,
          "finish marker is pinned to a low strip and two small flags");
    CHECK(immutable_probe.first_terrain_triangle_z[0] == 0.0f &&
              immutable_probe.first_terrain_triangle_z[1] == 0.0f &&
              immutable_probe.first_terrain_triangle_z[2] == 0.0f &&
              current_probe.first_terrain_triangle_z[0] == 0.0f &&
              current_probe.first_terrain_triangle_z[1] == 0.25f &&
              current_probe.first_terrain_triangle_z[2] == 0.75f,
          "probe pins exact immutable and resolved overlay triangle heights");
    CHECK(current_probe.vertex_count == repeated_probe.vertex_count &&
              current_probe.index_count == repeated_probe.index_count &&
              current_probe.content_hash == repeated_probe.content_hash,
          "same current epoch produces byte-stable CPU mesh evidence");
    CHECK(current_probe.content_hash != immutable_probe.content_hash,
          "resolved overlay changes terrain, fascia, normals, or finish mesh");

    key = hd_gpu_course_mesh_key(&current);
    repeated_key = hd_gpu_course_mesh_key(&repeated);
    CHECK(hd_gpu_course_mesh_key_equal(key, repeated_key),
          "same semantic identity and epoch reuse the cache key");
    repeated.course_overlay_current.generation = 8;
    repeated_key = hd_gpu_course_mesh_key(&repeated);
    CHECK(!hd_gpu_course_mesh_key_equal(key, repeated_key),
          "changed current geometry epoch invalidates the cache key");

    overlay.resolved = false;
    unresolved = overlay_view(&overlay, 8);
    CHECK(hd_gpu_probe_course_mesh(&unresolved, &unresolved_probe) &&
              unresolved_probe.content_hash != current_probe.content_hash &&
              unresolved_probe.vertex_count < current_probe.vertex_count,
          "unresolved dynamic corners suppress stale immutable terrain");
    printf("  probe unresolved=%016llx/%016llx/%u/%u\n",
           (unsigned long long)unresolved_probe.content_hash,
           (unsigned long long)unresolved_probe.topology_hash,
           unresolved_probe.vertex_count, unresolved_probe.index_count);
    CHECK(unresolved_probe.vertex_count == 376 &&
              unresolved_probe.index_count == 564 &&
              unresolved_probe.topology_hash ==
                  UINT64_C(0xa48c97bfba2f6540) &&
              unresolved_probe.terrain_vertex_count == 0 &&
              unresolved_probe.terrain_index_count == 0 &&
              unresolved_probe.finish_vertex_count == 376 &&
              unresolved_probe.finish_index_count == 564 &&
              fabsf(unresolved_probe.finish_height - 0.650f) < 0.000001f,
          "unresolved-overlay suppression mesh counts are pinned");
    unresolved.course_overlay_previous.context = &unresolved;
    CHECK(hd_gpu_probe_course_mesh(&unresolved, &repeated_probe) &&
              repeated_probe.content_hash == immutable_probe.content_hash,
          "mismatched borrowed contexts fail closed to immutable mesh");
    unresolved = current;
    unresolved.course_overlay_asset_hash ^= UINT64_C(1);
    CHECK(hd_gpu_probe_course_mesh(&unresolved, &repeated_probe) &&
              repeated_probe.content_hash == immutable_probe.content_hash &&
              repeated_probe.topology_hash == immutable_probe.topology_hash,
          "asset content mismatch fails closed to immutable mesh");
    CHECK(!hd_gpu_probe_course_mesh(NULL, &repeated_probe),
          "null RenderView fails cleanly without GPU work");

    if (failures != 0) {
        fprintf(stderr, "%d HD GPU overlay test(s) failed\n", failures);
        return 1;
    }
    puts("HD GPU overlay tests passed");
    return 0;
}
