#include "hd_gpu.h"
#include "levels_arcade_preview.h"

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
        context, probe_lookup, UINT64_C(0x1122334455667788), epoch, NULL,
    };
    view.course_overlay_previous = (NativeCourseCornerOverlay){
        context, probe_lookup, UINT64_C(0x1122334455667788), epoch, NULL,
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
    {
        static const NativeCourseWall sample_walls[] = {
            {
                .id = 1,
                .patch_id = 17,
                .type_id = 1,
                .region_id = 1,
                .flags = NATIVE_COURSE_WALL_TWO_SIDED |
                         NATIVE_COURSE_WALL_COLLIDABLE,
                .x0_q = 64,
                .y0_q = 128,
                .x1_q = 192,
                .y1_q = 128,
                .bottom0_q = 0,
                .bottom1_q = 0,
                .top0_q = 128,
                .top1_q = 128,
            },
        };
        HdGpuCourseMeshProbe wall_probe_a;
        HdGpuCourseMeshProbe wall_probe_b;
        uint32_t saved_features = asset.required_features;

        asset.required_features |= NATIVE_COURSE_FEATURE_EXPLICIT_WALLS;
        asset.walls = sample_walls;
        asset.wall_count = 1;
        asset.content_hash = native_course_content_hash(&asset);
        CHECK(hd_gpu_probe_course_mesh(&immutable, &wall_probe_a) &&
                  hd_gpu_probe_course_mesh(&immutable, &wall_probe_b),
              "explicit-wall tubular bar + end-post mesh probe builds "
              "without a GPU device");
        CHECK(wall_probe_a.terrain_vertex_count ==
                  immutable_probe.terrain_vertex_count + 352 &&
                  wall_probe_a.terrain_index_count ==
                      immutable_probe.terrain_index_count + 528 &&
                  wall_probe_a.finish_vertex_count == 376 &&
                  wall_probe_a.finish_index_count == 564 &&
                  wall_probe_a.content_hash == wall_probe_b.content_hash &&
                  wall_probe_a.topology_hash == wall_probe_b.topology_hash,
              "explicit-wall tubular bar + two end posts emit deterministic "
              "+352/+528 vertex/index geometry");
        asset.required_features = saved_features;
        asset.walls = NULL;
        asset.wall_count = 0;
        asset.content_hash = native_course_content_hash(&asset);
    }
    {
        static const struct {
            float x0_cells, y0_cells, x1_cells, y1_cells;
            float z_bot0, z_bot1;
        } expected_practice_bars[10] = {
            {24.00f, 12.00f, 24.00f, 16.00f,  0.0000f, -0.1875f},
            {12.00f, 24.00f, 16.00f, 24.00f,  0.0000f, -0.1875f},
            {24.00f, 16.00f, 28.00f, 16.00f, -0.1875f, -0.3750f},
            {16.00f, 24.00f, 16.00f, 28.00f, -0.1875f, -0.3750f},
            {24.00f, 24.00f, 28.00f, 24.00f, -0.3750f, -0.5625f},
            {24.00f, 24.00f, 24.00f, 28.00f, -0.3750f, -0.5625f},
            {30.00f, 24.00f, 34.00f, 24.00f, -0.5625f, -0.7500f},
            {24.00f, 30.00f, 24.00f, 34.00f, -0.5625f, -0.7500f},
            {52.00f, 36.50f, 52.00f, 47.00f, -1.1250f, -1.1250f},
            {36.25f, 51.00f, 48.00f, 51.00f, -1.1250f, -1.1250f},
        };
        const NativeLevel *practice_level =
            native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
        RenderView practice_view = {0};
        HdGpuCourseMeshProbe practice_probe;
        HdGpuCourseMeshProbe practice_repeat;
        bool rails_match = true;
        uint32_t w;

        practice_view.level = practice_level;
        CHECK(practice_level != NULL && practice_level->course != NULL &&
                  practice_level->course->course_id ==
                      NATIVE_COURSE_ID_PRACTICE &&
                  practice_level->course->wall_count == 10u &&
                  hd_gpu_probe_course_mesh(&practice_view, &practice_probe) &&
                  hd_gpu_probe_course_mesh(&practice_view, &practice_repeat),
              "production Practice course mesh probe builds deterministically");
        printf("  probe practice=%016llx/%016llx/%u/%u terrain=%u/%u finish=%u/%u walls=%u\n",
               (unsigned long long)practice_probe.content_hash,
               (unsigned long long)practice_probe.topology_hash,
               practice_probe.vertex_count, practice_probe.index_count,
               practice_probe.terrain_vertex_count,
               practice_probe.terrain_index_count,
               practice_probe.finish_vertex_count,
               practice_probe.finish_index_count,
               practice_probe.explicit_wall_count);
        CHECK(practice_probe.all_vertices_finite &&
                  practice_probe.indices_in_bounds &&
                  practice_probe.vertex_count > 0u &&
                  practice_probe.vertex_count <
                      practice_probe.vertex_capacity &&
                  practice_probe.index_count > 0u &&
                  practice_probe.index_count < practice_probe.index_capacity,
              "production Practice mesh vertices are finite and within GPU "
              "buffer capacity");
        CHECK(practice_probe.vertex_count == 20619u &&
                  practice_probe.index_count == 25719u &&
                  practice_probe.terrain_vertex_count == 20243u &&
                  practice_probe.terrain_index_count == 25155u &&
                  practice_probe.finish_vertex_count == 376u &&
                  practice_probe.finish_index_count == 564u &&
                  fabsf(practice_probe.finish_height - 0.650f) < 0.000001f &&
                  practice_probe.content_hash ==
                      UINT64_C(0x5fdca4bed1243f8f) &&
                  practice_probe.topology_hash ==
                      UINT64_C(0x9617b870aad2cf3e) &&
                  practice_probe.content_hash == practice_repeat.content_hash &&
                  practice_probe.topology_hash ==
                      practice_repeat.topology_hash,
              "production Practice mesh vertex/index counts and topology hash "
              "are pinned");
        if (practice_probe.explicit_wall_count != 10u) {
            rails_match = false;
        }
        for (w = 0; w < 10u && rails_match; ++w) {
            const NativeCourseWall *wall = &practice_level->course->walls[w];
            float h0 = fmaxf(0.08f,
                             native_course_q_to_float(wall->top0_q) -
                                 native_course_q_to_float(wall->bottom0_q));
            float h1 = fmaxf(0.08f,
                             native_course_q_to_float(wall->top1_q) -
                                 native_course_q_to_float(wall->bottom1_q));
            float ex0 = expected_practice_bars[w].x0_cells * 0.25f;
            float ey0 = expected_practice_bars[w].y0_cells * 0.25f;
            float ex1 = expected_practice_bars[w].x1_cells * 0.25f;
            float ey1 = expected_practice_bars[w].y1_cells * 0.25f;
            float ez0 = expected_practice_bars[w].z_bot0;
            float ez1 = expected_practice_bars[w].z_bot1;
            float exp_min_x = fminf(ex0, ex1) - 0.062f;
            float exp_max_x = fmaxf(ex0, ex1) + 0.062f;
            float exp_min_y = fminf(ey0, ey1) - 0.062f;
            float exp_max_y = fmaxf(ey0, ey1) + 0.062f;
            float exp_min_z = fminf(ez0, ez1);
            float exp_max_z = fmaxf(ez0 + h0, ez1 + h1);
            if (fabsf(practice_probe.explicit_wall_endpoints[w][0] - ex0) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_endpoints[w][1] - ey0) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_endpoints[w][2] - ez0) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_endpoints[w][3] - ex1) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_endpoints[w][4] - ey1) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_endpoints[w][5] - ez1) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_aabb_min[w][0] - exp_min_x) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_aabb_max[w][0] - exp_max_x) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_aabb_min[w][1] - exp_min_y) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_aabb_max[w][1] - exp_max_y) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_aabb_min[w][2] - exp_min_z) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_aabb_max[w][2] - exp_max_z) > 1e-5f) {
                rails_match = false;
            }
        }
        CHECK(rails_match,
              "production Practice 10 tubular rails pin exact endpoints and "
              "post-collared AABBs");
    }
    {
        float parsed_t = -1.0f;
        RenderView default_title = {0};
        RenderView preview_title = {0};
        RenderView playing_with_hazard = {0};
        NativeHazardSpec dummy_hazard_spec = {
            .type = HAZARD_ACID_OOZE,
            .radius = 0.5f,
        };
        NativeHazardState dummy_hazard = {
            .active = true,
            .type = HAZARD_ACID_OOZE,
            .effective_radius = 0.5f,
        };
        HdGpuSplashProbe def_arcade, def_arcade_repeat, def_wide, def_legacy;
        HdGpuSplashProbe prv_arcade, prv_arcade_repeat, prv_wide, prv_legacy;
        HdGpuSplashProbe playing_probe;
        static const int viewports[6][2] = {
            {1280, 720},
            {1920, 1080},
            {640, 360},
            {960, 720},
            {2560, 1080},
            {480, 720},
        };
        static const float sample_times[4] = {0.0f, 1.25f, 2.5f, 7.3f};
        bool quats_unit = true;
        bool viewports_ok = true;
        size_t v_i, t_i;

        CHECK(hd_gpu_parse_splash_preview_time("0", &parsed_t) &&
                  parsed_t == 0.0f &&
                  hd_gpu_parse_splash_preview_time("1.25", &parsed_t) &&
                  fabsf(parsed_t - 1.25f) < 1e-6f &&
                  hd_gpu_parse_splash_preview_time("3600", &parsed_t) &&
                  parsed_t == 3600.0f,
              "valid MARBLE_SPLASH_PREVIEW timestamps parse cleanly");
        CHECK(!hd_gpu_parse_splash_preview_time(NULL, &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("nan", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("inf", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("-inf", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("-0", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("-0.0", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("+1.25", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("-0.1", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("1.25abc", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time(" 1.25", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("1e39", &parsed_t) &&
                  !hd_gpu_parse_splash_preview_time("3600.1", &parsed_t),
              "non-finite, negative (including -0), signed, trailing, and "
              "overflow preview times are rejected");

        level.hazards = &dummy_hazard_spec;
        level.hazard_count = 1;

        default_title.mode = GAME_TITLE;
        default_title.level = native_practice_level();
        default_title.marble_radius = 0.72f;
        default_title.hazards = &dummy_hazard;
        default_title.hazard_count = 1;

        preview_title.mode = GAME_TITLE;
        preview_title.level = &level;
        preview_title.marble_radius = 0.155f;
        preview_title.hazards = &dummy_hazard;
        preview_title.hazard_count = 1;

        playing_with_hazard = preview_title;
        playing_with_hazard.mode = GAME_PLAYING;

        CHECK(hd_gpu_probe_splash_scene(&default_title, HD_CAMERA_ARCADE,
                                        1.25f, 1280, 720, &def_arcade) &&
                  hd_gpu_probe_splash_scene(&default_title, HD_CAMERA_ARCADE,
                                            1.25f, 1280, 720,
                                            &def_arcade_repeat) &&
                  hd_gpu_probe_splash_scene(&default_title, HD_CAMERA_WIDE,
                                            1.25f, 1280, 720, &def_wide) &&
                  hd_gpu_probe_splash_scene(&default_title, HD_CAMERA_LEGACY,
                                            1.25f, 1280, 720, &def_legacy),
              "default Practice splash probe builds across arcade/wide/legacy");
        CHECK(hd_gpu_probe_splash_scene(&preview_title, HD_CAMERA_ARCADE,
                                        1.25f, 1280, 720, &prv_arcade) &&
                  hd_gpu_probe_splash_scene(&preview_title, HD_CAMERA_ARCADE,
                                            1.25f, 1280, 720,
                                            &prv_arcade_repeat) &&
                  hd_gpu_probe_splash_scene(&preview_title, HD_CAMERA_WIDE,
                                            1.25f, 1280, 720, &prv_wide) &&
                  hd_gpu_probe_splash_scene(&preview_title, HD_CAMERA_LEGACY,
                                            1.25f, 1280, 720, &prv_legacy),
              "arcade-preview splash probe builds across arcade/wide/legacy");

        CHECK(def_arcade.ui_content_hash == def_arcade_repeat.ui_content_hash &&
                  prv_arcade.ui_content_hash ==
                      prv_arcade_repeat.ui_content_hash &&
                  memcmp(&def_arcade, &def_arcade_repeat, sizeof(def_arcade)) ==
                      0 &&
                  memcmp(&prv_arcade, &prv_arcade_repeat, sizeof(prv_arcade)) ==
                      0,
              "fixed-time splash pose and UI are deterministic on default "
              "and arcade-preview Practice");

        CHECK(fabsf(def_wide.camera_distance_scale -
                    def_arcade.camera_distance_scale * 1.30f) < 1e-5f &&
                  fabsf(prv_wide.camera_distance_scale -
                        prv_arcade.camera_distance_scale * 1.30f) < 1e-5f &&
                  fabsf(def_arcade.camera_eye_offset.z /
                            hypotf(hypotf(def_arcade.camera_eye_offset.x,
                                          def_arcade.camera_eye_offset.y),
                                   def_arcade.camera_eye_offset.z) -
                        0.5f) < 1e-5f &&
                  fabsf(def_legacy.camera_eye_offset.x /
                            def_legacy.camera_distance_scale -
                        31.0f) < 1e-4f &&
                  fabsf(def_legacy.camera_eye_offset.z /
                            def_legacy.camera_distance_scale -
                        36.5f) < 1e-4f,
              "splash camera honors arcade/wide/legacy profiles on both "
              "default and arcade-preview Practice");

        CHECK(hd_gpu_probe_splash_scene(&playing_with_hazard, HD_CAMERA_ARCADE,
                                        1.25f, 1280, 720, &playing_probe) &&
                  playing_probe.active_hazard_count == 1u &&
                  def_arcade.active_hazard_count == 0u &&
                  prv_arcade.active_hazard_count == 0u,
              "ordinary authoritative hazards render in gameplay and are "
              "suppressed by the splash render gate");
        level.hazards = NULL;
        level.hazard_count = 0;

        for (t_i = 0; t_i < 4; ++t_i) {
            HdGpuSplashProbe p_def, p_prv;
            float n_def, n_prv;
            if (!hd_gpu_probe_splash_scene(&default_title, HD_CAMERA_ARCADE,
                                           sample_times[t_i], 1280, 720,
                                           &p_def) ||
                !hd_gpu_probe_splash_scene(&preview_title, HD_CAMERA_ARCADE,
                                           sample_times[t_i], 1280, 720,
                                           &p_prv)) {
                quats_unit = false;
                break;
            }
            n_def = p_def.marble_orientation.x * p_def.marble_orientation.x +
                    p_def.marble_orientation.y * p_def.marble_orientation.y +
                    p_def.marble_orientation.z * p_def.marble_orientation.z +
                    p_def.marble_orientation.w * p_def.marble_orientation.w;
            n_prv = p_prv.marble_orientation.x * p_prv.marble_orientation.x +
                    p_prv.marble_orientation.y * p_prv.marble_orientation.y +
                    p_prv.marble_orientation.z * p_prv.marble_orientation.z +
                    p_prv.marble_orientation.w * p_prv.marble_orientation.w;
            if (!isfinite(n_def) || !isfinite(n_prv) ||
                fabsf(n_def - 1.0f) > 1e-5f || fabsf(n_prv - 1.0f) > 1e-5f) {
                quats_unit = false;
            }
        }
        CHECK(quats_unit,
              "synthetic splash marble orientation is a finite unit quaternion");

        for (v_i = 0; v_i < 6; ++v_i) {
            HdGpuSplashProbe vp;
            int w = viewports[v_i][0];
            int h = viewports[v_i][1];
            if (!hd_gpu_probe_splash_scene(&default_title, HD_CAMERA_ARCADE,
                                           1.25f, w, h, &vp) ||
                vp.ui_vertex_count == 0 ||
                vp.ui_vertex_count > vp.ui_vertex_capacity ||
                !vp.neon_quads_cover_discard ||
                !vp.echo_quads_cover_discard ||
                vp.ui_min_x < 0.0f || vp.ui_min_y < 0.0f ||
                vp.ui_max_x > (float)w || vp.ui_max_y > (float)h) {
                viewports_ok = false;
            }
        }
        CHECK(viewports_ok,
              "splash UI respects vertex capacity, discard thresholds, and "
              "viewport bounds across 720p/1080p/360p/4:3/ultrawide/narrow");
    }

    if (failures != 0) {
        fprintf(stderr, "%d HD GPU overlay test(s) failed\n", failures);
        return 1;
    }
    puts("HD GPU overlay tests passed");
    return 0;
}
