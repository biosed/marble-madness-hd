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

static NativeCourseCornerOverlayResult beginner_step_probe_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    const int32_t *delta_override = context;
    (void)patch_id;
    if (delta_override == NULL || delta_q == NULL ||
        cell_index != (28u * 129u + 24u) || corner_index >= 4u) {
        return NATIVE_COURSE_CORNER_UNBOUND;
    }
    *delta_q = delta_override[corner_index];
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

static const NativeCoursePatch *camera_test_patch(
    const NativeCourseAsset *course, uint32_t patch_id)
{
    size_t i;
    if (course == NULL) return NULL;
    for (i = 0; i < course->patch_count; ++i) {
        if (course->patches[i].id == patch_id) return &course->patches[i];
    }
    return NULL;
}

static bool camera_test_install_dynamic_state(
    NativeCourseDynamicRuntime *runtime,
    const NativeCourseDynamicSidecar *sidecar, size_t state_index)
{
    const NativeCourseDynamicProgram *program;
    const NativeCourseDynamicStatePatch *state;
    size_t span_index;

    if (runtime == NULL || sidecar == NULL || sidecar->program_count != 1) {
        return false;
    }
    program = &sidecar->programs[0];
    if (state_index >= program->state_count) return false;
    state = &program->states[state_index];
    for (span_index = 0; span_index < state->span_count; ++span_index) {
        const NativeCourseDynamicWordSpan *span = &state->spans[span_index];
        size_t end = (size_t)span->first_word + span->word_count;
        if (span->words == NULL || end > NATIVE_COURSE_DYNAMIC_WORD_COUNT) {
            return false;
        }
        memcpy(&runtime->words[span->first_word], span->words,
               span->word_count * sizeof(span->words[0]));
        memcpy(&runtime->previous_words[span->first_word], span->words,
               span->word_count * sizeof(span->words[0]));
    }
    ++runtime->generation;
    runtime->previous_generation = runtime->generation;
    ++runtime->geometry_epoch;
    runtime->previous_geometry_epoch = runtime->geometry_epoch;
    return true;
}

static void verify_camera_dynamic_states(void)
{
    size_t race;
    size_t state_total = 0;

    for (race = 0; race < NATIVE_ARCADE_PREVIEW_COUNT; ++race) {
        const NativeLevel *race_level = native_arcade_preview_level(race);
        const NativeCourseAsset *course = race_level->course;
        const NativeCourseDynamicSidecar *sidecar =
            race_level->dynamic_sidecar;
        const NativeCourseDynamicProgram *program = &sidecar->programs[0];
        size_t state_index;

        for (state_index = 0; state_index < program->state_count;
             ++state_index) {
            NativeGame game;
            NativeCourseDynamicInput input = {0};
            NativeCourseCornerOverlay overlay;
            RenderView view;
            size_t binding_index;
            size_t rendered_count = 0;
            bool state_ok = true;

            input.stream_position_valid = true;
            input.stream_position = race == NATIVE_ARCADE_PREVIEW_PRACTICE
                                        ? 0
                                        : 13;
            native_game_init(&game, race_level);
            if (!native_course_dynamic_setup(&game.course_dynamic, course,
                                             sidecar, input) ||
                !camera_test_install_dynamic_state(
                    &game.course_dynamic, sidecar, state_index)) {
                state_ok = false;
            }
            view = native_game_render_view(&game, 1.0f);
            overlay = native_course_dynamic_overlay_current(
                &game.course_dynamic);
            for (binding_index = 0;
                 state_ok && binding_index < sidecar->binding_count;
                 ++binding_index) {
                const NativeCourseDynamicCornerBinding *binding =
                    &sidecar->bindings[binding_index];
                const NativeCoursePatch *patch =
                    camera_test_patch(course, binding->patch_id);
                uint32_t column;
                uint32_t row;
                float x;
                float y;
                NativeCourseTopSample expected;
                HdGpuCameraFloorProbe floor;
                bool found;

                if (patch == NULL || patch->columns == 0 ||
                    binding->cell_index >= patch->cell_count) {
                    state_ok = false;
                    break;
                }
                column = binding->cell_index % patch->columns;
                row = binding->cell_index / patch->columns;
                x = native_course_q_to_float(patch->origin_x_q) +
                    ((float)column + 0.5f) *
                        native_course_q_to_float(patch->cell_size_q);
                y = native_course_q_to_float(patch->origin_y_q) +
                    ((float)row + 0.5f) *
                        native_course_q_to_float(patch->cell_size_q);
                found = native_course_find_visible_top_with_overlay(
                    course, &overlay, x, y, &expected);
                if (!hd_gpu_probe_camera_floor(&view, x, y, false, 0.0f,
                                               &floor)) {
                    state_ok = false;
                    break;
                }
                if (found) {
                    ++rendered_count;
                    if (floor.source != HD_GPU_CAMERA_FLOOR_RENDERED ||
                        !floor.dynamic_overlay ||
                        native_course_face_ref_compare(floor.face,
                                                       expected.ref) != 0 ||
                        fabsf(floor.height - (float)expected.height) >
                            0.000001f ||
                        !native_course_face_is_visible_with_overlay(
                            course, &overlay, floor.face)) {
                        state_ok = false;
                        break;
                    }
                } else if (floor.source != HD_GPU_CAMERA_FLOOR_ANCHOR ||
                           !isfinite(floor.height) || floor.height < -100.0f) {
                    state_ok = false;
                    break;
                }
            }
            if (state_ok) {
                HdGpuSplashProbe splash;
                if (!hd_gpu_probe_splash_scene(
                        &view, HD_CAMERA_ARCADE, 1.25f, 640, 360,
                        &splash) ||
                    !isfinite(splash.camera_target.z) ||
                    !isfinite(splash.camera_eye.z) ||
                    splash.camera_target.z < -100.0f ||
                    splash.marble_position.z < -100.0f) {
                    state_ok = false;
                }
            }
            CHECK(state_ok && rendered_count != 0,
                  race == NATIVE_ARCADE_PREVIEW_PRACTICE
                      ? "Practice camera floor matches every valid dynamic state"
                      : "Beginner camera floor matches every valid dynamic state");
            if (state_index == 0) {
                RenderView malformed = view;
                RenderView half_bound = view;
                HdGpuCameraFloorProbe held;
                HdGpuCourseMeshKey stale_key;
                malformed.course_overlay_asset_hash ^= UINT64_C(1);
                half_bound.course_overlay_live_generation = NULL;
                CHECK(hd_gpu_probe_camera_floor(
                          &malformed, race_level->spawn.x,
                          race_level->spawn.y, true, 12.5f, &held) &&
                          held.source == HD_GPU_CAMERA_FLOOR_HELD &&
                          held.height == 12.5f &&
                          hd_gpu_probe_camera_floor(
                              &half_bound, race_level->spawn.x,
                              race_level->spawn.y, true, 12.75f, &held) &&
                          held.source == HD_GPU_CAMERA_FLOOR_HELD &&
                          held.height == 12.75f,
                      race == NATIVE_ARCADE_PREVIEW_PRACTICE
                          ? "Practice malformed overlay binding fails to held camera floor"
                          : "Beginner malformed overlay binding fails to held camera floor");
                ++game.course_dynamic.geometry_epoch;
                stale_key = hd_gpu_course_mesh_key(&view);
                CHECK(hd_gpu_probe_camera_floor(
                          &view, race_level->spawn.x,
                          race_level->spawn.y, true, 13.5f, &held) &&
                          held.source == HD_GPU_CAMERA_FLOOR_HELD &&
                          held.height == 13.5f &&
                          render_view_course_overlay(
                              &view, course, false) == NULL &&
                          render_view_course_overlay(
                              &view, course, true) ==
                              &view.course_overlay_previous &&
                          stale_key.overlay_identity == 0 &&
                          stale_key.geometry_epoch == 0,
                      race == NATIVE_ARCADE_PREVIEW_PRACTICE
                          ? "Practice stale overlay is rejected by mesh and camera together"
                          : "Beginner stale overlay is rejected by mesh and camera together");
            }
            ++state_total;
        }
    }
    CHECK(state_total == 13,
          "camera dynamic sweep covers all 6 Practice and 7 Beginner states");
}

static void verify_camera_void_and_visibility(void)
{
    static const struct {
        size_t race;
        float x;
        float y;
    } hidden_ties[] = {
        {NATIVE_ARCADE_PREVIEW_PRACTICE, 7.03125f, 1.78125f},
        {NATIVE_ARCADE_PREVIEW_BEGINNER, 8.03125f, 2.78125f},
    };
    size_t i;

    {
        static const NativeCourseType stacked_types[] = {
            {.id = 0},
            {.id = 1,
             .flags = NATIVE_COURSE_TYPE_RENDER_TOP |
                      NATIVE_COURSE_TYPE_TOP_COLLISION},
        };
        static const NativeCoursePatch stacked_patches[] = {
            {.id = 1,
             .columns = 1,
             .rows = 1,
             .cell_size_q = 256,
             .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
             .corner_height_offset = 0,
             .corner_height_count = 4,
             .cell_offset = 0,
             .cell_count = 1},
            {.id = 2,
             .columns = 1,
             .rows = 1,
             .cell_size_q = 256,
             .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
             .corner_height_offset = 4,
             .corner_height_count = 4,
             .cell_offset = 1,
             .cell_count = 1},
        };
        static const NativeCourseCell stacked_cells[] = {
            {.region_id = 1, .type_id = 1, .triangle_mask = 3},
            {.region_id = 1, .type_id = 1, .triangle_mask = 3},
        };
        static const int32_t stacked_corners[] = {
            256, 256, 256, 256,
            0, 0, 0, 0,
        };
        static const uint8_t stacked_masks[] = {0, 3};
        static const NativeCourseExtension stacked_extension = {
            .byte_size = sizeof(NativeCourseExtension),
            .cell_corner_deltas_q32 = stacked_corners,
            .cell_corner_delta_q32_count = 8,
            .render_triangle_masks = stacked_masks,
            .render_triangle_mask_count = 2,
        };
        NativeCourseAsset stacked_asset = {
            .magic = NATIVE_COURSE_MAGIC,
            .version_major = NATIVE_COURSE_VERSION_MAJOR,
            .version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED,
            .q_shift = NATIVE_COURSE_Q_SHIFT,
            .region_count = 1,
            .required_features =
                NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                NATIVE_COURSE_FEATURE_RENDER_MASKS,
            .course_id = 99,
            .name = "STACKED CAMERA FLOOR",
            .name_length = 20,
            .bounds_max_x_q = 256,
            .bounds_max_y_q = 256,
            .bounds_max_z_q = 256,
            .types = stacked_types,
            .type_count = 2,
            .patches = stacked_patches,
            .patch_count = 2,
            .cells = stacked_cells,
            .cell_count = 2,
            .extension = &stacked_extension,
        };
        NativeLevel stacked_level = {
            .name = "STACKED CAMERA FLOOR",
            .spawn = {0.5f, 0.5f, 0.0f},
            .course = &stacked_asset,
        };
        RenderView stacked_view = {0};
        NativeCourseSupportQuery query = {
            .x = 0.5,
            .y = 0.5,
            .probe_z = 2.0,
            .max_below = 3.0,
        };
        NativeCourseTopSample support;
        HdGpuCameraFloorProbe floor;

        query.preferred = native_course_invalid_face_ref();
        stacked_asset.content_hash = native_course_content_hash(
            &stacked_asset);
        stacked_view.level = &stacked_level;
        CHECK(native_course_find_support(&stacked_asset, &query, &support) &&
                  support.height == 1.0 &&
                  !native_course_face_is_visible(&stacked_asset,
                                                 support.ref) &&
                  hd_gpu_probe_camera_floor(
                      &stacked_view, 0.5f, 0.5f, false, 0.0f, &floor) &&
                  floor.source == HD_GPU_CAMERA_FLOOR_RENDERED &&
                  floor.height == 0.0f &&
                  native_course_face_is_visible(&stacked_asset,
                                                floor.face),
              "hidden higher collision deck yields the lower rendered floor");
    }

    for (i = 0; i < sizeof(hidden_ties) / sizeof(hidden_ties[0]); ++i) {
        const NativeLevel *race_level =
            native_arcade_preview_level(hidden_ties[i].race);
        RenderView view = {0};
        NativeCourseSupportQuery query = {0};
        NativeCourseTopSample support;
        HdGpuCameraFloorProbe floor;
        float top = native_course_q_to_float(
            race_level->course->bounds_max_z_q);
        float bottom = native_course_q_to_float(
            race_level->course->bounds_min_z_q);

        view.level = race_level;
        query.x = hidden_ties[i].x;
        query.y = hidden_ties[i].y;
        query.probe_z = top + 1.0f;
        query.max_below = top - bottom + 2.0f;
        query.preferred = native_course_invalid_face_ref();
        CHECK(native_course_find_support(race_level->course, &query,
                                         &support) &&
                  !native_course_face_is_visible(race_level->course,
                                                 support.ref) &&
                  hd_gpu_probe_camera_floor(
                      &view, hidden_ties[i].x, hidden_ties[i].y,
                      false, 0.0f, &floor) &&
                  floor.source == HD_GPU_CAMERA_FLOOR_RENDERED &&
                  native_course_face_is_visible(race_level->course,
                                                floor.face) &&
                  fabsf(floor.height - (float)support.height) < 0.000001f,
              hidden_ties[i].race == NATIVE_ARCADE_PREVIEW_PRACTICE
                  ? "Practice hidden collision winner yields visible tied floor"
                  : "Beginner hidden collision winner yields visible tied floor");
    }

    {
        const NativeLevel *race_level = native_arcade_preview_level(
            NATIVE_ARCADE_PREVIEW_PRACTICE);
        RenderView view = {0};
        HdGpuCameraFloorProbe held;
        HdGpuCameraFloorProbe anchored;
        NativeCourseTopSample spawn_floor;
        float void_x = 0.0f;
        float void_y = 0.0f;
        float legacy_height = 0.0f;
        bool found_void = false;
        int y;
        int x;

        view.level = race_level;
        for (y = 0; y <= 100 && !found_void; ++y) {
            for (x = 0; x <= 100; ++x) {
                float height;
                float px = (float)x * 0.25f;
                float py = (float)y * 0.25f;
                if (native_level_height(race_level, px, py, &height, NULL) &&
                    height < -100.0f) {
                    void_x = px;
                    void_y = py;
                    found_void = true;
                    break;
                }
            }
        }
        CHECK(found_void &&
                  hd_gpu_probe_camera_floor(&view, void_x, void_y,
                                            true, 7.25f, &held) &&
                  held.source == HD_GPU_CAMERA_FLOOR_HELD &&
                  held.height == 7.25f &&
                  hd_gpu_probe_camera_floor(&view, void_x, void_y,
                                            false, -400.0f, &anchored) &&
                  anchored.source == HD_GPU_CAMERA_FLOOR_ANCHOR &&
                  native_course_find_visible_top(
                      race_level->course, race_level->spawn.x,
                      race_level->spawn.y, &spawn_floor) &&
                  native_course_face_ref_compare(
                      anchored.face, spawn_floor.ref) == 0 &&
                  anchored.height == (float)spawn_floor.height &&
                  anchored.height > -100.0f,
              "raw-zero void holds prior camera Z or uses fixed level anchor");

        view.elapsed = 0.1f;
        view.respawn_cue_time = 0.0f;
        CHECK(hd_gpu_camera_floor_hold_allowed(
                  race_level, &view, true, false) &&
                  !hd_gpu_camera_floor_hold_allowed(
                      native_practice_level(), &view, true, false) &&
                  !hd_gpu_camera_floor_hold_allowed(
                      race_level, &view, true, true),
              "camera hold authority is same-level gameplay only");
        view.elapsed = 0.0f;
        CHECK(!hd_gpu_camera_floor_hold_allowed(
                  race_level, &view, true, false),
              "initial camera frames reject an inherited held floor");
        view.elapsed = 0.1f;
        view.respawn_cue_time = 0.41f;
        CHECK(!hd_gpu_camera_floor_hold_allowed(
                  race_level, &view, true, false),
              "respawn camera reset rejects the pre-respawn held floor");

        view.level = native_practice_level();
        CHECK(native_level_height(view.level, 19.0f, 5.4f,
                                  &legacy_height, NULL) &&
                  hd_gpu_probe_camera_floor(&view, 19.0f, 5.4f,
                                            false, 0.0f, &anchored) &&
                  anchored.source == HD_GPU_CAMERA_FLOOR_RENDERED &&
                  anchored.height == legacy_height,
              "legacy levels preserve native_level_height camera behavior");
    }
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

    verify_camera_dynamic_states();
    verify_camera_void_and_visibility();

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
              fabsf(immutable_probe.finish_height -
                    hd_gpu_render_z(0.650f)) < 0.000001f &&
              fabsf(current_probe.finish_height -
                    hd_gpu_render_z(0.650f)) < 0.000001f,
          "finish marker is pinned to a low strip and two small flags");
    CHECK(immutable_probe.first_terrain_triangle_z[0] == 0.0f &&
              immutable_probe.first_terrain_triangle_z[1] == 0.0f &&
              immutable_probe.first_terrain_triangle_z[2] == 0.0f &&
              current_probe.first_terrain_triangle_z[0] == 0.0f &&
              fabsf(current_probe.first_terrain_triangle_z[1] -
                    hd_gpu_render_z(0.25f)) < 0.000001f &&
              fabsf(current_probe.first_terrain_triangle_z[2] -
                    hd_gpu_render_z(0.75f)) < 0.000001f,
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
              fabsf(unresolved_probe.finish_height -
                    hd_gpu_render_z(0.650f)) < 0.000001f,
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
                  wall_probe_a.explicit_wall_count == 1u &&
                  fabsf(wall_probe_a.explicit_wall_endpoints[0][0] - 0.25f) <
                      1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_endpoints[0][1] - 0.50f) <
                      1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_endpoints[0][2] - 0.00f) <
                      1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_endpoints[0][3] - 0.75f) <
                      1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_endpoints[0][4] - 0.50f) <
                      1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_endpoints[0][5] - 0.00f) <
                      1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_aabb_min[0][0] -
                        (0.25f - 0.062f)) < 1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_aabb_max[0][0] -
                        (0.75f + 0.062f)) < 1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_aabb_min[0][1] -
                        (0.50f - 0.062f)) < 1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_aabb_max[0][1] -
                        (0.50f + 0.062f)) < 1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_aabb_min[0][2] - 0.00f) <
                      1e-5f &&
                  fabsf(wall_probe_a.explicit_wall_aabb_max[0][2] -
                        hd_gpu_render_z(0.50f)) < 1e-5f &&
                  wall_probe_a.content_hash == wall_probe_b.content_hash &&
                  wall_probe_a.topology_hash == wall_probe_b.topology_hash,
              "explicit-wall tubular bar + two end posts emit deterministic "
              "+352/+528 vertex/index geometry and pinned AABB");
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
            {24.750f, 12.750f, 24.750f, 16.250f,  0.0000f, -0.1875f},
            {12.750f, 24.750f, 16.250f, 24.750f,  0.0000f, -0.1875f},
            {24.750f, 16.250f, 28.250f, 16.250f, -0.1875f, -0.3750f},
            {16.250f, 24.750f, 16.250f, 28.250f, -0.1875f, -0.3750f},
            {24.750f, 24.750f, 28.250f, 24.750f, -0.3750f, -0.5625f},
            {24.750f, 24.750f, 24.750f, 28.250f, -0.3750f, -0.5625f},
            {30.750f, 24.750f, 34.250f, 24.750f, -0.5625f, -0.7500f},
            {24.750f, 30.750f, 24.750f, 34.250f, -0.5625f, -0.7500f},
            {52.875f, 37.375f, 52.875f, 47.625f, -1.1250f, -1.1250f},
            {37.125f, 51.875f, 48.625f, 51.875f, -1.1250f, -1.1250f},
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
                  practice_level->course->extension != NULL &&
                  practice_level->course->extension->wall_collision_boxes !=
                      NULL &&
                  practice_level->course->extension
                          ->wall_collision_box_count == 10u &&
                  hd_gpu_probe_course_mesh(&practice_view, &practice_probe) &&
                  hd_gpu_probe_course_mesh(&practice_view, &practice_repeat),
              "production Practice course mesh probe builds deterministically");
        printf("  probe practice=%016llx/%016llx/%u/%u terrain=%u/%u finish=%u/%u walls=%u step_risers=%u\n",
               (unsigned long long)practice_probe.content_hash,
               (unsigned long long)practice_probe.topology_hash,
               practice_probe.vertex_count, practice_probe.index_count,
               practice_probe.terrain_vertex_count,
               practice_probe.terrain_index_count,
               practice_probe.finish_vertex_count,
               practice_probe.finish_index_count,
               practice_probe.explicit_wall_count,
               practice_probe.terrain_step_riser_count);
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
                  practice_probe.terrain_step_riser_count == 0u &&
                  fabsf(practice_probe.finish_height -
                        hd_gpu_render_z(0.650f)) < 0.000001f &&
                  practice_probe.content_hash ==
                      UINT64_C(0x93ba8760a4882ed1) &&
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
            const NativeCourseWallCollisionBox *cbox =
                &practice_level->course->extension->wall_collision_boxes[w];
            float cmin_x = native_course_q_to_float(cbox->min_x_q);
            float cmin_y = native_course_q_to_float(cbox->min_y_q);
            float cmax_x = native_course_q_to_float(cbox->max_x_q);
            float cmax_y = native_course_q_to_float(cbox->max_y_q);
            float r_half = 0.5f * fminf(cmax_x - cmin_x, cmax_y - cmin_y);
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
            float raw_ez0 = expected_practice_bars[w].z_bot0;
            float raw_ez1 = expected_practice_bars[w].z_bot1;
            float ez0 = hd_gpu_render_z(raw_ez0);
            float ez1 = hd_gpu_render_z(raw_ez1);
            float exp_min_x = fminf(ex0, ex1) - 0.062f;
            float exp_max_x = fmaxf(ex0, ex1) + 0.062f;
            float exp_min_y = fminf(ey0, ey1) - 0.062f;
            float exp_max_y = fmaxf(ey0, ey1) + 0.062f;
            float exp_min_z = hd_gpu_render_z(fminf(raw_ez0, raw_ez1));
            float exp_max_z =
                hd_gpu_render_z(fmaxf(raw_ez0 + h0, raw_ez1 + h1));
            if (fabsf(fminf(ex0, ex1) - (cmin_x + r_half)) > 1e-5f ||
                fabsf(fmaxf(ex0, ex1) - (cmax_x - r_half)) > 1e-5f ||
                fabsf(fminf(ey0, ey1) - (cmin_y + r_half)) > 1e-5f ||
                fabsf(fmaxf(ey0, ey1) - (cmax_y - r_half)) > 1e-5f ||
                fabsf(practice_probe.explicit_wall_endpoints[w][0] - ex0) > 1e-5f ||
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
              "production Practice 10 tubular rails pin exact collision-box "
              "centerline endpoints and post-collared AABBs");
        {
            static const uint32_t perm[10] = {8u, 1u, 5u, 3u, 4u,
                                              2u, 6u, 7u, 0u, 9u};
            static const uint32_t arb_ids[10] = {77u,  42u,  301u, 19u,  888u,
                                                 503u, 604u, 705u, 12u, 1008u};
            NativeCourseWall reordered_walls[10];
            NativeCourseWallCollisionBox reordered_boxes[10];
            NativeCourseExtension reordered_ext =
                *practice_level->course->extension;
            NativeCourseAsset reordered_asset = *practice_level->course;
            NativeLevel reordered_level = *practice_level;
            RenderView reordered_view = {0};
            HdGpuCourseMeshProbe reordered_probe;
            bool reordered_ok = true;

            for (w = 0; w < 10u; ++w) {
                reordered_walls[w] = practice_level->course->walls[perm[w]];
                reordered_walls[w].id = arb_ids[w];
                reordered_boxes[w] =
                    practice_level->course->extension
                        ->wall_collision_boxes[perm[w]];
            }
            reordered_ext.wall_collision_boxes = reordered_boxes;
            reordered_asset.walls = reordered_walls;
            reordered_asset.extension = &reordered_ext;
            reordered_asset.content_hash =
                native_course_content_hash(&reordered_asset);
            reordered_level.course = &reordered_asset;
            reordered_view.level = &reordered_level;
            CHECK(native_course_validate(&reordered_asset, NULL) &&
                      hd_gpu_probe_course_mesh(&reordered_view,
                                               &reordered_probe) &&
                      reordered_probe.explicit_wall_count == 10u,
                  "valid arbitrary-ID + reordered-pair Practice asset "
                  "validates and builds mesh");
            for (w = 0; w < 10u && reordered_ok; ++w) {
                uint32_t orig_w = perm[w];
                int k;
                for (k = 0; k < 6; ++k) {
                    if (fabsf(reordered_probe.explicit_wall_endpoints[w][k] -
                              practice_probe
                                  .explicit_wall_endpoints[orig_w][k]) >
                        1e-5f) {
                        reordered_ok = false;
                    }
                }
                for (k = 0; k < 3; ++k) {
                    if (fabsf(reordered_probe.explicit_wall_aabb_min[w][k] -
                              practice_probe
                                  .explicit_wall_aabb_min[orig_w][k]) >
                            1e-5f ||
                        fabsf(reordered_probe.explicit_wall_aabb_max[w][k] -
                              practice_probe
                                  .explicit_wall_aabb_max[orig_w][k]) >
                            1e-5f) {
                        reordered_ok = false;
                    }
                }
            }
            CHECK(reordered_ok,
                  "wall_collision_boxes bind strictly by wall array index "
                  "across arbitrary non-dense IDs and reordered wall/box "
                  "pairs");
            for (w = 0; w < 10u; ++w) {
                reordered_walls[w] = practice_level->course->walls[w];
                reordered_boxes[w] =
                    practice_level->course->extension->wall_collision_boxes[w];
            }
            /* Reverse sloped vertical Bar 0 and sloped horizontal Bar 4. */
            {
                static const size_t rev_indices[2] = {0u, 4u};
                size_t ri;
                bool rev_ok = true;
                for (ri = 0; ri < 2u; ++ri) {
                    size_t idx = rev_indices[ri];
                    NativeCourseWall orig = reordered_walls[idx];
                    reordered_walls[idx].x0_q = orig.x1_q;
                    reordered_walls[idx].y0_q = orig.y1_q;
                    reordered_walls[idx].x1_q = orig.x0_q;
                    reordered_walls[idx].y1_q = orig.y0_q;
                    reordered_walls[idx].bottom0_q = orig.bottom1_q;
                    reordered_walls[idx].bottom1_q = orig.bottom0_q;
                    reordered_walls[idx].top0_q = orig.top1_q;
                    reordered_walls[idx].top1_q = orig.top0_q;
                }
                reordered_asset.content_hash =
                    native_course_content_hash(&reordered_asset);
                CHECK(native_course_validate(&reordered_asset, NULL) &&
                          hd_gpu_probe_course_mesh(&reordered_view,
                                                   &reordered_probe) &&
                          reordered_probe.explicit_wall_count == 10u,
                      "reversed Practice wall endpoints validate and build "
                      "mesh");
                for (ri = 0; ri < 2u && rev_ok; ++ri) {
                    size_t idx = rev_indices[ri];
                    int k;
                    for (k = 0; k < 3; ++k) {
                        if (fabsf(reordered_probe
                                      .explicit_wall_endpoints[idx][k] -
                                  practice_probe
                                      .explicit_wall_endpoints[idx][k + 3]) >
                                1e-5f ||
                            fabsf(reordered_probe
                                      .explicit_wall_endpoints[idx][k + 3] -
                                  practice_probe
                                      .explicit_wall_endpoints[idx][k]) >
                                1e-5f ||
                            fabsf(reordered_probe
                                      .explicit_wall_aabb_min[idx][k] -
                                  practice_probe
                                      .explicit_wall_aabb_min[idx][k]) >
                                1e-5f ||
                            fabsf(reordered_probe
                                      .explicit_wall_aabb_max[idx][k] -
                                  practice_probe
                                      .explicit_wall_aabb_max[idx][k]) >
                                1e-5f) {
                            rev_ok = false;
                        }
                    }
                }
                CHECK(rev_ok,
                      "reversed Practice wall endpoints swap z_bot0/z_bot1 "
                      "with endpoint direction and preserve spatial deck "
                      "slope and AABB");
            }
            /* Aspect-mismatched vertical walls: wide-X box on Bar 0 and
             * square box on Bar 3 must still orient vertically along Y. */
            reordered_walls[0] = practice_level->course->walls[0];
            reordered_walls[4] = practice_level->course->walls[4];
            reordered_boxes[0].min_x_q = 1344;
            reordered_boxes[0].max_x_q = 1728; /* span_x = 1.50m > span_y = 1.25m */
            reordered_boxes[0].min_y_q = 768;
            reordered_boxes[0].max_y_q = 1088;
            reordered_boxes[3].min_x_q = 928;
            reordered_boxes[3].max_x_q = 1248; /* span_x = 1.25m == span_y = 1.25m */
            reordered_boxes[3].min_y_q = 1536;
            reordered_boxes[3].max_y_q = 1856;
            reordered_asset.content_hash =
                native_course_content_hash(&reordered_asset);
            CHECK(native_course_validate(&reordered_asset, NULL) &&
                      hd_gpu_probe_course_mesh(&reordered_view,
                                               &reordered_probe) &&
                      reordered_probe.explicit_wall_count == 10u &&
                      fabsf(reordered_probe.explicit_wall_endpoints[0][0] -
                            6.0f) <= 1e-5f &&
                      fabsf(reordered_probe.explicit_wall_endpoints[0][3] -
                            6.0f) <= 1e-5f &&
                      fabsf(reordered_probe.explicit_wall_endpoints[0][1] -
                            3.3125f) <= 1e-5f &&
                      fabsf(reordered_probe.explicit_wall_endpoints[0][4] -
                            3.9375f) <= 1e-5f &&
                      fabsf(reordered_probe.explicit_wall_endpoints[3][0] -
                            4.25f) <= 1e-5f &&
                      fabsf(reordered_probe.explicit_wall_endpoints[3][3] -
                            4.25f) <= 1e-5f &&
                      fabsf(reordered_probe.explicit_wall_endpoints[3][1] -
                            6.3125f) <= 1e-5f &&
                      fabsf(reordered_probe.explicit_wall_endpoints[3][4] -
                            6.9375f) <= 1e-5f,
                  "vertical walls with wide-X or square collision boxes "
                  "derive vertical rail orientation from the authored wall "
                  "axis");
        }
    }
    {
        const NativeLevel *beginner_level =
            native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
        RenderView beginner_view = {0};
        HdGpuCourseMeshProbe beginner_probe;
        HdGpuCourseMeshProbe beginner_repeat;
        HdGpuCourseMeshProbe beginner_dyn_probe;
        const int32_t raised_cell_24_28[4] = {0, 0, 0, 0};

        beginner_view.level = beginner_level;
        CHECK(beginner_level != NULL && beginner_level->course != NULL &&
                  beginner_level->course->course_id ==
                      NATIVE_COURSE_ID_BEGINNER &&
                  (beginner_level->course->required_features &
                   NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) != 0 &&
                  hd_gpu_probe_course_mesh(&beginner_view, &beginner_probe) &&
                  hd_gpu_probe_course_mesh(&beginner_view, &beginner_repeat),
              "production Beginner course mesh probe builds deterministically");
        printf("  probe beginner=%016llx/%016llx/%u/%u terrain=%u/%u finish=%u/%u step_risers=%u\n",
               (unsigned long long)beginner_probe.content_hash,
               (unsigned long long)beginner_probe.topology_hash,
               beginner_probe.vertex_count, beginner_probe.index_count,
               beginner_probe.terrain_vertex_count,
               beginner_probe.terrain_index_count,
               beginner_probe.finish_vertex_count,
               beginner_probe.finish_index_count,
               beginner_probe.terrain_step_riser_count);
        CHECK(beginner_probe.all_vertices_finite &&
                  beginner_probe.indices_in_bounds &&
                  beginner_probe.vertex_count == 23657u &&
                  beginner_probe.index_count == 28311u &&
                  beginner_probe.terrain_vertex_count == 23281u &&
                  beginner_probe.terrain_index_count == 27747u &&
                  beginner_probe.finish_vertex_count == 376u &&
                  beginner_probe.finish_index_count == 564u &&
                  beginner_probe.terrain_step_riser_count == 277u &&
                  beginner_probe.content_hash ==
                      UINT64_C(0x2cd4fb9d8908e8ec) &&
                  beginner_probe.topology_hash ==
                      UINT64_C(0xcba008aa7e240ba7) &&
                  beginner_probe.vertex_count <
                      beginner_probe.vertex_capacity &&
                  beginner_probe.index_count < beginner_probe.index_capacity &&
                  beginner_probe.content_hash == beginner_repeat.content_hash &&
                  beginner_probe.topology_hash ==
                      beginner_repeat.topology_hash,
              "production Beginner mesh emits 277 terrain-step vertical quads "
              "(23,657 vertices / 28,311 indices)");
        beginner_view.course_overlays_valid = true;
        beginner_view.course_overlay_asset_hash =
            beginner_level->course->content_hash != 0
                ? beginner_level->course->content_hash
                : native_course_content_hash(beginner_level->course);
        beginner_view.course_overlay_course_id =
            beginner_level->course->course_id;
        beginner_view.course_overlay_version_major =
            beginner_level->course->version_major;
        beginner_view.course_overlay_version_minor =
            beginner_level->course->version_minor;
        beginner_view.course_overlay_current = (NativeCourseCornerOverlay){
            raised_cell_24_28, beginner_step_probe_lookup,
            UINT64_C(0x33445566778899aa), 7u, NULL,
        };
        beginner_view.course_overlay_previous =
            beginner_view.course_overlay_current;
        CHECK(hd_gpu_probe_course_mesh(&beginner_view, &beginner_dyn_probe) &&
                  beginner_dyn_probe.all_vertices_finite &&
                  beginner_dyn_probe.indices_in_bounds &&
                  beginner_dyn_probe.terrain_step_riser_count ==
                      beginner_probe.terrain_step_riser_count + 2u &&
                  beginner_dyn_probe.vertex_count ==
                      beginner_probe.vertex_count + 8u &&
                  beginner_dyn_probe.index_count ==
                      beginner_probe.index_count + 12u &&
                  beginner_dyn_probe.content_hash !=
                      beginner_probe.content_hash,
              "Beginner terrain-step mesh responds cleanly to dynamic overlay "
              "updates (+2 risers / +8 verts / +12 indices when (24,28) is "
              "raised above its West/East neighbors)");
    }
    {
        const NativeLevel *practice_level =
            native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
        const NativeLevel *beginner_level =
            native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
        const NativeLevel *legacy_practice = native_practice_level();
        RenderView practice_view = {0};
        RenderView beginner_view = {0};
        RenderView legacy_view = {0};
        HdGpuMarbleDepthProbe p_step, p_step_repeat, p_corn, p_rim, p_deep;
        HdGpuMarbleDepthProbe p_cbar, p_cbars, p_bar6_far, p_lip_far;
        HdGpuMarbleDepthProbe p_r072_rail, p_r072_lip, p_r072_pyr,
            p_r072_bridge, p_r072_legacy;
        float z_step = 0.0f, z_corn = 0.0f, z_rim = 0.0f;
        float z_cbar = 0.0f, z_cbars = 0.0f, z_bar6 = 0.0f, z_lip = 0.0f;
        float z_beg_bridge = 0.0f;
        float px = 0.0f, py = 0.0f, pz = 0.0f;
        bool has_z = false;

        practice_view.level = practice_level;
        beginner_view.level = beginner_level;
        legacy_view.level = legacy_practice;
        CHECK(native_level_height(practice_level, 30.30f * 0.25f,
                                  32.25f * 0.25f, &z_step, NULL) &&
                  native_level_height(practice_level, 33.80f * 0.25f,
                                      30.80f * 0.25f, &z_corn, NULL) &&
                  native_level_height(practice_level, 29.26f * 0.25f,
                                      24.61f * 0.25f, &z_rim, NULL) &&
                  native_level_height(practice_level, 51.81f * 0.25f,
                                      41.96f * 0.25f, &z_cbar, NULL) &&
                  native_level_height(practice_level, 52.07f * 0.25f,
                                      41.98f * 0.25f, &z_cbars, NULL) &&
                  native_level_height(practice_level, 32.00f * 0.25f,
                                      24.00f * 0.25f, &z_bar6, NULL) &&
                  native_level_height(practice_level, 29.50f * 0.25f,
                                      32.25f * 0.25f, &z_lip, NULL) &&
                  native_level_height(beginner_level, 54.00f * 0.25f,
                                      54.00f * 0.25f, &z_beg_bridge, NULL),
              "Practice and Beginner depth-probe sample positions resolve "
              "valid floor heights");
        CHECK(fabsf(hd_gpu_marble_depth_bias_meters(0.155f) - 0.062f) <
                  1e-6f &&
                  fabsf(hd_gpu_marble_depth_bias_meters(0.72f) - 0.062f) <
                      1e-6f &&
                  fabsf(hd_gpu_marble_depth_bias_meters(0.10f) - 0.040f) <
                      1e-6f &&
                  hd_gpu_marble_depth_bias_meters(0.0f) == 0.0f &&
                  hd_gpu_marble_depth_bias_meters(-0.155f) == 0.0f,
              "marble depth bias helper scales as 0.40 * radius with a strict "
              "0.062m absolute cap for R=0.72");
        CHECK(hd_gpu_probe_marble_depth_occlusion(
                  &practice_view, HD_CAMERA_ARCADE,
                  (Vec3){30.30f * 0.25f, 32.25f * 0.25f, z_step + 0.155f},
                  0.155f, &p_step) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){30.30f * 0.25f, 32.25f * 0.25f, z_step + 0.155f},
                      0.155f, &p_step_repeat) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){33.80f * 0.25f, 30.80f * 0.25f, z_corn + 0.155f},
                      0.155f, &p_corn) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){29.26f * 0.25f, 24.61f * 0.25f, z_rim + 0.155f},
                      0.155f, &p_rim) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){28.00f * 0.25f, 24.50f * 0.25f, -0.750f + 0.155f},
                      0.155f, &p_deep) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){51.81f * 0.25f, 41.96f * 0.25f, z_cbar + 0.155f},
                      0.155f, &p_cbar) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){52.07f * 0.25f, 41.98f * 0.25f, z_cbars + 0.155f},
                      0.155f, &p_cbars) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){32.00f * 0.25f, 24.00f * 0.25f, z_bar6 + 0.155f},
                      0.155f, &p_bar6_far) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){29.50f * 0.25f, 32.25f * 0.25f, z_lip + 0.155f},
                      0.155f, &p_lip_far),
              "R=0.155 Practice marble depth occlusion probes build "
              "deterministically");
        printf("  depth probe R=0.155 cstep=%u->%u/%u (max=%.4fm) ccorn=%u->%u/%u crim=%u->%u/%u cdeep=%u->%u/%u cbar=%u->%u cbarS=%u->%u bar6_far=%u->%u lip_far=%u->%u\n",
               p_step.unbiased_occluded_rays, p_step.biased_occluded_rays,
               p_step.sample_ray_count, p_step.max_occlusion_depth_meters,
               p_corn.unbiased_occluded_rays, p_corn.biased_occluded_rays,
               p_corn.sample_ray_count,
               p_rim.unbiased_occluded_rays, p_rim.biased_occluded_rays,
               p_rim.sample_ray_count,
               p_deep.unbiased_occluded_rays, p_deep.biased_occluded_rays,
               p_deep.sample_ray_count,
               p_cbar.unbiased_occluded_rays, p_cbar.biased_occluded_rays,
               p_cbars.unbiased_occluded_rays, p_cbars.biased_occluded_rays,
               p_bar6_far.unbiased_occluded_rays,
               p_bar6_far.biased_occluded_rays,
               p_lip_far.unbiased_occluded_rays,
               p_lip_far.biased_occluded_rays);
        CHECK(p_step.sample_ray_count == p_step_repeat.sample_ray_count &&
                  p_step.unbiased_occluded_rays ==
                      p_step_repeat.unbiased_occluded_rays &&
                  p_step.biased_occluded_rays ==
                      p_step_repeat.biased_occluded_rays &&
                  p_step.depth_bias_meters == p_step_repeat.depth_bias_meters &&
                  p_step.max_occlusion_depth_meters ==
                      p_step_repeat.max_occlusion_depth_meters &&
                  p_step.sample_ray_count == 293u &&
                  p_step.unbiased_occluded_rays == 15u &&
                  p_step.max_occlusion_depth_meters <=
                      p_step.depth_bias_meters &&
                  p_step.biased_occluded_rays == 0u &&
                  p_corn.unbiased_occluded_rays == 0u &&
                  p_corn.biased_occluded_rays == 0u &&
                  p_rim.unbiased_occluded_rays == 167u &&
                  p_rim.biased_occluded_rays == 88u &&
                  p_cbar.unbiased_occluded_rays == 5u &&
                  p_cbar.biased_occluded_rays == 5u &&
                  p_cbars.unbiased_occluded_rays == 38u &&
                  p_cbars.biased_occluded_rays == 33u &&
                  p_bar6_far.unbiased_occluded_rays == 30u &&
                  p_bar6_far.biased_occluded_rays == 21u &&
                  p_lip_far.unbiased_occluded_rays == 8u &&
                  p_lip_far.biased_occluded_rays == 0u &&
                  p_deep.unbiased_occluded_rays == 293u &&
                  p_deep.biased_occluded_rays == 293u,
              "0.062m-capped marble depth bias clears cstep/crim grazing "
              "overlaps while preserving far-side rail, low-lip, and pyramid "
              "occlusion");
        CHECK(hd_gpu_probe_marble_depth_occlusion(
                  &practice_view, HD_CAMERA_ARCADE,
                  (Vec3){51.20f * 0.25f, 42.00f * 0.25f, -1.60f + 0.72f},
                  0.72f, &p_r072_rail) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){27.50f * 0.25f, 32.25f * 0.25f, -1.125f + 0.72f},
                      0.72f, &p_r072_lip) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &practice_view, HD_CAMERA_ARCADE,
                      (Vec3){26.50f * 0.25f, 23.50f * 0.25f, -0.75f + 0.72f},
                      0.72f, &p_r072_pyr) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &beginner_view, HD_CAMERA_ARCADE,
                      (Vec3){52.00f * 0.25f, 52.00f * 0.25f,
                             z_beg_bridge - 0.95f + 0.72f},
                      0.72f, &p_r072_bridge) &&
                  hd_gpu_probe_marble_depth_occlusion(
                      &legacy_view, HD_CAMERA_ARCADE,
                      (Vec3){13.20f, 17.50f, 4.20f + 0.72f},
                      0.72f, &p_r072_legacy),
              "R=0.72 far-side rail, lip, pyramid, bridge, and legacy surface "
              "controls build deterministically");
        printf("  depth probe R=0.72 rail=%u->%u lip=%u->%u pyr=%u->%u bridge=%u->%u legacy_rail=%u->%u (bias=%.3fm)\n",
               p_r072_rail.unbiased_occluded_rays,
               p_r072_rail.biased_occluded_rays,
               p_r072_lip.unbiased_occluded_rays,
               p_r072_lip.biased_occluded_rays,
               p_r072_pyr.unbiased_occluded_rays,
               p_r072_pyr.biased_occluded_rays,
               p_r072_bridge.unbiased_occluded_rays,
               p_r072_bridge.biased_occluded_rays,
               p_r072_legacy.unbiased_occluded_rays,
               p_r072_legacy.biased_occluded_rays,
               p_r072_rail.depth_bias_meters);
        CHECK(fabsf(p_r072_rail.depth_bias_meters - 0.062f) < 1e-6f &&
                  p_r072_rail.unbiased_occluded_rays == 13u &&
                  p_r072_rail.biased_occluded_rays == 10u &&
                  p_r072_lip.unbiased_occluded_rays == 3u &&
                  p_r072_lip.biased_occluded_rays == 1u &&
                  p_r072_pyr.unbiased_occluded_rays == 19u &&
                  p_r072_pyr.biased_occluded_rays == 19u &&
                  p_r072_bridge.unbiased_occluded_rays == 81u &&
                  p_r072_bridge.biased_occluded_rays == 77u &&
                  p_r072_legacy.unbiased_occluded_rays == 39u &&
                  p_r072_legacy.biased_occluded_rays == 37u,
              "0.062m cap preserves R=0.72 far-side rail, low-lip, pyramid, "
              "bridge, and legacy surface occlusion");
        {
            /*
             * Common Render-Space Height Contract (HD_GPU_RENDER_Z_SCALE =
             * sqrt(2/3)):
             * 1. At 30 deg arcade camera pitch (cos(pitch) = sqrt(3)/2),
             *    scaling presentation-space Z by sqrt(2/3) makes vertical
             *    world height project with foreshortening
             *    sqrt(2/3) * sqrt(3)/2 = 1/sqrt(2), matching the horizontal
             *    isometric ground-axis foreshortening 1/sqrt(2) (32 px/m).
             * 2. Sphere centers map as z_render = z_raw * sqrt(2/3) + R *
             *    (1 - sqrt(2/3)), keeping radius R isotropic (circular
             *    silhouette) and preserving exact floor contact:
             *    hd_gpu_render_sphere_center_z(z_floor + R, R) - R ==
             *    hd_gpu_render_z(z_floor).
             * 3. Relative-Z origin invariance: shifting a level and marble by
             *    any constant delta_z shifts all render-space Z coordinates by
             *    HD_GPU_RENDER_Z_SCALE * delta_z, leaving camera-relative
             *    vectors (p_render - eye_render) identically invariant.
             */
            float cos_pitch_30 = 0.5f * sqrtf(3.0f);
            float horiz_foreshortening = 1.0f / sqrtf(2.0f);
            float vert_foreshortening = HD_GPU_RENDER_Z_SCALE * cos_pitch_30;
            float z_floors[4] = {0.0f, -0.5625f, -3.75f, 10.0f};
            float radii[2] = {0.155f, 0.72f};
            bool contact_ok = true;
            bool origin_invariance_ok = true;
            size_t fi, ri;

            for (fi = 0; fi < 4u; ++fi) {
                float zf = z_floors[fi];
                float dz = 17.375f;
                Vec3 pt0 = hd_gpu_render_point((Vec3){3.5f, 4.25f, zf});
                Vec3 pt1 = hd_gpu_render_point((Vec3){3.5f, 4.25f, zf + dz});
                if (fabsf((pt1.z - pt0.z) - hd_gpu_render_z(dz)) > 1e-5f) {
                    origin_invariance_ok = false;
                }
                for (ri = 0; ri < 2u; ++ri) {
                    float r = radii[ri];
                    float zc_render =
                        hd_gpu_render_sphere_center_z(zf + r, r);
                    float zf_render = hd_gpu_render_z(zf);
                    float zc_shift =
                        hd_gpu_render_sphere_center_z(zf + dz + r, r);
                    if (fabsf((zc_render - r) - zf_render) > 1e-6f) {
                        contact_ok = false;
                    }
                    if (fabsf((zc_shift - zc_render) - hd_gpu_render_z(dz)) >
                        1e-5f) {
                        origin_invariance_ok = false;
                    }
                }
            }
            CHECK(fabsf(HD_GPU_RENDER_Z_SCALE * HD_GPU_RENDER_Z_SCALE -
                        (2.0f / 3.0f)) < 1e-6f &&
                      fabsf(vert_foreshortening - horiz_foreshortening) <
                          1e-6f &&
                      contact_ok && origin_invariance_ok,
                  "sqrt(2/3) render-space height contract pins arcade 1:1 "
                  "vertical/horizontal projection, isotropic sphere floor "
                  "contact, and Z-origin invariance");
        }
        CHECK(hd_gpu_parse_pose_preview("51.81,41.96", &px, &py, &pz, &has_z) &&
                  fabsf(px - 51.81f) < 1e-5f && fabsf(py - 41.96f) < 1e-5f &&
                  !has_z &&
                  hd_gpu_parse_pose_preview("28.00,24.50,-0.75", &px, &py, &pz,
                                            &has_z) &&
                  has_z && fabsf(pz + 0.75f) < 1e-5f &&
                  !hd_gpu_parse_pose_preview(NULL, &px, &py, &pz, &has_z) &&
                  !hd_gpu_parse_pose_preview("", &px, &py, &pz, &has_z) &&
                  !hd_gpu_parse_pose_preview("-1,10", &px, &py, &pz, &has_z) &&
                  !hd_gpu_parse_pose_preview("10,20,extra", &px, &py, &pz,
                                             &has_z),
              "MARBLE_POSE_PREVIEW parser accepts valid cell poses and "
              "rejects malformed inputs");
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

        CHECK(hd_gpu_get_visual_style() == HD_STYLE_NEON_HD,
              "visual style defaults to HD_STYLE_NEON_HD");
        hd_gpu_set_visual_style(HD_STYLE_RETRO_1984);
        CHECK(hd_gpu_get_visual_style() == HD_STYLE_RETRO_1984,
              "visual style switches cleanly to HD_STYLE_RETRO_1984");
        hd_gpu_set_visual_style(HD_STYLE_NEON_HD);
        CHECK(hd_gpu_get_visual_style() == HD_STYLE_NEON_HD,
              "visual style restores cleanly to HD_STYLE_NEON_HD");
    }

    if (failures != 0) {
        fprintf(stderr, "%d HD GPU overlay test(s) failed\n", failures);
        return 1;
    }
    puts("HD GPU overlay tests passed");
    return 0;
}
