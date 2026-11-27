#include "levels.h"
#include "hd_gpu.h"
#include "native_course.h"
#include "native_game.h"
#include "render_view.h"

#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, ...)                                                \
    do {                                                                     \
        if (condition) {                                                     \
            printf("  ok    ");                                             \
        } else {                                                             \
            printf("  FAIL  ");                                             \
            ++failures;                                                      \
        }                                                                    \
        printf(__VA_ARGS__);                                                 \
        putchar('\n');                                                       \
    } while (0)

static void test_arcade_screen_controls(void)
{
    NativeControls right = native_controls_from_screen(1.0f, 0.0f, 0);
    NativeControls down = native_controls_from_screen(0.0f, 1.0f, 0);
    puts("arcade screen controls");
    CHECK(right.move_x < 0.0f && right.move_y > 0.0f &&
              fabsf(marble_screen_right(right.move_x, right.move_y) - 1.0f) <
                  0.00001f &&
              fabsf(marble_screen_down(right.move_x, right.move_y)) <
                  0.00001f,
          "screen right maps to world -x +y");
    CHECK(down.move_x > 0.0f && down.move_y > 0.0f &&
              fabsf(marble_screen_right(down.move_x, down.move_y)) <
                  0.00001f &&
              fabsf(marble_screen_down(down.move_x, down.move_y) - 1.0f) <
                  0.00001f,
          "screen down maps to world +x +y");
}

static const CourseSurface test_surface = {
    -20, -20, 20, 20, 0, 0, 0, SURFACE_STONE, {80, 160, 240},
};

static const NativeLevel test_level = {
    "DIZZY TEST",
    &test_surface,
    1,
    NULL,
    0,
    {0, 0, 0.72f},
    {18, 18, 0.72f},
    0.5f,
    60.0f,
    NULL,
    0,
    NULL,
    0,
    NULL,
    0.0f,
    false,
    false,
    false,
    NULL,
    0,
    0,
    0,
    0,
    NULL,
    false,
    0,
    NULL,
    NULL,
    NULL,
};

static void test_arcade_planar_adapter(void)
{
    NativeLevel arcade = test_level;
    NativeLevel slope_arcade;
    CourseSurface slope = test_surface;
    NativeGame game;
    NativeGame confinement_game;
    NativeGame slope_game;
    int32_t first_position_x;
    int32_t first_position_y;

    puts("30 Hz arcade planar gameplay adapter");
    arcade.name = "ARCADE PLANAR TEST";
    arcade.spawn = (Vec3){4.375f, 4.375f, 0.155f};
    arcade.marble_radius = 0.155f;
    arcade.arcade_physics_enabled = true;
    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;

    native_game_add_trackball_counts(&game, -2, -2);
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0});
    first_position_x = game.arcade_planar_body.position_x;
    first_position_y = game.arcade_planar_body.position_y;
    for (int tick = 0; tick < 3; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(first_position_x == 0x008bfd40 &&
              first_position_y == 0x008c02c0 &&
              game.arcade_planar_body.position_x == first_position_x &&
              game.arcade_planar_body.position_y == first_position_y &&
              game.arcade_planar_body.velocity_x == -456 &&
              game.arcade_planar_body.velocity_y == 304,
          "the completed first body matches the live MAME fixed-point trace");
    CHECK(fabsf(game.marble_position.x -
                    (float)first_position_x /
                        (4.0f * (float)(1u << ARCADE_PHYSICS_XY_SHIFT))) <
                  0.000001f &&
              fabsf(game.marble_position.y -
                    (float)first_position_y /
                        (4.0f * (float)(1u << ARCADE_PHYSICS_XY_SHIFT))) <
                  0.000001f,
          "the smoothed native position lands on the exact body target");

    native_game_add_trackball_counts(&game, -2, -2);
    for (int tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(game.arcade_planar_body.position_x == 0x008bf8b8 &&
              game.arcade_planar_body.position_y == 0x008c06b0 &&
              game.arcade_planar_body.velocity_x == -855 &&
              game.arcade_planar_body.velocity_y == 513,
          "the second scheduled body preserves MAME input/integrate/drag order");

    slope.slope_x = 0.25f;
    slope_arcade = arcade;
    slope_arcade.surfaces = &slope;
    native_game_init(&slope_game, &slope_arcade);
    native_game_start(&slope_game);
    slope_game.countdown_time = 0;
    for (int tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&slope_game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(slope_game.arcade_planar_body.velocity_x == -0x1000 &&
              slope_game.arcade_planar_body.velocity_y == 0,
          "a 2-raw-per-cell native slope feeds the exact arcade impulse");

    native_game_init(&confinement_game, &arcade);
    native_game_start(&confinement_game);
    confinement_game.countdown_time = 0;
    confinement_game.grounded = false;
    confinement_game.marble_position = (Vec3){
        17391083.0f / (4.0f * (float)(1u << ARCADE_PHYSICS_XY_SHIFT)),
        27085278.0f / (4.0f * (float)(1u << ARCADE_PHYSICS_XY_SHIFT)),
        20.0f,
    };
    confinement_game.arcade_planar_body = (ArcadePlanarBody){
        17391083, 27085278, -97973, 74540,
    };
    confinement_game.arcade_vertical_body = (ArcadeVerticalBody){
        41943040, -8192,
    };
    confinement_game.arcade_vertical_airborne = true;
    confinement_game.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    confinement_game.arcade_body_time = 0;
    for (int tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&confinement_game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(confinement_game.arcade_planar_body.position_x == 17379366 &&
              confinement_game.arcade_planar_body.position_y == 27073561 &&
              confinement_game.arcade_planar_body.velocity_x == 74540 &&
              confinement_game.arcade_planar_body.velocity_y == -97973,
          "the gameplay adapter applies the exact airborne confinement body");
    CHECK(confinement_game.arcade_vertical_body.position_z == 41910272 &&
              confinement_game.arcade_vertical_body.velocity_z == -32768,
          "diagonal confinement leaves Z on its gravity-before-integrate update");
}

/* Two overlapping course-v1 decks exercise the z-aware production path. */
static const NativeCourseType course_level_types[] = {
    {.id = 0, .material_id = 0, .render_style_id = 0, .wall_height_q = 0,
     .flags = 0},
    {.id = 1, .material_id = 0, .render_style_id = 1, .wall_height_q = 0,
     .flags = NATIVE_COURSE_TYPE_RENDER_TOP |
              NATIVE_COURSE_TYPE_TOP_COLLISION},
};

static const int16_t course_level_heights[] = {
    0, 0, 0,
    0, 0, 0,
    0, 0, 0, 0,
};

static const NativeCourseCell course_level_cells[] = {
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
    {.region_id = 2, .type_id = 1, .flags = 0,
     .triangle_mask = 3, .diagonal = 0},
};

static const NativeCoursePatch course_level_patches[] = {
    {
        .id = 10, .layer = 0, .columns = 2, .rows = 1,
        .cell_size_q = 64, .deck_thickness_q = 32,
        .style_id = 1, .flags = 0,
        .origin_x_q = 0, .origin_y_q = 0, .origin_z_q = 0,
        .height_offset = 0, .height_count = 6,
        .cell_offset = 0, .cell_count = 2,
    },
    {
        .id = 20, .layer = 1, .columns = 1, .rows = 1,
        .cell_size_q = 64, .deck_thickness_q = 32,
        .style_id = 1, .flags = 0,
        .origin_x_q = 0, .origin_y_q = 0, .origin_z_q = 512,
        .height_offset = 6, .height_count = 4,
        .cell_offset = 2, .cell_count = 1,
    },
};

static const NativeCourseAsset course_level_asset = {
    .magic = NATIVE_COURSE_MAGIC,
    .version_major = NATIVE_COURSE_VERSION_MAJOR,
    .version_minor = NATIVE_COURSE_VERSION_MINOR,
    .q_shift = NATIVE_COURSE_Q_SHIFT,
    .region_count = 2,
    .required_features = NATIVE_COURSE_FEATURE_LAYERED_PATCHES,
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .content_hash = 0,
    .name = "COURSE GAME TEST",
    .name_length = 16,
    .bounds_min_x_q = 0, .bounds_min_y_q = 0, .bounds_min_z_q = 0,
    .bounds_max_x_q = 128, .bounds_max_y_q = 64, .bounds_max_z_q = 512,
    .types = course_level_types, .type_count = 2,
    .patches = course_level_patches, .patch_count = 2,
    .height_deltas_q = course_level_heights, .height_delta_count = 10,
    .cells = course_level_cells, .cell_count = 3,
    .walls = NULL, .wall_count = 0,
    .anchors = NULL, .anchor_count = 0,
    .route = NULL, .route_count = 0,
};

/* Five consecutive safe cells pin the arcade local-respawn history depth. */
static const int16_t respawn_course_heights[] = {
    0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0,
};

static const NativeCourseCell respawn_course_cells[] = {
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
};

static const NativeCoursePatch respawn_course_patches[] = {{
    .id = 40, .layer = 0, .columns = 5, .rows = 1,
    .cell_size_q = 64, .deck_thickness_q = 32,
    .style_id = 1, .flags = 0,
    .origin_x_q = 0, .origin_y_q = 0, .origin_z_q = 0,
    .height_offset = 0, .height_count = 12,
    .cell_offset = 0, .cell_count = 5,
}};

static const NativeCourseAsset respawn_course_asset = {
    .magic = NATIVE_COURSE_MAGIC,
    .version_major = NATIVE_COURSE_VERSION_MAJOR,
    .version_minor = NATIVE_COURSE_VERSION_MINOR,
    .q_shift = NATIVE_COURSE_Q_SHIFT,
    .region_count = 1,
    .required_features = 0,
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .content_hash = 0,
    .name = "RESPAWN HISTORY TEST",
    .name_length = 20,
    .bounds_min_x_q = 0, .bounds_min_y_q = 0, .bounds_min_z_q = 0,
    .bounds_max_x_q = 320, .bounds_max_y_q = 64, .bounds_max_z_q = 0,
    .types = course_level_types, .type_count = 2,
    .patches = respawn_course_patches, .patch_count = 1,
    .height_deltas_q = respawn_course_heights, .height_delta_count = 12,
    .cells = respawn_course_cells, .cell_count = 5,
    .walls = NULL, .wall_count = 0,
    .anchors = NULL, .anchor_count = 0,
    .route = NULL, .route_count = 0,
};

static const NativeLevel course_test_level = {
    .name = "COURSE-V1 GAME TEST",
    .surfaces = NULL,
    .surface_count = 0,
    .bumpers = NULL,
    .bumper_count = 0,
    .spawn = {0.125f, 0.125f, 0.72f},
    .goal = {0.20f, 0.20f, 0.72f},
    .goal_radius = 0.02f,
    .time_limit = 60.0f,
    .hazards = NULL,
    .hazard_count = 0,
    .wave_ramps = NULL,
    .wave_ramp_count = 0,
    .course = &course_level_asset,
};

static const int32_t raw_zero_game_corners[] = {
    -131072, -131072, -131072, -131072,
    -288, -288, -288, -288,
};

static const uint8_t raw_zero_game_render_masks[] = {0, 3};

static const NativeCourseCell raw_zero_game_cells[] = {
    {.region_id = 1, .type_id = 1, .triangle_mask = 3},
    {.region_id = 1, .type_id = 1, .triangle_mask = 3},
};

static const NativeCoursePatch raw_zero_game_patch = {
    .id = 89, .columns = 2, .rows = 1, .cell_size_q = 64,
    .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
    .corner_height_count = 8, .cell_count = 2,
};

static const NativeCoursePatchExtension raw_zero_game_patch_extension = {
    .zero_sentinel_delta_q = -131072,
    .flags = NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL,
};

static const NativeCourseExtension raw_zero_game_extension = {
    .byte_size = sizeof(NativeCourseExtension),
    .cell_corner_deltas_q32 = raw_zero_game_corners,
    .cell_corner_delta_q32_count = 8,
    .render_triangle_masks = raw_zero_game_render_masks,
    .render_triangle_mask_count = 2,
    .patch_extensions = &raw_zero_game_patch_extension,
    .patch_extension_count = 1,
};

static const NativeCourseAsset raw_zero_game_asset = {
    .magic = NATIVE_COURSE_MAGIC,
    .version_major = NATIVE_COURSE_VERSION_MAJOR,
    .version_minor = NATIVE_COURSE_VERSION_MINOR,
    .q_shift = NATIVE_COURSE_Q_SHIFT,
    .region_count = 1,
    .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                         NATIVE_COURSE_FEATURE_RENDER_MASKS |
                         NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
                         NATIVE_COURSE_FEATURE_TERRAIN_RISERS,
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .name = "RAW-ZERO BODY TEST",
    .name_length = 18,
    .bounds_min_x_q = 0, .bounds_min_y_q = 0,
    .bounds_min_z_q = -131072,
    .bounds_max_x_q = 128, .bounds_max_y_q = 64,
    .bounds_max_z_q = -288,
    .types = course_level_types, .type_count = 2,
    .patches = &raw_zero_game_patch, .patch_count = 1,
    .cells = raw_zero_game_cells, .cell_count = 2,
    .extension = &raw_zero_game_extension,
};

static const NativeLevel raw_zero_game_level = {
    .name = "RAW-ZERO BODY TEST",
    .spawn = {0.10f, 0.12f, -5.0f + 0.155f},
    .goal = {0.45f, 0.12f, -1.125f + 0.155f},
    .goal_radius = 0.02f,
    .time_limit = 60.0f,
    .course = &raw_zero_game_asset,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = true,
};

static void test_arcade_raw_zero_body_restore(void)
{
    const double xy_units =
        4.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT);
    const double z_units =
        32.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_Z_SHIFT);
    NativeGame game;
    NativeGame changed;
    float first_substep_x;
    uint64_t state_hash;

    puts("30 Hz arcade raw-zero terrain-side restoration");
    native_game_init(&game, &raw_zero_game_level);
    native_game_start(&game);
    game.countdown_time = 0;
    game.grounded = false;
    game.fall_time = 0.1f;
    game.marble_position = raw_zero_game_level.spawn;
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.arcade_planar_body.position_x =
        (int32_t)llround(0.10 * xy_units);
    game.arcade_planar_body.position_y =
        (int32_t)llround(0.12 * xy_units);
    game.arcade_planar_body.velocity_x =
        (int32_t)llround(0.06 * xy_units);
    game.arcade_planar_body.velocity_y = 0;
    game.arcade_vertical_body.position_z = INT32_C(0x40000000) +
        (int32_t)llround(((double)game.marble_position.z -
                         game.marble_radius) * z_units);
    game.arcade_vertical_body.velocity_z = 0;
    game.arcade_vertical_airborne = true;
    game.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    game.arcade_body_time = 0;

    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0});
    first_substep_x = game.marble_position.x;
    CHECK(first_substep_x > 0.10f && first_substep_x < 0.125f,
          "the first 120 Hz interpolation substep stays outside the side");

    for (int tick = 0; tick < 3; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(fabsf(game.marble_position.x - 0.10f) < 0.000001f &&
              game.marble_position.x < first_substep_x &&
              game.marble_velocity.x < 0.0f &&
              game.arcade_planar_body.velocity_x < 0,
          "the authoritative 30 Hz hit restores the body start and reflects "
          "(x %.6f first %.6f vx %.6f body %d)",
          game.marble_position.x, first_substep_x, game.marble_velocity.x,
          game.arcade_planar_body.velocity_x);
    CHECK(game.arcade_body_start_x_q19 ==
              (int32_t)llround(0.10 * xy_units),
          "barrier synchronization preserves the source body-start coordinate");

    state_hash = native_game_state_hash(&game);
    changed = game;
    ++changed.arcade_body_start_x_q19;
    CHECK(native_game_state_hash(&changed) != state_hash,
          "deterministic state includes the pending body-start coordinate");
}

/* Generic opt-in dynamic course fixture; no production level uses it. */
static const NativeCourseType overlay_course_types[] = {
    {.id = 0, .flags = 0},
    {.id = 1, .material_id = 0, .render_style_id = 1,
     .flags = NATIVE_COURSE_TYPE_RENDER_TOP |
              NATIVE_COURSE_TYPE_TOP_COLLISION},
    {.id = 2, .material_id = 0, .render_style_id = 1,
     .wall_height_q = 256,
     .flags = NATIVE_COURSE_TYPE_RENDER_TOP |
              NATIVE_COURSE_TYPE_TOP_COLLISION |
              NATIVE_COURSE_TYPE_WALL_COLUMN |
              NATIVE_COURSE_TYPE_WALL_COLLISION},
};

static const NativeCourseCell overlay_course_cells[] = {
    {.region_id = 1, .type_id = 1,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
    {.region_id = 2, .type_id = 2,
     .flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE,
     .triangle_mask = 3, .diagonal = 0},
};

static const NativeCoursePatch overlay_course_patches[] = {{
    .id = 30, .layer = 0, .columns = 2, .rows = 1,
    .cell_size_q = 1024, .style_id = 1,
    .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
    .origin_x_q = 0, .origin_y_q = 0, .origin_z_q = 0,
    .corner_height_offset = 0, .corner_height_count = 8,
    .cell_offset = 0, .cell_count = 2,
}};

static const int32_t overlay_course_corners[] = {
    0, 0, 0, 0,
    0, 0, 0, 0,
};

static const uint8_t overlay_course_render_masks[] = {3, 3};

static const NativeCoursePatchExtension overlay_course_patch_extensions[] = {
    {0, 0, 0},
};

static const NativeCourseExtension overlay_course_extension = {
    .byte_size = sizeof(NativeCourseExtension),
    .cell_corner_deltas_q32 = overlay_course_corners,
    .cell_corner_delta_q32_count =
        sizeof(overlay_course_corners) / sizeof(overlay_course_corners[0]),
    .render_triangle_masks = overlay_course_render_masks,
    .render_triangle_mask_count =
        sizeof(overlay_course_render_masks) /
        sizeof(overlay_course_render_masks[0]),
    .patch_extensions = overlay_course_patch_extensions,
    .patch_extension_count =
        sizeof(overlay_course_patch_extensions) /
        sizeof(overlay_course_patch_extensions[0]),
};

static NativeCourseAsset overlay_course_asset = {
    .magic = NATIVE_COURSE_MAGIC,
    .version_major = NATIVE_COURSE_VERSION_MAJOR,
    .version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .q_shift = NATIVE_COURSE_Q_SHIFT,
    .region_count = 2,
    .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                         NATIVE_COURSE_FEATURE_RENDER_MASKS,
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .name = "OVERLAY GAME TEST",
    .name_length = 17,
    .bounds_min_x_q = 0, .bounds_min_y_q = 0, .bounds_min_z_q = 0,
    .bounds_max_x_q = 2048, .bounds_max_y_q = 1024,
    .bounds_max_z_q = 512,
    .types = overlay_course_types,
    .type_count = sizeof(overlay_course_types) /
                  sizeof(overlay_course_types[0]),
    .patches = overlay_course_patches,
    .patch_count = sizeof(overlay_course_patches) /
                   sizeof(overlay_course_patches[0]),
    .cells = overlay_course_cells,
    .cell_count = sizeof(overlay_course_cells) /
                  sizeof(overlay_course_cells[0]),
    .extension = &overlay_course_extension,
};

static NativeLevel overlay_course_level = {
    .name = "OVERLAY GAME TEST",
    .spawn = {1.0f, 2.0f, 0.72f},
    .goal = {100.0f, 100.0f, 0.72f},
    .goal_radius = 0.1f,
    .time_limit = 60.0f,
    .course = &overlay_course_asset,
};

static const NativeCourseDynamicCornerVariant overlay_course_variants[] = {
    {.raw_word = 0, .delta_q = 0},
    {.raw_word = 1, .delta_q = 64},
    {.raw_word = 2, .delta_q = 128},
    {.raw_word = 3, .delta_q = 256},
};

static const NativeCourseDynamicCornerBinding overlay_course_bindings[] = {
    {.patch_id = 30, .cell_index = 1, .word_index = 0,
     .corner_index = 0, .decode_lane = 0, .variant_offset = 0,
     .variant_count = 4},
    {.patch_id = 30, .cell_index = 1, .word_index = 0,
     .corner_index = 1, .decode_lane = 1, .variant_offset = 0,
     .variant_count = 4},
    {.patch_id = 30, .cell_index = 1, .word_index = 0,
     .corner_index = 2, .decode_lane = 2, .variant_offset = 0,
     .variant_count = 4},
    {.patch_id = 30, .cell_index = 1, .word_index = 0,
     .corner_index = 3, .decode_lane = 3, .variant_offset = 0,
     .variant_count = 4},
};

static NativeCourseDynamicSidecar overlay_course_sidecar = {
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .asset_version_major = NATIVE_COURSE_VERSION_MAJOR,
    .asset_version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .bindings = overlay_course_bindings,
    .binding_count = sizeof(overlay_course_bindings) /
                     sizeof(overlay_course_bindings[0]),
    .variants = overlay_course_variants,
    .variant_count = sizeof(overlay_course_variants) /
                     sizeof(overlay_course_variants[0]),
};

static const NativeLevel next_test_level = {
    "NEXT RACE",
    &test_surface,
    1,
    NULL,
    0,
    {0, 0, 0.72f},
    {18, 18, 0.72f},
    0.5f,
    35.0f,
    NULL,
    0,
    NULL,
    0,
    NULL,
    0.0f,
    false,
    false,
    false,
    NULL,
    0,
    0,
    0,
    0,
    NULL,
    false,
    0,
    NULL,
    NULL,
    NULL,
};

static const NativeHazardSpec test_muncher = {
    HAZARD_MARBLE_MUNCHER,
    {0, 0, 0.82f},
    0,
    0.82f,
    4.0f,
    6.0f,
    3.0f,
    2.2f,
    0.25f,
    0.50f,
    0.30f,
    0.65f,
    {0, 0, 0},
    0,
    0,
    0,
};

static const NativeLevel muncher_test_level = {
    "MUNCHER TEST",
    &test_surface,
    1,
    NULL,
    0,
    {-8, 0, 0.72f},
    {18, 18, 0.72f},
    0.5f,
    60.0f,
    &test_muncher,
    1,
    NULL,
    0,
    NULL,
    0.0f,
    false,
    false,
    false,
    NULL,
    0,
    0,
    0,
    0,
    NULL,
    false,
    0,
    NULL,
    NULL,
    NULL,
};

static const NativeHazardSpec acid_test_spec = {
    HAZARD_ACID_OOZE,
    {-4, 0, 0.03f},
    0,
    1.15f,
    0,
    0,
    0,
    0,
    0.60f,
    1.50f,
    0.45f,
    0.55f,
    {4, 0, 0.03f},
    0.90f,
    0.30f,
    0,
};

static const NativeLevel acid_test_level = {
    "ACID TEST",
    &test_surface,
    1,
    NULL,
    0,
    {0, 10, 0.72f},
    {18, 18, 0.72f},
    0.5f,
    60.0f,
    &acid_test_spec,
    1,
    NULL,
    0,
    NULL,
    0.0f,
    false,
    false,
    false,
    NULL,
    0,
    0,
    0,
    0,
    NULL,
    false,
    0,
    NULL,
    NULL,
    NULL,
};

static const CourseSurface popup_test_surface = {
    18, 33, 24, 41, 4.5f, 0, 0, SURFACE_STONE, {112, 215, 177},
};

static const NativeHazardSpec popup_test_spec = {
    HAZARD_POPUP_BUMPER,
    {21.0f, 37.0f, 3.83f},
    0,
    0.65f,
    0,
    0,
    0,
    0,
    0.30f,
    0.60f,
    0.30f,
    0,
    {21.0f, 37.0f, 5.15f},
    1.50f,
    0,
    12.5f,
};

static const NativeLevel popup_test_level = {
    "POP-UP TEST",
    &popup_test_surface,
    1,
    NULL,
    0,
    {19, 34, 5.22f},
    {23, 40, 5.22f},
    0.5f,
    60.0f,
    &popup_test_spec,
    1,
    NULL,
    0,
    NULL,
    0.0f,
    false,
    false,
    false,
    NULL,
    0,
    0,
    0,
    0,
    NULL,
    false,
    0,
    NULL,
    NULL,
    NULL,
};

static const CourseSurface wave_test_surface = {
    18, 33, 29, 44, 2.5f, 0, 0, SURFACE_ICE, {97, 165, 239},
};

static const NativeWaveRampSpec wave_test_spec = {
    0,
    22.0f,
    34.0f,
    27.0f,
    42.0f,
    WAVE_POS_Y,
    1.0f,
    0.50f,
    240,
    1.10f,
    2.60f,
    0.25f,
};

static const NativeLevel wave_test_level = {
    "WAVE TEST",
    &wave_test_surface,
    1,
    NULL,
    0,
    {20, 35, 3.22f},
    {28, 43, 3.22f},
    0.5f,
    60.0f,
    NULL,
    0,
    &wave_test_spec,
    1,
    NULL,
    0.0f,
    false,
    false,
    false,
    NULL,
    0,
    0,
    0,
    0,
    NULL,
    false,
    0,
    NULL,
    NULL,
    NULL,
};

static void prepare_playing(NativeGame *game)
{
    native_game_init(game, &test_level);
    native_game_start(game);
    game->countdown_time = 0;
}

static void prepare_practice(NativeGame *game)
{
    native_game_init(game, native_practice_level());
    native_game_start(game);
}

static bool has_event(const NativeGame *game, NativeGameEventType type,
                      float *strength)
{
    size_t i;
    for (i = 0; i < game->event_count; ++i) {
        if (game->events[i].type == type) {
            if (strength != NULL) *strength = game->events[i].strength;
            return true;
        }
    }
    return false;
}

static bool has_hazard_phase_event(const NativeGame *game, size_t actor_index,
                                   NativeHazardType hazard_type,
                                   NativeHazardPhase phase)
{
    size_t i;
    for (i = 0; i < game->event_count; ++i) {
        const NativeGameEvent *event = &game->events[i];
        if (event->type == GAME_EVENT_HAZARD_PHASE &&
            event->actor_index == actor_index &&
            event->hazard_type == hazard_type &&
            event->hazard_phase == phase) {
            return true;
        }
    }
    return false;
}

static void test_finish_rollthrough(void)
{
    NativeFinishLine finish_line = {
        NATIVE_FINISH_AXIS_X, 1, 0.001f, -1.0f, 1.0f,
    };
    NativeLevel script_level = test_level;
    NativeLevel radial_level = test_level;
    NativeGame script = {0};
    NativeGame probe;
    static const int32_t incoming_velocities[] = {
        0x08000, 0x20000, 0x38000,
    };
    float finish_x;
    float stop_x;
    float finish_time_remaining;
    float finish_elapsed;
    float rollout_raw_cells;
    uint64_t policy_hash;
    uint64_t remaining_hash;

    puts("decoded finish lines and exact arcade roll-through");
    script_level.goal = (Vec3){18.0f, 18.0f, 0.72f};
    script_level.finish_rollthrough_enabled = true;
    script_level.finish_lines = &finish_line;
    script_level.finish_line_count = 1;
    script_level.arcade_physics_enabled = true;
    script_level.marble_radius = 0.155f;
    script_level.arcade_finish_velocity_x_q19 = 0x1f000;
    script_level.arcade_finish_velocity_y_q19 = 0x01800;
    script_level.arcade_finish_body_steps = 30;

    for (size_t i = 0;
         i < sizeof(incoming_velocities) / sizeof(incoming_velocities[0]);
         ++i) {
        native_game_init(&script, &script_level);
        native_game_start(&script);
        script.countdown_time = 0;
        script.arcade_planar_body.velocity_x = incoming_velocities[i];
        script.arcade_planar_body.velocity_y = -incoming_velocities[i] / 5;
        script.arcade_body_time = 0;
        for (unsigned tick = 0; tick < 4; ++tick) {
            native_game_update_controls(&script, 1.0f / 120.0f,
                                        (NativeControls){0});
        }
        CHECK(script.mode == GAME_FINISHED &&
                  has_event(&script, GAME_EVENT_FINISH, NULL) &&
                  script.arcade_planar_body.velocity_x == 0x1f000 &&
                  script.arcade_planar_body.velocity_y == 0x01800 &&
                  script.arcade_finish_body_steps_remaining == 30,
              "incoming fixed velocity %d receives the same exact finish kick",
              incoming_velocities[i]);
    }

    finish_x = script.marble_position.x;
    finish_time_remaining = script.time_remaining;
    finish_elapsed = script.elapsed;
    for (unsigned tick = 0; tick < 119; ++tick) {
        native_game_update_controls(&script, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(script.mode == GAME_FINISHED &&
              script.arcade_finish_body_steps_remaining == 0 &&
              script.arcade_planar_body.velocity_x != 0,
          "the thirtieth 30 Hz body remains in motion through tick 119");
    native_game_update_controls(&script, 1.0f / 120.0f,
                                (NativeControls){0});
    rollout_raw_cells = (script.marble_position.x - finish_x) * 4.0f;
    CHECK(script.arcade_planar_body.velocity_x == 0 &&
              script.arcade_planar_body.velocity_y == 0 &&
              script.marble_velocity.x == 0 &&
              script.marble_velocity.y == 0 &&
              rollout_raw_cells > 4.7f && rollout_raw_cells < 5.0f &&
              script.time_remaining == finish_time_remaining &&
              script.elapsed == finish_elapsed &&
              !has_event(&script, GAME_EVENT_FINISH, NULL),
          "thirty bodies stop at 1.00 s after %.3f raw cells with clock frozen "
          "(body %d,%d velocity %.6f,%.6f clock %.6f/%.6f events %zu)",
          rollout_raw_cells,
          script.arcade_planar_body.velocity_x,
          script.arcade_planar_body.velocity_y,
          script.marble_velocity.x, script.marble_velocity.y,
          script.time_remaining - finish_time_remaining,
          script.elapsed - finish_elapsed, script.event_count);
    stop_x = script.marble_position.x;
    for (unsigned tick = 0; tick < 60; ++tick) {
        native_game_update_controls(&script, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(script.marble_position.x == stop_x,
          "the scripted finish pose stays hard-frozen after the stop");

    policy_hash = native_game_state_hash(&script);
    ++script_level.arcade_finish_velocity_x_q19;
    CHECK(native_game_state_hash(&script) != policy_hash,
          "state identity includes immutable finish-line and kick policy");
    --script_level.arcade_finish_velocity_x_q19;
    remaining_hash = native_game_state_hash(&script);
    ++script.arcade_finish_body_steps_remaining;
    CHECK(native_game_state_hash(&script) != remaining_hash,
          "state identity includes mutable finish-script progress");

    script.arcade_finish_body_steps_remaining = 0;
    finish_line.coordinate = 0.01f;
    script_level.arcade_physics_enabled = false;
    script_level.finish_rollthrough_enabled = false;
    script_level.spawn = (Vec3){0, 1.0f, 0.72f};
    native_game_init(&probe, &script_level);
    native_game_start(&probe);
    probe.countdown_time = 0;
    probe.marble_velocity.x = 2.0f;
    native_game_update_controls(&probe, 1.0f / 120.0f,
                                (NativeControls){0});
    CHECK(probe.mode == GAME_PLAYING,
          "finish-line tangent maximum is exclusive");

    script_level.spawn = (Vec3){0.02f, 0, 0.72f};
    native_game_init(&probe, &script_level);
    native_game_start(&probe);
    probe.countdown_time = 0;
    probe.marble_velocity.x = -2.0f;
    native_game_update_controls(&probe, 1.0f / 120.0f,
                                (NativeControls){0});
    CHECK(probe.mode == GAME_PLAYING,
          "a decoded finish line rejects reverse-direction crossings");

    radial_level.goal = (Vec3){0.02f, 0, 0.72f};
    radial_level.goal_radius = 0.10f;
    native_game_init(&probe, &radial_level);
    native_game_start(&probe);
    probe.countdown_time = 0;
    probe.marble_velocity.x = 2.0f;
    native_game_update_controls(&probe, 1.0f / 120.0f,
                                (NativeControls){0});
    finish_x = probe.marble_position.x;
    native_game_update_controls(&probe, 1.0f / 120.0f,
                                (NativeControls){0});
    CHECK(probe.mode == GAME_FINISHED &&
              probe.marble_position.x == finish_x,
          "legacy levels retain the radial trigger and frozen finish pose");
}

static bool drop_until_event(NativeGame *game, float drop_height,
                             NativeGameEventType type, float *strength)
{
    unsigned step;
    game->marble_position = (Vec3){0, 0, game->marble_radius + drop_height};
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->grounded = false;
    game->fall_time = 1.0f / 120.0f;
    game->air_start_z = game->marble_position.z;
    game->air_peak_z = game->marble_position.z;
    if (game->level->arcade_physics_enabled) {
        game->arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
        game->arcade_vertical_airborne = true;
        game->arcade_grounded_z_q16 = (int32_t)llround(
            (double)game->marble_position.z * 32.0 *
            (double)(UINT32_C(1) << ARCADE_PHYSICS_Z_SHIFT));
        game->arcade_vertical_body.position_z =
            game->arcade_grounded_z_q16;
        game->arcade_vertical_body.velocity_z = 0;
        game->arcade_body_time = 0;
    }
    for (step = 0; step < 180; ++step) {
        native_game_update_controls(game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        if (has_event(game, type, strength)) return true;
        if (game->grounded && step > 0) return false;
    }
    return false;
}

static void advance_arcade_ticks(NativeGame *game, unsigned ticks)
{
    for (unsigned tick = 0; tick < ticks; ++tick) {
        native_game_update_controls(game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
}

static void test_landing_threshold(void)
{
    NativeGame game;
    float strength = 0;

    puts("landing threshold");
    prepare_playing(&game);
    CHECK(!drop_until_event(&game, 0.45f, GAME_EVENT_DIZZY, &strength),
          "an ordinary short drop does not cause dizziness");
    CHECK(game.dizzy_time == 0, "short drop leaves dizzy_time at zero");

    prepare_playing(&game);
    CHECK(drop_until_event(&game, 4.0f, GAME_EVENT_DIZZY, &strength),
          "a long hard drop emits GAME_EVENT_DIZZY");
    CHECK(strength >= 7.0f, "dizzy event carries hard impact strength (%.2f)",
          strength);
    CHECK(game.dizzy_time > 1.45f && game.dizzy_time < 1.60f,
          "a 4-unit fall stuns for severity / 30 seconds, as the arcade does (%.3f)",
          game.dizzy_time);
}

static void test_arcade_vertical_adapter(void)
{
    NativeLevel arcade = test_level;
    CourseSurface steps[2] = {
        {-2, -2, 0, 2, 0, 0, 0, SURFACE_STONE, {80, 160, 240}},
        {0, -2, 2, 2, -7.0f / 32.0f, 0, 0,
         SURFACE_STONE, {80, 160, 240}},
    };
    CourseSurface crest = {
        -2, -2, 0, 2, 0, 0.25f, 0,
        SURFACE_STONE, {80, 160, 240},
    };
    NativeGame game;
    float strength = 0;
    uint64_t state_hash;

    puts("30 Hz arcade vertical gameplay adapter");
    arcade.name = "ARCADE VERTICAL TEST";
    arcade.spawn = (Vec3){0, 0, 0.155f};
    arcade.marble_radius = 0.155f;
    arcade.arcade_physics_enabled = true;

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(drop_until_event(&game, 0, GAME_EVENT_DIZZY, &strength) &&
              game.arcade_stun.active &&
              game.arcade_stun.level == 0 &&
              game.arcade_stun.target == 0 &&
              game.dizzy_time > 0.066f && game.dizzy_time < 0.067f,
          "a severity-zero landing enters active {0,0} for two bodies");
    native_game_add_trackball_counts(&game, 8, 0);
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0});
    CHECK(game.arcade_stun.active && game.arcade_stun.level == 0 &&
              game.arcade_planar_body.velocity_x == 2728,
          "severity-zero body one uses level-0 (31/32) input authority");
    advance_arcade_ticks(&game, 3);
    CHECK(game.arcade_stun.active && game.arcade_stun.level == 1 &&
              game.arcade_stun.target == 0,
          "severity-zero body one completes {0,0}->{1,0}");
    {
        const int32_t before = game.arcade_planar_body.velocity_x;
        native_game_add_trackball_counts(&game, 8, 0);
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
        CHECK(game.arcade_planar_body.velocity_x - before == 2640,
              "severity-zero body two uses level-1 (30/32) input authority");
    }
    advance_arcade_ticks(&game, 3);
    CHECK(!game.arcade_stun.active && game.arcade_stun.level == 0 &&
              game.arcade_stun.target == 0 && game.dizzy_time == 0,
          "severity-zero body two clears {1,0}->{0,0}");

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    game.arcade_stun = (ArcadeStunState){3, 4, true};
    game.dizzy_time = 0;
    game.dizzy_severity = 0;
    CHECK(!drop_until_event(&game, 0, GAME_EVENT_DIZZY, &strength) &&
              game.arcade_stun.active &&
              game.arcade_stun.level == 4 &&
              game.arcade_stun.target == 3 &&
              !has_event(&game, GAME_EVENT_DIZZY, NULL),
          "active airborne {3,4} severity-zero re-landing tail-steps to "
          "{4,3} without repeating DIZZY");

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(drop_until_event(&game, 6.5f / 32.0f,
                           GAME_EVENT_DIZZY, &strength) &&
              game.dizzy_time > 0.46f && game.dizzy_time < 0.48f &&
              game.arcade_stun.active &&
              game.arcade_stun.level == 0 &&
              game.arcade_stun.target == 13,
          "the se48-equivalent landing installs {0,13} for 14 following bodies "
          "(%.3f s)", game.dizzy_time);
    native_game_add_trackball_counts(&game, 8, 0);
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0});
    CHECK(game.arcade_planar_body.velocity_x == 2728 &&
              game.arcade_stun.level == 0 &&
              game.arcade_stun.target == 13,
          "severity 13 first recovery body uses level-0 authority");
    advance_arcade_ticks(&game, 3);
    CHECK(game.arcade_stun.active && game.arcade_stun.level == 1 &&
              game.arcade_stun.target == 12,
          "severity 13 first recovery body ends at {1,12}");

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(drop_until_event(&game, 7.5f / 32.0f,
                           GAME_EVENT_DIZZY, &strength) &&
              game.dizzy_time > 0.53f && game.dizzy_time < 0.54f &&
              game.arcade_stun.active &&
              game.arcade_stun.level == 0 &&
              game.arcade_stun.target == 15,
          "the se32-equivalent landing installs {0,15} for 16 following bodies");
    native_game_add_trackball_counts(&game, 8, 0);
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0});
    CHECK(game.arcade_planar_body.velocity_x == 2728 &&
              game.arcade_stun.level == 0 &&
              game.arcade_stun.target == 15,
          "severity 15 first recovery body uses level-0 authority");
    advance_arcade_ticks(&game, 3);
    CHECK(game.arcade_stun.active && game.arcade_stun.level == 1 &&
              game.arcade_stun.target == 14,
          "severity 15 first recovery body ends at {1,14}");

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(drop_until_event(&game, 31.0f / 32.0f,
                           GAME_EVENT_DIZZY, &strength),
          "a 31-raw arcade drop remains a recoverable stun");
    CHECK(!has_event(&game, GAME_EVENT_SHATTER, NULL) &&
              game.dizzy_severity > 61.9f &&
              game.dizzy_severity <= 62.0f,
          "the highest recoverable landing caps severity at 62");

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(drop_until_event(&game, 32.0f / 32.0f,
                           GAME_EVENT_SHATTER, &strength),
          "a 32-raw arcade drop reaches the measured shatter boundary");
    CHECK(!has_event(&game, GAME_EVENT_DIZZY, NULL),
          "the boundary shatter supersedes the recoverable stun");

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(drop_until_event(&game, 43.0f / 32.0f,
                           GAME_EVENT_SHATTER, &strength),
          "a higher arcade drop remains a shatter");
    CHECK(!has_event(&game, GAME_EVENT_DIZZY, NULL),
          "arcade shatter supersedes the recoverable stun");

    arcade.surfaces = steps;
    arcade.surface_count = 2;
    arcade.spawn = (Vec3){-0.04f, 0, 0.155f};
    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    game.arcade_planar_body.velocity_x = 0x20000;
    for (unsigned tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(game.grounded && game.fall_time == 0 &&
              fabsf(game.marble_position.z -
                         (-7.0f / 32.0f + game.marble_radius)) < 0.00001f,
          "a seven-raw support drop stays grounded and snaps to the deck "
          "(x %.4f z %.4f grounded %d fall %.4f)",
          game.marble_position.x, game.marble_position.z,
          game.grounded, game.fall_time);

    steps[1].z = -9.0f / 32.0f;
    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    game.arcade_planar_body.velocity_x = 0x20000;
    for (unsigned tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(!game.grounded && game.fall_time > 0,
          "a nine-raw support drop enters the arcade air state "
          "(x %.4f z %.4f grounded %d fall %.4f)",
          game.marble_position.x, game.marble_position.z,
          game.grounded, game.fall_time);
    CHECK(game.arcade_support_state == ARCADE_SUPPORT_EDGE,
          "the first unsupported body enters strict support state 1");
    for (unsigned tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(game.arcade_support_state == ARCADE_SUPPORT_AIRBORNE,
          "the following unsupported body enters strict support state 2");
    state_hash = native_game_state_hash(&game);
    game.arcade_support_state = ARCADE_SUPPORT_EDGE;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes the support-state enum");
    game.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    state_hash = native_game_state_hash(&game);
    ++game.arcade_body_start_z_q16;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes body-start contact Z");
    --game.arcade_body_start_z_q16;
    state_hash = native_game_state_hash(&game);
    ++game.arcade_support_saved_mask;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes saved support mask");
    --game.arcade_support_saved_mask;
    state_hash = native_game_state_hash(&game);
    ++game.arcade_support_saved_grid_x;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes saved support grid X");
    --game.arcade_support_saved_grid_x;
    state_hash = native_game_state_hash(&game);
    ++game.arcade_support_saved_grid_y;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes saved support grid Y");
    --game.arcade_support_saved_grid_y;
    state_hash = native_game_state_hash(&game);
    ++game.arcade_support_surface_tag;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes the support surface tag");
    --game.arcade_support_surface_tag;
    state_hash = native_game_state_hash(&game);
    ++game.arcade_vertical_body.velocity_z;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes the arcade vertical body");
    state_hash = native_game_state_hash(&game);
    ++game.arcade_grounded_z_q16;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes the grounded Q16 snapshot");
    --game.arcade_grounded_z_q16;
    state_hash = native_game_state_hash(&game);
    game.arcade_stun.active = true;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes active {0,0} stun state");
    game.arcade_stun.active = false;
    state_hash = native_game_state_hash(&game);
    game.arcade_stun.level = 1;
    CHECK(native_game_state_hash(&game) != state_hash,
          "deterministic state identity includes the integer stun bytes");

    arcade.surfaces = &crest;
    arcade.surface_count = 1;
    arcade.spawn = (Vec3){
        -0.04f, 0,
        0.49f + 0.155f * sqrtf(1.0f + 0.25f * 0.25f),
    };
    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    game.arcade_planar_body.velocity_x = 0x20000;
    {
        const float edge_center_z =
            0.5f + 0.155f * sqrtf(1.0f + 0.25f * 0.25f);
        float maximum_z = game.marble_position.z;
        for (unsigned tick = 0; tick < 20; ++tick) {
            native_game_update_controls(&game, 1.0f / 120.0f,
                                        (NativeControls){0});
            maximum_z = fmaxf(maximum_z, game.marble_position.z);
        }
        CHECK(game.arcade_vertical_airborne &&
                  maximum_z <= edge_center_z + 0.25f / 32.0f &&
                  game.arcade_vertical_body.velocity_z < 0,
              "an ordinary ramp crest starts falling instead of launching "
              "(max %.4f edge %.4f vz %d)",
              maximum_z, edge_center_z,
              game.arcade_vertical_body.velocity_z);
    }

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    game.marble_position.z += 1.0f;
    game.marble_velocity.z = 3.0f;
    game.grounded = false;
    game.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    game.arcade_vertical_airborne = false;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0});
    CHECK(game.arcade_vertical_airborne &&
              game.arcade_vertical_body.velocity_z == 0x2d333 &&
              game.marble_velocity.z > 2.6f,
          "the arcade air body applies gravity before its upward displacement");
}

static void test_arcade_legacy_actor_contract(void)
{
    static const Bumper bumper = {
        0.25f, 0, 1.0f, 20.0f, {255, 64, 64},
    };
    NativeLevel arcade = test_level;
    NativeLevel legacy;
    NativeGame game;
    bool bumper_event = false;

    puts("arcade legacy-actor exclusion contract");
    arcade.name = "ARCADE ACTOR CONTRACT";
    arcade.spawn = (Vec3){0, 0, 0.155f};
    arcade.marble_radius = 0.155f;
    arcade.arcade_physics_enabled = true;
    arcade.bumpers = &bumper;
    arcade.bumper_count = 1;
    arcade.hazards = &popup_test_spec;
    arcade.hazard_count = 1;
    arcade.wave_ramps = &wave_test_spec;
    arcade.wave_ramp_count = 1;
    CHECK(!native_level_arcade_actor_contract_valid(&arcade),
          "arcade levels reject legacy bumper, hazard, and wave metadata");

    native_game_init(&game, &arcade);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(game.hazard_count == 0 && game.wave_ramp_count == 0 &&
              !game.steelie_active,
          "arcade reset disables hazards, waves, and Steelie explicitly");
    for (unsigned tick = 0; tick < 8; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
        bumper_event = bumper_event ||
                       has_event(&game, GAME_EVENT_BUMPER_HIT, NULL);
    }
    CHECK(!bumper_event,
          "arcade bodies never run the legacy bumper collision path");

    legacy = arcade;
    legacy.arcade_physics_enabled = false;
    CHECK(native_level_arcade_actor_contract_valid(&legacy),
          "legacy 120 Hz levels retain their existing actor contract");
    arcade.bumpers = NULL;
    arcade.bumper_count = 0;
    arcade.hazards = NULL;
    arcade.hazard_count = 0;
    arcade.wave_ramps = NULL;
    arcade.wave_ramp_count = 0;
    CHECK(native_level_arcade_actor_contract_valid(&arcade),
          "an actor-free arcade level satisfies the staged contract");
}

static void test_shatter_lifecycle(void)
{
    NativeGame game;
    RenderView view;
    Vec3 impact;
    Vec3 checkpoint;
    float strength = 0;
    float elapsed_at_impact;
    float time_at_impact;
    uint64_t active_hash;
    unsigned step;
    bool repeated = false;

    puts("extreme landing shatter");
    prepare_playing(&game);
    CHECK(drop_until_event(&game, 8.0f, GAME_EVENT_SHATTER, &strength),
          "a much longer drop emits GAME_EVENT_SHATTER");
    CHECK(strength >= 14.0f,
          "shatter event carries extreme impact strength (%.2f)", strength);
    CHECK(!has_event(&game, GAME_EVENT_DIZZY, NULL),
          "shatter supersedes the dizzy event");
    CHECK(!has_event(&game, GAME_EVENT_IMPACT, NULL),
          "shatter supersedes the ordinary impact event");
    CHECK(game.shatter_time > 0.64f && game.shatter_time <= 0.65f &&
              game.falls == 0,
          "shatter holds the impact state before respawn (%.3f)",
          game.shatter_time);

    impact = game.shatter_position;
    checkpoint = game.checkpoint;
    elapsed_at_impact = game.elapsed;
    time_at_impact = game.time_remaining;
    active_hash = native_game_state_hash(&game);
    view = native_game_render_view(&game, 1.0f);
    CHECK(view.shatter_time == game.shatter_time &&
              view.shatter_position.x == impact.x &&
              view.shatter_position.y == impact.y &&
              view.shatter_position.z == impact.z,
          "RenderView publishes persistent shatter time and position");
    game.shatter_position.x += 0.25f;
    CHECK(native_game_state_hash(&game) != active_hash,
          "state hash includes persistent shatter state");
    game.shatter_position = impact;

    for (step = 0; step < 20; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        if (has_event(&game, GAME_EVENT_SHATTER, NULL)) repeated = true;
    }
    CHECK(!repeated, "shatter event is emitted exactly once per landing");
    CHECK(game.marble_position.x == impact.x &&
              game.marble_position.y == impact.y &&
              game.marble_position.z == impact.z &&
              game.marble_velocity.x == 0 && game.marble_velocity.y == 0 &&
              game.marble_velocity.z == 0,
          "marble motion stays frozen during the shatter effect");
    CHECK(game.elapsed > elapsed_at_impact &&
              game.time_remaining < time_at_impact,
          "race clock continues during the shatter effect");
    CHECK(game.checkpoint.x == checkpoint.x &&
              game.checkpoint.y == checkpoint.y &&
              game.checkpoint.z == checkpoint.z,
          "shatter impact never promotes a checkpoint");
    CHECK(game.shatter_time > 0 && game.falls == 0,
          "respawn waits while the shatter effect is active");

    for (; step < 85; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.shatter_time == 0 && game.falls == 1,
          "shatter respawns once after the effect window");
    CHECK(game.marble_position.x == game.checkpoint.x &&
              game.marble_position.y == game.checkpoint.y &&
              game.marble_position.z == game.checkpoint.z,
          "shatter respawn returns to the checkpoint");
    CHECK(!has_event(&game, GAME_EVENT_FALL, NULL),
          "shatter respawn does not also emit the ordinary fall event");

    prepare_playing(&game);
    game.shatter_time = 0.02f;
    game.shatter_position = game.marble_position;
    game.grounded = false;
    game.time_remaining = 0.005f;
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    CHECK(game.mode == GAME_TIME_UP && game.shatter_time == 0,
          "shatter effect finishes when time expires");
    CHECK(game.falls == 0,
          "time-up during shatter does not respawn after the race");
}

static bool rolled_route_stuns(const NativeLevel *level, size_t surface_index,
                               float speed, float stick)
{
    const CourseSurface *a = &level->surfaces[surface_index];
    const CourseSurface *b = &level->surfaces[surface_index + 1];
    float dx = (b->x0 + b->x1 - a->x0 - a->x1) * 0.5f;
    float dy = (b->y0 + b->y1 - a->y0 - a->y1) * 0.5f;
    float length = hypotf(dx, dy);
    float x = (a->x0 + a->x1) * 0.5f;
    float y = (a->y0 + a->y1) * 0.5f;
    float height = 0;
    unsigned surface = 0;
    unsigned step;
    NativeGame game;

    if (!native_level_height(level, x, y, &height, &surface) ||
        surface != surface_index) {
        return false;
    }
    dx /= length;
    dy /= length;
    native_game_init(&game, level);
    native_game_start(&game);
    game.countdown_time = 0;
    game.marble_position = (Vec3){x, y, height + game.marble_radius};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){dx * speed, dy * speed, 0};
    game.current_surface = surface;
    game.grounded = true;
    for (step = 0; step < 360; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){dx * stick, dy * stick, 0});
        if (has_event(&game, GAME_EVENT_DIZZY, NULL) ||
            has_event(&game, GAME_EVENT_SHATTER, NULL)) {
            return true;
        }
        if (game.falls > 0 || game.current_surface > surface_index + 1) break;
        /* Rolling off the side is a real fall, and a stun is correct there. */
        {
            const Vec3 p = game.marble_position;
            const CourseSurface *c = &level->surfaces[surface_index];
            const CourseSurface *d = &level->surfaces[surface_index + 1];
            const bool on_c = p.x >= c->x0 && p.x <= c->x1 && p.y >= c->y0 && p.y <= c->y1;
            const bool on_d = p.x >= d->x0 && p.x <= d->x1 && p.y >= d->y0 && p.y <= d->y1;
            if (!on_c && !on_d) break;
        }
    }
    return false;
}

/* Rolling off a ramp's side, the marble tips over the edge instead of sinking through it. */
static void test_marble_rolls_off_edges(void)
{
    const NativeLevel *level = native_practice_level();
    const CourseSurface *ramp = &level->surfaces[3];
    NativeGame game;
    float height = 0;
    float slope_scale = sqrtf(1.0f + ramp->slope_y * ramp->slope_y);
    float deepest = 0;
    float x_at_top_drop = 0;
    unsigned surface = 0;
    unsigned step;

    puts("marble rolls off edges");
    prepare_playing(&game);
    native_game_init(&game, level);
    native_game_start(&game);
    game.countdown_time = 0;
    native_level_height(level, ramp->x1 - 0.9f, (ramp->y0 + ramp->y1) * 0.5f, &height, &surface);
    game.marble_position = (Vec3){ramp->x1 - 0.9f, (ramp->y0 + ramp->y1) * 0.5f,
                                  height + game.marble_radius * slope_scale};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0.6f, 1.5f, 0};
    game.current_surface = surface;
    game.grounded = true;
    for (step = 0; step < 180 && game.falls == 0; ++step) {
        float edge_z, dx, dz, gap;
        native_game_update_controls(&game, 1.0f / 120.0f, (NativeControls){0.2f, 0, 0});
        if (game.marble_position.x <= ramp->x1 || game.marble_position.y >= ramp->y1) continue;
        edge_z = ramp->z + ramp->slope_y * (game.marble_position.y - ramp->y0);
        dx = game.marble_position.x - ramp->x1;
        dz = game.marble_position.z - edge_z;
        gap = game.marble_radius - sqrtf(dx * dx + dz * dz);
        if (gap > deepest) deepest = gap;
        if (x_at_top_drop == 0 && dz < 0) x_at_top_drop = dx;
    }
    CHECK(deepest < 0.02f, "the marble never sinks into the edge (%.3f)", deepest);
    CHECK(x_at_top_drop > game.marble_radius * 0.9f,
          "it is clear of the edge before dropping below it (%.2f)", x_at_top_drop);
}

static void test_ramp_flight_is_not_a_fall(void)
{
    static const CourseSurface steep_ramp_surfaces[] = {
        {0.0f, 0.0f, 5.0f, 8.0f, 6.0f, 0.0f, -0.75f, SURFACE_RUBBER, {235, 211, 86}},
        {-3.0f, 8.0f, 11.0f, 15.0f, 0.0f, 0.0f, 0.0f, SURFACE_STONE, {91, 216, 180}},
    };
    static const NativeLevel steep_ramp_level = {
        .name = "STEEP RAMP FIXTURE",
        .surfaces = steep_ramp_surfaces,
        .surface_count = sizeof(steep_ramp_surfaces) /
                         sizeof(steep_ramp_surfaces[0]),
        .spawn = {2.5f, 2.0f, 5.2f},
        .goal = {4.0f, 11.5f, 0.72f},
        .goal_radius = 1.0f,
        .time_limit = 60.0f,
    };
    const NativeLevel *practice = native_practice_level();
    unsigned stunned = 0;
    size_t i;

    puts("ramp flight is not a fall");
    for (i = 0; i + 1 < practice->surface_count; ++i) {
        float speed;
        for (speed = 2.0f; speed <= 10.0f; speed += 2.0f) {
            if (rolled_route_stuns(practice, i, speed, 0)) ++stunned;
        }
    }
    CHECK(stunned == 0, "coasting the route never stuns or shatters (%u did)",
          stunned);
    /* Playtest case: full stick down a steep ramp to a flat deck. */
    CHECK(!rolled_route_stuns(&steep_ramp_level, 0, 10.0f, 1.0f),
          "full stick down a steep ramp lands without a stun");
}

static void test_dizzy_control_and_decay(void)
{
    NativeGame normal;
    NativeGame dizzy;
    NativeGame mild;
    NativeGame clear;
    NativeGame resting;
    unsigned step;

    puts("dizzy control and decay");
    prepare_playing(&normal);
    prepare_playing(&dizzy);
    /* Exactly at the peak of the worst stun, level 31 leaves no steering. */
    dizzy.dizzy_severity = 62.0f;
    dizzy.dizzy_time = 31.0f / 30.0f;
    for (step = 0; step < 4; ++step) {
        NativeControls controls = {1, 0, 0};
        native_game_update_controls(&dizzy, 1.0f / 120.0f, controls);
    }
    CHECK(dizzy.marble_velocity.x < 0.05f,
          "the worst stun nearly removes steering at its peak (%.3f)",
          dizzy.marble_velocity.x);
    for (step = 0; step < 30; ++step) {
        NativeControls controls = {1, 0, 0};
        native_game_update_controls(&normal, 1.0f / 120.0f, controls);
    }
    CHECK(fabsf(dizzy.marble_velocity.y) < 0.000001f,
          "the stun scales input and never turns it, as the arcade does (vy %.6f)",
          dizzy.marble_velocity.y);

    prepare_playing(&mild);
    mild.dizzy_severity = 16.0f;
    mild.dizzy_time = 16.0f / 30.0f;
    prepare_playing(&clear);
    for (step = 0; step < 32; ++step) {
        NativeControls controls = {1, 0, 0};
        native_game_update_controls(&mild, 1.0f / 120.0f, controls);
        native_game_update_controls(&clear, 1.0f / 120.0f, controls);
    }
    CHECK(mild.marble_velocity.x > clear.marble_velocity.x * 0.8f,
          "a mild stun barely touches steering (%.2f vs %.2f)",
          mild.marble_velocity.x, clear.marble_velocity.x);

    prepare_playing(&resting);
    resting.dizzy_severity = 62.0f;
    resting.dizzy_time = 62.0f / 30.0f;
    for (step = 0; step < 250; ++step) {
        native_game_update_controls(&resting, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(resting.dizzy_time == 0,
          "the worst stun clears in about 2.07 seconds");
    CHECK(fabsf(resting.marble_position.x) < 0.000001f &&
              fabsf(resting.marble_position.y) < 0.000001f,
          "a stun never drifts a hands-off marble");
}

static void test_steelie_state_and_chase(void)
{
    NativeGame game;
    NativeGame other;
    RenderView view;
    Vec3 spawn;
    float initial_distance;
    float final_distance;
    float maximum_speed = 0;
    unsigned step;

    puts("Practice steelie state and chase");
    prepare_practice(&game);
    spawn = game.steelie_position;
    CHECK(game.steelie_active && !game.steelie_chasing &&
              game.steelie_grounded && game.steelie_surface == 2,
          "Practice initializes an idle grounded steelie on surface 2");
    CHECK(fabsf(spawn.x - 22.6f) < 0.0001f &&
              fabsf(spawn.y - 6.2f) < 0.0001f &&
              fabsf(spawn.z - 10.72f) < 0.0001f,
          "steelie spawn matches the approved look target (%.2f, %.2f, %.2f)",
          spawn.x, spawn.y, spawn.z);
    native_game_init(&other, &test_level);
    CHECK(!other.steelie_active, "non-Practice levels do not spawn a steelie");

    for (step = 0; step < 120; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.steelie_position.x == spawn.x &&
              game.steelie_position.y == spawn.y &&
              game.steelie_position.z == spawn.z,
          "steelie remains still during the race countdown");

    game.countdown_time = 0;
    game.marble_position = (Vec3){18.0f, 6.0f, 10.72f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.current_surface = 2;
    game.grounded = true;
    initial_distance = hypotf(game.marble_position.x - game.steelie_position.x,
                              game.marble_position.y - game.steelie_position.y);
    for (step = 0; step < 240; ++step) {
        float speed;
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        speed = hypotf(game.steelie_velocity.x, game.steelie_velocity.y);
        if (speed > maximum_speed) maximum_speed = speed;
    }
    final_distance = hypotf(game.marble_position.x - game.steelie_position.x,
                            game.marble_position.y - game.steelie_position.y);
    CHECK(game.steelie_chasing, "reaching surface 2 wakes the steelie");
    CHECK(final_distance < initial_distance,
          "steelie closes on a stationary player (%.2f to %.2f)",
          initial_distance, final_distance);
    CHECK(maximum_speed <= 5.001f,
          "steelie horizontal speed remains capped (%.3f)", maximum_speed);

    view = native_game_render_view(&game, 0.5f);
    CHECK(view.steelie_active == game.steelie_active &&
              view.steelie_chasing == game.steelie_chasing &&
              view.steelie_position.x == game.steelie_position.x &&
              view.steelie_velocity.y == game.steelie_velocity.y &&
              view.steelie_radius == game.steelie_radius &&
              view.steelie_surface == game.steelie_surface,
          "RenderView publishes steelie lifecycle and motion fields");
}

static void test_steelie_collision_and_determinism(void)
{
    NativeGame game;
    NativeGame twin_a;
    NativeGame twin_b;
    float before_player_x;
    float before_steelie_x;
    float player_delta;
    float steelie_delta;
    float separation;
    unsigned step;

    puts("steelie collision and determinism");
    prepare_practice(&game);
    game.countdown_time = 0;
    game.marble_position = (Vec3){20.0f, 6.0f, 10.72f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.current_surface = 2;
    game.grounded = true;
    game.steelie_position = (Vec3){21.30f, 6.0f, 10.72f};
    game.previous_steelie_position = game.steelie_position;
    game.steelie_velocity = (Vec3){-4.0f, 0, 0};
    game.steelie_surface = 2;
    game.steelie_grounded = true;
    game.steelie_touching_player = false;
    before_player_x = game.marble_velocity.x;
    before_steelie_x = game.steelie_velocity.x;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    separation = hypotf(game.marble_position.x - game.steelie_position.x,
                        game.marble_position.y - game.steelie_position.y);
    player_delta = fabsf(game.marble_velocity.x - before_player_x);
    steelie_delta = fabsf(game.steelie_velocity.x - before_steelie_x);
    CHECK(has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "steelie contact emits one existing metallic hit cue");
    CHECK(separation >= game.marble_radius + game.steelie_radius - 0.003f,
          "sphere collision separates the player and steelie (%.3f)", separation);
    CHECK(player_delta > steelie_delta,
          "heavier steelie changes speed less than the player (%.2f vs %.2f)",
          steelie_delta, player_delta);
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "sustained contact does not repeat the hit cue");
    game.steelie_position.x = game.marble_position.x + 4.0f;
    game.steelie_velocity = (Vec3){0, 0, 0};
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!game.steelie_touching_player,
          "separating the spheres rearms steelie contact");
    game.steelie_position = (Vec3){game.marble_position.x + 1.30f,
                                   game.marble_position.y,
                                   game.marble_position.z};
    game.steelie_velocity = (Vec3){-4.0f, 0, 0};
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "a later separated contact emits a new hit cue");

    prepare_practice(&game);
    game.countdown_time = 0;
    game.marble_position = (Vec3){20.0f, 6.0f, 10.72f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.current_surface = 2;
    game.grounded = true;
    game.steelie_position = (Vec3){21.30f, 6.0f, 10.72f};
    game.previous_steelie_position = game.steelie_position;
    game.steelie_velocity = (Vec3){0, 0, 0};
    game.steelie_surface = 2;
    game.steelie_grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!game.steelie_touching_player &&
              !has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "resting overlap does not latch or emit a false hit");
    game.steelie_position = (Vec3){game.marble_position.x + 1.30f,
                                   game.marble_position.y,
                                   game.marble_position.z};
    game.steelie_velocity = (Vec3){-4.0f, 0, 0};
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "an inward impulse after resting contact still emits a hit");

    prepare_practice(&game);
    game.countdown_time = 0;
    game.marble_position = (Vec3){20.0f, 6.0f, 10.72f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){20.0f, 0, 0};
    game.current_surface = 2;
    game.grounded = true;
    game.steelie_position = (Vec3){21.30f, 6.0f, 10.72f};
    game.previous_steelie_position = game.steelie_position;
    game.steelie_velocity = (Vec3){0, 0, 0};
    game.steelie_surface = 2;
    game.steelie_grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(hypotf(game.steelie_velocity.x, game.steelie_velocity.y) <= 5.001f,
          "exported steelie speed stays capped after player impulse");

    prepare_practice(&twin_a);
    prepare_practice(&twin_b);
    twin_a.countdown_time = 0;
    twin_b.countdown_time = 0;
    twin_a.marble_position = (Vec3){18.0f, 6.0f, 10.72f};
    twin_b.marble_position = twin_a.marble_position;
    twin_a.previous_marble_position = twin_a.marble_position;
    twin_b.previous_marble_position = twin_b.marble_position;
    twin_a.current_surface = 2;
    twin_b.current_surface = 2;
    for (step = 0; step < 500; ++step) {
        native_game_update_controls(&twin_a, 1.0f / 120.0f,
                                    (NativeControls){0.2f, -0.1f, 0});
        native_game_update_controls(&twin_b, 1.0f / 120.0f,
                                    (NativeControls){0.2f, -0.1f, 0});
    }
    CHECK(native_game_state_hash(&twin_a) == native_game_state_hash(&twin_b),
          "steelie simulation is deterministic for identical inputs");
}

static void test_steelie_course_and_lifecycle(void)
{
    NativeGame game;
    Vec3 spawn;
    Vec3 frozen;
    unsigned step;

    puts("steelie course and lifecycle");
    prepare_practice(&game);
    game.countdown_time = 0;
    spawn = game.steelie_position;
    for (step = 0; step < 600 && game.steelie_surface < 3; ++step) {
        game.marble_position = (Vec3){20.5f, 12.0f, 8.22f};
        game.previous_marble_position = game.marble_position;
        game.marble_velocity = (Vec3){0, 0, 0};
        game.current_surface = 3;
        game.grounded = true;
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.steelie_surface == 3 && game.steelie_grounded,
          "surface-aware chase traverses onto the adjacent ramp");

    game.marble_position = spawn;
    game.previous_marble_position = spawn;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.current_surface = 2;
    game.grounded = true;
    game.steelie_position.z = -15.0f;
    game.steelie_grounded = false;
    game.steelie_fall_time = 1.11f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.falls == 0 && game.steelie_position.x == spawn.x &&
              game.steelie_position.y == spawn.y &&
              game.steelie_surface == 2,
          "steelie fall resets independently without charging a player fall");
    CHECK(game.marble_position.x == spawn.x &&
              game.marble_position.y == spawn.y &&
              !has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "steelie teleport-reset cannot collide on the same tick");

    game.steelie_position.x -= 3.0f;
    game.marble_position.z = -15.0f;
    game.grounded = false;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.falls == 1 && game.steelie_position.x == spawn.x &&
              !game.steelie_chasing,
          "player respawn also resets the steelie and wake state");
    game.marble_position = game.steelie_position;
    game.previous_marble_position = game.marble_position;
    frozen = game.marble_position;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.marble_position.x == frozen.x &&
              game.marble_position.y == frozen.y &&
              !has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "respawn cue grants collision grace at the steelie spawn");

    game.countdown_time = 0;
    game.shatter_time = 0.10f;
    game.steelie_chasing = true;
    frozen = game.steelie_position;
    for (step = 0; step < 6; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.steelie_position.x == frozen.x &&
              game.steelie_position.y == frozen.y &&
              game.steelie_position.z == frozen.z,
          "steelie freezes while the player shatter effect is active");

    game.steelie_position.x -= 2.0f;
    native_game_start(&game);
    CHECK(game.steelie_position.x == spawn.x &&
              game.steelie_position.y == spawn.y &&
              !game.steelie_chasing,
          "race restart restores the steelie spawn and wake state");
}

static void test_render_and_restart(void)
{
    NativeGame game;
    RenderView view;
    uint64_t normal_hash;
    uint64_t dizzy_hash;

    puts("render and restart state");
    prepare_playing(&game);
    normal_hash = native_game_state_hash(&game);
    game.dizzy_time = 0.75f;
    dizzy_hash = native_game_state_hash(&game);
    view = native_game_render_view(&game, 0.5f);
    CHECK(view.dizzy_time == game.dizzy_time,
          "RenderView publishes dizzy_time (%.2f)", view.dizzy_time);
    CHECK(normal_hash != dizzy_hash, "state hash includes dizziness");
    native_game_start(&game);
    CHECK(game.dizzy_time == 0, "restart clears dizziness immediately");

    prepare_playing(&game);
    game.dizzy_time = 0.75f;
    game.marble_position.z = -15.0f;
    game.grounded = false;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.falls == 1 && game.dizzy_time == 0,
          "fall respawn clears dizziness");

    game.mode = GAME_FINISHED;
    game.dizzy_time = 0.02f;
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    CHECK(game.dizzy_time == 0,
          "dizziness still recovers after finish or time-up");
}

static void test_level_marble_radius(void)
{
    static const float invalid_radii[] = {0.0f, -0.25f, NAN, INFINITY};
    NativeLevel preview = test_level;
    NativeLevel next_preview = next_test_level;
    NativeGame legacy;
    NativeGame custom;
    size_t i;

    puts("per-level marble radius");
    native_game_init(&legacy, &test_level);
    CHECK(legacy.marble_radius == 0.72f,
          "zero-filled legacy levels retain radius 0.72 (%.3f)",
          legacy.marble_radius);

    preview.marble_radius = 0.155f;
    native_game_init(&custom, &preview);
    CHECK(custom.marble_radius == 0.155f,
          "a finite positive level radius is selected once at init (%.3f)",
          custom.marble_radius);
    CHECK(native_game_state_hash(&custom) != native_game_state_hash(&legacy),
          "deterministic state identity includes the selected radius");
    native_game_start(&custom);
    CHECK(custom.marble_radius == 0.155f,
          "race start preserves the selected preview radius");
    native_game_update_controls(&custom, 1.0f / 120.0f,
                                (NativeControls){0, 0, INPUT_RESTART});
    CHECK(custom.marble_radius == 0.155f,
          "race restart preserves the selected preview radius");

    for (i = 0; i < sizeof(invalid_radii) / sizeof(invalid_radii[0]); ++i) {
        NativeLevel invalid = test_level;
        NativeGame fallback;
        invalid.marble_radius = invalid_radii[i];
        native_game_init(&fallback, &invalid);
        CHECK(fallback.marble_radius == 0.72f,
              "invalid level radius case %zu fails closed to 0.72", i);
    }

    native_game_start(&legacy);
    legacy.mode = GAME_FINISHED;
    legacy.time_remaining = 4.0f;
    next_preview.marble_radius = 0.155f;
    CHECK(native_game_advance_level(&legacy, &next_preview) &&
              legacy.level == &next_preview &&
              legacy.marble_radius == 0.155f,
          "level advance selects the next level's preview radius");
    native_game_update_controls(&legacy, 1.0f / 120.0f,
                                (NativeControls){0, 0, INPUT_RESTART});
    CHECK(legacy.marble_radius == 0.155f,
          "post-advance restart keeps the next level radius");
}

static void test_time_carry(void)
{
    NativeGame game;
    RenderView view;
    uint64_t carry_hash;
    float finished_with = 17.25f;

    puts("between-race time carry");
    native_game_init(&game, &test_level);
    native_game_start_with_carry(&game, 12.5f);
    game.course_dynamic.words[11] = UINT16_C(0xF040);
    game.course_dynamic.generation = 7;
    game.course_dynamic.geometry_epoch = 11;
    game.course_dynamic.previous_geometry_epoch = 5;
    CHECK(game.time_carried == 12.5f && game.time_bonus == 60.0f &&
              game.time_remaining == 72.5f,
          "a race starts with carried seconds plus its fixed allowance (%.2f)",
          game.time_remaining);
    view = native_game_render_view(&game, 0.5f);
    CHECK(view.time_carried == game.time_carried &&
              view.time_bonus == game.time_bonus,
          "RenderView publishes carried time and the current race bonus");
    carry_hash = native_game_state_hash(&game);
    game.time_carried += 1.0f;
    CHECK(native_game_state_hash(&game) != carry_hash,
          "state hash includes the time carry contract");
    game.time_carried -= 1.0f;

    CHECK(!native_game_advance_level(&game, &next_test_level) &&
              game.level == &test_level,
          "a playing race cannot skip directly to the next course");
    game.mode = GAME_FINISHED;
    game.time_remaining = finished_with;
    CHECK(native_game_advance_level(&game, &next_test_level),
          "a completed race advances to the next course");
    CHECK(game.level == &next_test_level && game.mode == GAME_PLAYING &&
              game.time_carried == finished_with &&
              game.time_bonus == next_test_level.time_limit &&
              game.time_remaining == finished_with + next_test_level.time_limit,
          "unused time carries and the next allowance is added (%.2f + %.2f = %.2f)",
          game.time_carried, game.time_bonus, game.time_remaining);
    CHECK(game.countdown_time == 3.0f && game.elapsed == 0 && game.falls == 0,
          "advancing starts a fresh countdown and race lifecycle");
    CHECK(game.course_dynamic.words[11] == UINT16_C(0xF040) &&
              game.course_dynamic.previous_words[11] == UINT16_C(0xF040) &&
              game.course_dynamic.generation == 7 &&
              game.course_dynamic.previous_generation == 7 &&
              game.course_dynamic.geometry_epoch == 11 &&
              game.course_dynamic.previous_geometry_epoch == 11,
          "global dynamic words and coherent snapshots survive level advance");

    game.time_remaining = 3.0f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, INPUT_RESTART});
    CHECK(game.time_remaining == finished_with + next_test_level.time_limit &&
              game.time_carried == finished_with,
          "restarting the current race preserves its original carried allocation");
    CHECK(game.course_dynamic.words[11] == UINT16_C(0xF040),
          "race restart does not clear global dynamic words");

    native_game_init(&game, &test_level);
    CHECK(game.course_dynamic.words[11] == 0 &&
              game.course_dynamic.generation == 0 &&
              game.course_dynamic.geometry_epoch == 0 &&
              game.course_dynamic.previous_geometry_epoch == 0,
          "power-on game init clears global dynamic words");
    native_game_start_with_carry(&game, -4.0f);
    CHECK(game.time_carried == 0 && game.time_remaining == test_level.time_limit,
          "invalid negative carry is safely clamped to zero");
}

static void test_marble_muncher(void)
{
    NativeGame game;
    NativeGame twin;
    RenderView view;
    Vec3 home;
    uint64_t dormant_hash;
    unsigned step;
    unsigned fall_events = 0;

    puts("Beginner-style Marble Muncher");
    native_game_init(&game, &muncher_test_level);
    native_game_start(&game);
    home = game.hazards[0].position;
    CHECK(game.hazard_count == 1 && game.hazards[0].active &&
              game.hazards[0].phase == HAZARD_DORMANT,
          "the level publishes one active dormant Muncher");
    CHECK(fabsf(home.z - 0.82f) < 0.0001f,
          "Muncher home is supported at ground plus radius (%.2f)", home.z);
    for (step = 0; step < 120; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              game.hazards[0].position.x == home.x &&
              game.hazards[0].position.y == home.y,
          "the Muncher remains frozen during countdown");

    game.countdown_time = 0;
    game.marble_position = (Vec3){10.0f, 0, 0.72f};
    game.previous_marble_position = game.marble_position;
    game.current_surface = 0;
    game.grounded = true;
    for (step = 0; step < 120; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DORMANT,
          "a player outside the activation radius never wakes it");

    game.marble_position = (Vec3){0.5f, 0, 0.72f};
    game.previous_marble_position = game.marble_position;
    dormant_hash = native_game_state_hash(&game);
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.hazards[0].phase == HAZARD_WINDUP,
          "entering range starts a telegraphed windup");
    CHECK(has_hazard_phase_event(&game, 0, HAZARD_MARBLE_MUNCHER,
                                 HAZARD_WINDUP),
          "Muncher windup publishes one actor-addressable phase edge");
    CHECK(native_game_state_hash(&game) != dormant_hash,
          "state hash includes Muncher phase and targeting state");
    CHECK(hypotf(game.hazards[0].hop_target.x - home.x,
                 game.hazards[0].hop_target.y - home.y) <= 3.001f,
          "predicted hop target respects the configured distance cap");
    for (step = 0; step < 30; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_AIRBORNE,
          "windup lasts exactly 30 fixed 120 Hz ticks");
    CHECK(has_hazard_phase_event(&game, 0, HAZARD_MARBLE_MUNCHER,
                                 HAZARD_AIRBORNE),
          "Muncher launch publishes one phase edge");
    for (step = 0; step < 30; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_AIRBORNE &&
              game.hazards[0].position.z > home.z + 2.1f,
          "the 60-tick hop reaches its readable 2.2-unit apex");
    for (step = 0; step < 40 && !game.player_captured; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.player_captured && game.hazards[0].phase == HAZARD_CAPTURE,
          "descending onto the player starts one capture beat");
    CHECK(has_hazard_phase_event(&game, 0, HAZARD_MARBLE_MUNCHER,
                                 HAZARD_CAPTURE),
          "capture publishes one phase edge for VFX/audio");
    CHECK(game.marble_velocity.x == 0 && game.marble_velocity.y == 0 &&
              game.marble_velocity.z == 0,
          "capture freezes player motion immediately");
    view = native_game_render_view(&game, 0.5f);
    CHECK(view.hazard_count == 1 && view.hazards == game.hazards &&
              view.player_captured && view.capturing_hazard == 0 &&
              view.hazard_capture_time == game.hazard_capture_time,
          "RenderView publishes interpolatable hazard and capture state");

    for (step = 0; step < 90 && game.player_captured; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){1, 0, 0});
        if (has_event(&game, GAME_EVENT_FALL, NULL)) ++fall_events;
    }
    CHECK(!game.player_captured && game.falls == 1 && fall_events == 1,
          "capture holds for 78 ticks then emits one fall-style respawn");
    CHECK(step == 78, "capture duration is exactly 78 fixed ticks (%u)", step);
    CHECK(game.marble_position.x == game.checkpoint.x &&
              game.marble_position.y == game.checkpoint.y &&
              game.hazards[0].phase == HAZARD_DORMANT,
          "capture preserves the checkpoint and resets the hazard home");

    native_game_init(&game, &muncher_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    game.marble_position = (Vec3){0.5f, 0, 0.72f};
    game.previous_marble_position = game.marble_position;
    game.current_surface = 0;
    game.grounded = true;
    twin = game;
    for (step = 0; step < 170; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        native_game_update_controls(&twin, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(native_game_state_hash(&game) == native_game_state_hash(&twin),
          "Muncher pursuit and capture remain deterministic");
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, INPUT_RESTART});
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              game.hazards[0].position.x == home.x &&
              !game.player_captured,
          "race restart restores the Muncher lifecycle");

    game.countdown_time = 0;
    game.hazards[0].phase = HAZARD_AIRBORNE;
    game.hazards[0].position.z += 1.0f;
    game.shatter_time = 0.03f;
    {
        Vec3 frozen = game.hazards[0].position;
        native_game_update_controls(&game, 0.01f,
                                    (NativeControls){0, 0, 0});
        CHECK(game.hazards[0].position.x == frozen.x &&
                  game.hazards[0].position.y == frozen.y &&
                  game.hazards[0].position.z == frozen.z,
              "Muncher motion freezes during the player shatter effect");
    }

    native_game_start(&game);
    game.countdown_time = 0;
    game.player_captured = true;
    game.capturing_hazard = 0;
    game.hazards[0].phase = HAZARD_CAPTURE;
    game.hazard_capture_duration = 0.02f;
    game.hazard_capture_time = 0.02f;
    game.hazard_capture_start = game.marble_position;
    game.time_remaining = 0.005f;
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    CHECK(game.mode == GAME_TIME_UP && game.player_captured &&
              game.hazard_capture_time == 0 &&
              game.hazards[0].phase == HAZARD_CAPTURE && game.falls == 0,
          "time-up preserves a coherent captured pose without post-race respawn");

    {
        NativeLevel malformed = muncher_test_level;
        malformed.hazards = NULL;
        malformed.hazard_count = 1;
        native_game_init(&game, &malformed);
        CHECK(game.hazard_count == 0,
              "a null hazard table safely disables malformed metadata");
    }
}

static void test_acid_ooze(void)
{
    NativeGame game;
    NativeGame twin;
    RenderView view;
    unsigned step;
    unsigned fall_events = 0;

    puts("Intermediate-style acid ooze");
    CHECK(HAZARD_CAPTURE == 4,
          "the landed Muncher capture phase keeps its numeric contract");
    native_game_init(&game, &acid_test_level);
    native_game_start(&game);
    CHECK(game.hazard_count == 1 && game.hazards[0].active &&
              game.hazards[0].type == HAZARD_ACID_OOZE &&
              game.hazards[0].phase == HAZARD_DORMANT &&
              fabsf(game.hazards[0].effective_radius -
                         acid_test_spec.radius) < 0.0001f,
          "the level publishes one active acid ooze");
    CHECK(fabsf(game.hazards[0].position.x + 4.0f) < 0.0001f &&
              fabsf(game.hazards[0].position.z - 0.03f) < 0.0001f &&
              fabsf(game.hazards[0].hop_target.x - 4.0f) < 0.0001f,
          "acid endpoints sit just above the supporting deck");
    for (step = 0; step < 60; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              game.hazards[0].phase_time == 0,
          "acid remains frozen during countdown");

    game.countdown_time = 0;
    for (step = 0; step < 108; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_WINDUP,
          "lethal hold lasts exactly 108 ticks");
    CHECK(has_hazard_phase_event(&game, 0, HAZARD_ACID_OOZE,
                                 HAZARD_WINDUP),
          "acid telegraph publishes one phase edge");
    for (step = 0; step < 72; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DISSOLVE,
          "destination telegraph lasts exactly 72 ticks");
    CHECK(has_hazard_phase_event(&game, 0, HAZARD_ACID_OOZE,
                                 HAZARD_DISSOLVE),
          "acid dissolve publishes one phase edge");
    for (step = 0; step < 36; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_MOVING,
          "source dissolve lasts exactly 36 ticks");
    for (step = 0; step < 90; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_MOVING &&
              fabsf(game.hazards[0].position.x) < 0.001f,
          "the 180-tick smooth flow crosses its midpoint at tick 90 (%.3f)",
          game.hazards[0].position.x);
    for (step = 0; step < 90; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_RECOVER &&
              fabsf(game.hazards[0].position.x - 4.0f) < 0.0001f,
          "flow reaches the destination at tick 180");
    for (step = 0; step < 54; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              fabsf(game.hazards[0].hop_target.x + 4.0f) < 0.0001f,
          "54-tick reform reverses the next leg");
    for (step = 0; step < 450; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              fabsf(game.hazards[0].position.x + 4.0f) < 0.0001f,
          "the full ping-pong round trip is exactly 900 ticks");
    view = native_game_render_view(&game, 0.5f);
    CHECK(view.hazards[0].type == HAZARD_ACID_OOZE &&
              view.hazards[0].position.x == game.hazards[0].position.x &&
              view.hazards[0].effective_radius ==
                  game.hazards[0].effective_radius,
          "RenderView publishes acid state and effective footprint");

    native_game_init(&game, &acid_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    game.hazards[0].phase = HAZARD_WINDUP;
    game.hazards[0].phase_time = 0;
    game.marble_position = (Vec3){4, 0, 0.72f};
    game.previous_marble_position = game.marble_position;
    game.current_surface = 0;
    game.grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!game.player_captured,
          "telegraphed destination is non-lethal before the ooze arrives");

    game.hazards[0].phase = HAZARD_MOVING;
    game.hazards[0].phase_time = 0.75f;
    game.hazards[0].hop_start = (Vec3){-4, 0, 0.03f};
    game.hazards[0].hop_target = (Vec3){4, 0, 0.03f};
    game.hazards[0].position = (Vec3){0, 0, 0.03f};
    game.marble_position = (Vec3){1.5f, 0, 0.72f};
    game.previous_marble_position = game.marble_position;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!game.player_captured &&
              fabsf(game.hazards[0].effective_radius -
                         acid_test_spec.radius * 0.5f) < 0.0001f,
          "the flowing glob publishes and uses its reduced physical radius");
    game.marble_position = (Vec3){game.hazards[0].position.x + 1.0f,
                                  game.hazards[0].position.y, 0.72f};
    game.previous_marble_position = game.marble_position;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.player_captured && game.hazards[0].phase == HAZARD_CAPTURE,
          "contact with the moving glob begins a dissolve capture");
    for (step = 0; step < 80 && game.player_captured; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){1, 0, 0});
        if (has_event(&game, GAME_EVENT_FALL, NULL)) ++fall_events;
    }
    CHECK(step == 66 && game.falls == 1 && fall_events == 1,
          "acid dissolves for exactly 66 ticks then respawns once (%u)", step);
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              game.marble_position.x == game.checkpoint.x,
          "acid capture resets its cycle and preserves the checkpoint");

    native_game_init(&game, &acid_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    twin = game;
    for (step = 0; step < 950; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        native_game_update_controls(&twin, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(native_game_state_hash(&game) == native_game_state_hash(&twin),
          "acid cycle remains deterministic across round trips");

    {
        NativeHazardSpec alternate_spec = acid_test_spec;
        NativeLevel alternate_level = acid_test_level;
        alternate_spec.hold_duration += 1.0f / 120.0f;
        alternate_level.hazards = &alternate_spec;
        native_game_init(&game, &acid_test_level);
        native_game_init(&twin, &alternate_level);
        CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
              "state hash includes immutable hazard timing specs");
    }

    {
        NativeHazardSpec malformed_spec = acid_test_spec;
        NativeLevel malformed_level = acid_test_level;
        malformed_spec.path_end.x = 19.5f;
        malformed_level.hazards = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.hazards[0].active,
              "an out-of-bounds acid endpoint safely disables the hazard");
    }
    {
        NativeHazardSpec malformed_spec = acid_test_spec;
        NativeLevel malformed_level = acid_test_level;
        malformed_spec.capture_duration = INFINITY;
        malformed_level.hazards = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.hazards[0].active,
              "an infinite hazard duration safely disables the hazard");
    }
}

static void test_popup_bumper(void)
{
    NativeGame game;
    NativeGame twin;
    RenderView view;
    unsigned step;

    puts("Aerial-style pop-up bumper");
    native_game_init(&game, &popup_test_level);
    native_game_start(&game);
    CHECK(game.hazard_count == 1 && game.hazards[0].active &&
              game.hazards[0].type == HAZARD_POPUP_BUMPER &&
              game.hazards[0].surface_index == 0 &&
              fabsf(game.hazards[0].position.z - 3.83f) < 0.0001f,
          "the level publishes one retracted pop-up bumper");
    for (step = 0; step < 60; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              game.hazards[0].phase_time == 0 &&
              game.hazards[0].position.z == 3.83f,
          "the pop-up remains frozen during countdown");

    game.countdown_time = 0;
    for (step = 0; step < 180; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_WINDUP,
          "the retracted hold lasts exactly 180 ticks");
    CHECK(has_hazard_phase_event(&game, 0, HAZARD_POPUP_BUMPER,
                                 HAZARD_WINDUP),
          "pop-up warning publishes one phase edge");
    for (step = 0; step < 18; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_WINDUP &&
              fabsf(game.hazards[0].position.z - 4.49f) < 0.001f,
          "the 36-tick rise has a smooth midpoint (%.3f)",
          game.hazards[0].position.z);
    for (step = 0; step < 18; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_MOVING &&
              fabsf(game.hazards[0].position.z - 5.15f) < 0.0001f,
          "the bumper reaches its exact raised endpoint at tick 36");
    CHECK(has_hazard_phase_event(&game, 0, HAZARD_POPUP_BUMPER,
                                 HAZARD_MOVING),
          "pop-up activation publishes one phase edge");
    view = native_game_render_view(&game, 0.5f);
    CHECK(view.hazards[0].type == HAZARD_POPUP_BUMPER &&
              view.hazards[0].position.z == game.hazards[0].position.z &&
              view.hazards[0].effective_radius == popup_test_spec.radius,
          "RenderView publishes the pop-up transform and radius");
    for (step = 0; step < 72; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_RECOVER,
          "the raised hold lasts exactly 72 ticks");
    for (step = 0; step < 36; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              fabsf(game.hazards[0].position.z - 3.83f) < 0.0001f,
          "the full pop-up cycle is exactly 324 ticks");

    native_game_init(&game, &popup_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    game.marble_position = (Vec3){21.0f, 37.0f, 5.22f};
    game.previous_marble_position = game.marble_position;
    game.current_surface = 0;
    game.grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!has_event(&game, GAME_EVENT_BUMPER_HIT, NULL) &&
              !game.hazards[0].touching_player,
          "the retracted sphere cannot contact a supported marble");

    game.hazards[0].phase = HAZARD_MOVING;
    game.hazards[0].phase_time = 0;
    game.hazards[0].position = popup_test_spec.path_end;
    game.hazards[0].previous_position = game.hazards[0].position;
    game.marble_position = (Vec3){22.30f, 37.0f, 5.22f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.current_surface = 0;
    game.grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    {
        Vec3 offset = {
            game.marble_position.x - game.hazards[0].position.x,
            game.marble_position.y - game.hazards[0].position.y,
            game.marble_position.z - game.hazards[0].position.z,
        };
        float distance = sqrtf(offset.x * offset.x + offset.y * offset.y +
                               offset.z * offset.z);
        float outgoing = (game.marble_velocity.x * offset.x +
                          game.marble_velocity.y * offset.y +
                          game.marble_velocity.z * offset.z) / distance;
        CHECK(has_event(&game, GAME_EVENT_BUMPER_HIT, NULL) &&
                  game.hazards[0].touching_player && outgoing >= 6.24f,
              "raised contact emits once and targets 6.25 outward speed (%.2f)",
              outgoing);
    }
    game.marble_position = (Vec3){22.30f, 37.0f, 5.22f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!has_event(&game, GAME_EVENT_BUMPER_HIT, NULL),
          "sustained overlap does not repeat the bumper cue");
    game.marble_position = (Vec3){23.0f, 37.0f, 5.22f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(!game.hazards[0].touching_player,
          "0.08-unit separation hysteresis rearms the pop-up");

    {
        NativeHazardSpec coincident_spec = popup_test_spec;
        NativeLevel coincident_level = popup_test_level;
        coincident_spec.path_end.z = 5.22f;
        coincident_level.hazards = &coincident_spec;
        native_game_init(&game, &coincident_level);
        native_game_start(&game);
        game.countdown_time = 0;
        game.hazards[0].phase = HAZARD_MOVING;
        game.hazards[0].position = coincident_spec.path_end;
        game.hazards[0].previous_position = game.hazards[0].position;
        game.marble_position = coincident_spec.path_end;
        game.previous_marble_position = game.marble_position;
        game.marble_velocity = (Vec3){0, 0, 0};
        game.current_surface = 0;
        game.grounded = true;
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        CHECK(isfinite(game.marble_position.z) &&
                  isfinite(game.marble_velocity.z) &&
                  game.marble_velocity.z >= 6.24f && !game.grounded,
              "coincident contact has a deterministic finite upward fallback");
        CHECK(!has_event(&game, GAME_EVENT_DIZZY, NULL) &&
                  !has_event(&game, GAME_EVENT_SHATTER, NULL) &&
                  !has_event(&game, GAME_EVENT_FALL, NULL) &&
                  !game.player_captured,
              "the pop-up never directly creates fall, dizzy, shatter or capture");
    }

    native_game_init(&game, &popup_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    game.hazards[0].phase = HAZARD_WINDUP;
    game.hazards[0].phase_time = 0.10f;
    game.shatter_time = 0.50f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.hazards[0].phase == HAZARD_WINDUP &&
              game.hazards[0].phase_time == 0.10f,
          "pop-up motion freezes during the shatter lifecycle");
    native_game_start(&game);
    CHECK(game.hazards[0].phase == HAZARD_DORMANT &&
              !game.hazards[0].touching_player,
          "race restart restores the retracted lifecycle");

    native_game_init(&game, &popup_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    twin = game;
    for (step = 0; step < 700; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        native_game_update_controls(&twin, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(native_game_state_hash(&game) == native_game_state_hash(&twin),
          "pop-up cycles remain deterministic across twins");
    {
        uint64_t before = native_game_state_hash(&game);
        game.hazards[0].touching_player = !game.hazards[0].touching_player;
        CHECK(native_game_state_hash(&game) != before,
              "state hash includes the pop-up contact latch");
    }
    {
        NativeHazardSpec alternate_spec = popup_test_spec;
        NativeLevel alternate_level = popup_test_level;
        alternate_spec.impulse += 1;
        alternate_level.hazards = &alternate_spec;
        native_game_init(&game, &popup_test_level);
        native_game_init(&twin, &alternate_level);
        CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
              "state hash includes the immutable pop-up impulse");
    }
    {
        NativeHazardSpec malformed_spec = popup_test_spec;
        NativeLevel malformed_level = popup_test_level;
        malformed_spec.impulse = INFINITY;
        malformed_level.hazards = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.hazards[0].active,
              "a non-finite pop-up spec safely disables the hazard");
    }
    {
        NativeHazardSpec malformed_spec = popup_test_spec;
        NativeLevel malformed_level = popup_test_level;
        malformed_spec.home.z = -FLT_MAX;
        malformed_spec.path_end.z = FLT_MAX;
        malformed_level.hazards = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.hazards[0].active,
              "finite endpoints with an overflowing delta disable safely");
    }
}

static void test_wave_ramp(void)
{
    NativeGame game;
    NativeGame twin;
    NativeSurfaceSample sample;
    NativeSurfaceSample plus;
    NativeSurfaceSample minus;
    NativeSurfaceSample reference;
    RenderView view;
    float max_contact_error = 0;
    bool false_event = false;
    unsigned step;

    puts("Intermediate-style travelling wave shortcut");
    native_game_init(&game, &wave_test_level);
    CHECK(game.wave_ramp_count == 1 && game.wave_ramps[0].active &&
              wave_test_spec.cell_size == 0.25f,
          "the level publishes one validated wave ramp and canonical grid");
    CHECK(native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 0,
                                  24.5f, 38.0f, &sample) &&
              fabsf(sample.height - 2.5f) < 0.0001f &&
              sample.surface_velocity.z > 1.56f,
          "the center starts level on its maximum upstroke (%.3f u/s)",
          sample.surface_velocity.z);
    CHECK(native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 60,
                                  24.5f, 38.0f, &sample) &&
              fabsf(sample.height - 3.0f) < 0.0001f &&
              fabsf(sample.surface_velocity.z) < 0.0001f,
          "quarter-cycle center is the exact +0.50 crest");
    CHECK(native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 180,
                                  24.5f, 38.0f, &sample) &&
              fabsf(sample.height - 2.0f) < 0.0001f,
          "three-quarter-cycle center is a real -0.50 trough");
    CHECK(native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 240,
                                  24.5f, 38.0f, &sample) &&
              fabsf(sample.height - 2.5f) < 0.0001f,
          "the analytic wave repeats exactly every 240 ticks");
    {
        const double long_tick = 16777216.0;
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec, long_tick,
                                24.5f, 37.1f, &sample);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec,
                                fmod(long_tick, 240.0),
                                24.5f, 37.1f, &reference);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec,
                                long_tick + 1.0, 24.5f, 37.1f, &plus);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec,
                                fmod(long_tick + 1.0, 240.0),
                                24.5f, 37.1f, &minus);
        CHECK(sample.height == reference.height && plus.height == minus.height &&
                  plus.height != sample.height,
              "double tick sampling preserves adjacent phases beyond 2^24");
    }

    CHECK(native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                  22.0f, 38.0f, &sample) &&
              fabsf(sample.height - 2.5f) < 0.0001f &&
              fabsf(sample.normal.x) < 0.0001f &&
              fabsf(sample.normal.y) < 0.0001f &&
              fabsf(sample.surface_velocity.z) < 0.0001f,
          "lateral boundary is C1-flat with zero surface velocity");
    CHECK(native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                  24.5f, 34.0f, &sample) &&
              fabsf(sample.height - 2.5f) < 0.0001f &&
              fabsf(sample.normal.x) < 0.0001f &&
              fabsf(sample.normal.y) < 0.0001f &&
              fabsf(sample.surface_velocity.z) < 0.0001f,
          "longitudinal boundary is C1-flat with zero surface velocity");

    {
        const float epsilon = 0.001f;
        float slope_x;
        float slope_y;
        float normal_slope_x;
        float normal_slope_y;
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                22.5f + epsilon, 37.1f, &plus);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                22.5f - epsilon, 37.1f, &minus);
        slope_x = (plus.height - minus.height) / (2 * epsilon);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                22.5f, 37.1f + epsilon, &plus);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                22.5f, 37.1f - epsilon, &minus);
        slope_y = (plus.height - minus.height) / (2 * epsilon);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                22.5f, 37.1f, &sample);
        normal_slope_x = -sample.normal.x / sample.normal.z;
        normal_slope_y = -sample.normal.y / sample.normal.z;
        CHECK(fabsf(slope_x - normal_slope_x) < 0.003f &&
                  fabsf(slope_y - normal_slope_y) < 0.003f,
              "analytic normal matches finite-difference height slopes");
    }
    {
        const float tick_epsilon = 0.01f;
        float finite_velocity;
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec,
                                37 + tick_epsilon, 22.5f, 37.1f, &plus);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec,
                                37 - tick_epsilon, 22.5f, 37.1f, &minus);
        finite_velocity = (plus.height - minus.height) /
                          (2 * tick_epsilon / 120.0f);
        native_wave_ramp_sample(&wave_test_level, &wave_test_spec, 37,
                                22.5f, 37.1f, &sample);
        CHECK(fabsf(finite_velocity - sample.surface_velocity.z) < 0.003f,
              "analytic surface velocity matches finite differences");
    }

    CHECK(native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                      game.wave_ramp_count, 20.0f, 38.0f,
                                      &sample) && !sample.dynamic &&
              sample.surface_index == 0 && sample.material == SURFACE_ICE,
          "the static side bypass preserves owner material and identity");
    game.wave_ramps[0].tick = 180;
    CHECK(native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                      game.wave_ramp_count, 24.5f, 38.0f,
                                      &sample) && sample.dynamic &&
              sample.height < 2.5f && sample.surface_index == 0,
          "dynamic sampling replaces the owner plane instead of clipping troughs");

    native_game_start(&game);
    for (step = 0; step < 60; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.wave_ramps[0].tick == 0,
          "wave phase remains frozen throughout countdown");
    game.countdown_time = 0;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    view = native_game_render_view(&game, 0.5f);
    CHECK(game.wave_ramps[0].previous_tick == 0 &&
              game.wave_ramps[0].tick == 1 && view.wave_ramp_count == 1 &&
              view.wave_ramps[0].tick == 1,
          "RenderView publishes previous/current unwrapped wave ticks");
    game.shatter_time = 0.5f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.wave_ramps[0].tick == 1 &&
              game.wave_ramps[0].previous_tick == 1,
          "wave phase freezes coherently during shatter");
    native_game_start(&game);
    CHECK(game.wave_ramps[0].tick == 0 &&
              game.wave_ramps[0].previous_tick == 0 &&
              game.wave_ramps[0].launch_cooldown_ticks == 0,
          "restart resets phase and launch cooldown");

    game.countdown_time = 0;
    game.wave_ramps[0].launch_cooldown_ticks = 1000;
    native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                game.wave_ramp_count, 24.5f, 38.0f, &sample);
    game.marble_position = (Vec3){
        24.5f, 38.0f, sample.height + game.marble_radius / sample.normal.z};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = sample.surface_velocity;
    game.current_surface = 0;
    game.grounded = true;
    for (step = 0; step < 240; ++step) {
        float contact_error;
        game.marble_position.x = 24.5f;
        game.marble_position.y = 38.0f;
        game.marble_velocity.x = 0;
        game.marble_velocity.y = 0;
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                    game.wave_ramp_count, 24.5f, 38.0f,
                                    &sample);
        contact_error = fabsf((game.marble_position.z - sample.height) *
                                  sample.normal.z -
                              game.marble_radius);
        if (contact_error > max_contact_error) {
            max_contact_error = contact_error;
        }
        if (!game.grounded || has_event(&game, GAME_EVENT_IMPACT, NULL) ||
            has_event(&game, GAME_EVENT_DIZZY, NULL) ||
            has_event(&game, GAME_EVENT_SHATTER, NULL) ||
            has_event(&game, GAME_EVENT_FALL, NULL)) {
            false_event = true;
        }
    }
    CHECK(!false_event && max_contact_error < 0.003f,
          "a carried marble rides a full cycle grounded without false events (%.4f)",
          max_contact_error);

    native_game_start(&game);
    game.countdown_time = 0;
    native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                game.wave_ramp_count, 24.5f, 38.0f, &sample);
    game.marble_position = (Vec3){
        24.5f, 38.0f, sample.height + game.marble_radius / sample.normal.z};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = sample.surface_velocity;
    game.current_surface = 0;
    game.grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                game.wave_ramp_count, game.marble_position.x,
                                game.marble_position.y, &sample);
    {
        Vec3 relative = {
            game.marble_velocity.x - sample.surface_velocity.x,
            game.marble_velocity.y - sample.surface_velocity.y,
            game.marble_velocity.z - sample.surface_velocity.z,
        };
        float relative_normal_speed =
            relative.x * sample.normal.x + relative.y * sample.normal.y +
            relative.z * sample.normal.z;
        CHECK(!game.grounded &&
                  game.wave_ramps[0].launch_cooldown_ticks == 90 &&
                  fabsf(relative_normal_speed - 2.60f) < 0.02f &&
                  game.marble_velocity.y > 0,
              "core upstroke launches forward once at controlled speed (%.2f)",
              relative_normal_speed);
    }
    CHECK(!has_event(&game, GAME_EVENT_IMPACT, NULL) &&
              !has_event(&game, GAME_EVENT_DIZZY, NULL) &&
              !has_event(&game, GAME_EVENT_SHATTER, NULL),
          "wave launch itself emits no impact, dizzy or shatter cue");

    native_game_start(&game);
    game.countdown_time = 0;
    native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                game.wave_ramp_count, 22.5f, 38.0f, &sample);
    game.marble_position = (Vec3){
        22.5f, 38.0f, sample.height + game.marble_radius / sample.normal.z};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = sample.surface_velocity;
    game.current_surface = 0;
    game.grounded = true;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.grounded && game.wave_ramps[0].launch_cooldown_ticks == 0,
          "the lateral blend remains a non-launching seam zone");

    native_game_start(&game);
    game.countdown_time = 0;
    game.wave_ramps[0].tick = 60;
    game.wave_ramps[0].previous_tick = 60;
    game.wave_ramps[0].launch_cooldown_ticks = 100;
    native_level_surface_sample(&wave_test_level, game.wave_ramps,
                                game.wave_ramp_count, 24.5f, 38.0f, &sample);
    game.marble_position = (Vec3){
        24.5f, 38.0f, sample.height + game.marble_radius / sample.normal.z +
                           0.01f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, -2.0f};
    game.current_surface = 1;
    game.grounded = false;
    game.fall_time = 0.10f;
    {
        Vec3 checkpoint = game.checkpoint;
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        CHECK(game.current_surface == 0 &&
                  has_event(&game, GAME_EVENT_IMPACT, NULL),
              "a genuine airborne drop lands using relative deck motion");
        CHECK(game.checkpoint.x == checkpoint.x &&
                  game.checkpoint.y == checkpoint.y &&
                  game.checkpoint.z == checkpoint.z &&
                  !has_event(&game, GAME_EVENT_CHECKPOINT, NULL),
              "the moving shortcut never stores a phase-dependent checkpoint");
    }

    game.wave_ramps[0].tick = 17;
    game.wave_ramps[0].previous_tick = 17;
    game.respawn_cue_time = 0.10f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.wave_ramps[0].tick == 17,
          "wave phase freezes throughout the respawn cue");
    game.respawn_cue_time = 0;
    game.marble_position.z = -20;
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.grounded = false;
    game.fall_time = 1.11f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.falls == 1 && game.wave_ramps[0].tick == 0 &&
              game.wave_ramps[0].launch_cooldown_ticks == 0,
          "ordinary fall respawn resets phase and cooldown");
    game.mode = GAME_TIME_UP;
    game.wave_ramps[0].tick = 23;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.wave_ramps[0].tick == 23,
          "wave phase freezes after time-up");

    native_game_init(&game, &wave_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    twin = game;
    for (step = 0; step < 500; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        native_game_update_controls(&twin, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(native_game_state_hash(&game) == native_game_state_hash(&twin),
          "wave phase and physics remain deterministic across twins");
    {
        uint64_t before = native_game_state_hash(&game);
        ++game.wave_ramps[0].tick;
        CHECK(native_game_state_hash(&game) != before,
              "state hash includes mutable wave phase");
    }
    {
        NativeWaveRampSpec alternate_spec = wave_test_spec;
        NativeLevel alternate_level = wave_test_level;
        alternate_spec.amplitude = 0.45f;
        alternate_level.wave_ramps = &alternate_spec;
        native_game_init(&game, &wave_test_level);
        native_game_init(&twin, &alternate_level);
        CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
              "state hash includes immutable wave configuration");
    }
    {
        NativeWaveRampSpec malformed_spec = wave_test_spec;
        NativeLevel malformed_level = wave_test_level;
        malformed_spec.amplitude = INFINITY;
        malformed_level.wave_ramps = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.wave_ramps[0].active,
              "non-finite wave metadata safely disables the lane");
    }
    {
        NativeWaveRampSpec malformed_spec = wave_test_spec;
        NativeLevel malformed_level = wave_test_level;
        malformed_spec.period_ticks = 1200;
        malformed_level.wave_ramps = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.wave_ramps[0].active,
              "unsafe launch thresholds versus deck speed disable safely");
    }
    {
        NativeWaveRampSpec malformed_spec = wave_test_spec;
        NativeLevel malformed_level = wave_test_level;
        malformed_spec.y1 = malformed_spec.y0 + 0.25f;
        malformed_level.wave_ramps = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.wave_ramps[0].active,
              "a finite near-zero longitudinal span disables safely");
    }
    {
        NativeWaveRampSpec malformed_spec = wave_test_spec;
        NativeLevel malformed_level = wave_test_level;
        malformed_spec.blend_width = 0.01f;
        malformed_level.wave_ramps = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.wave_ramps[0].active,
              "an unsafe cross-slope blend disables safely");
    }
    {
        NativeWaveRampSpec malformed_spec = wave_test_spec;
        NativeLevel malformed_level = wave_test_level;
        malformed_spec.period_ticks = 1;
        malformed_spec.amplitude = 0.001f;
        malformed_spec.launch_threshold = 0.001f;
        malformed_level.wave_ramps = &malformed_spec;
        native_game_init(&game, &malformed_level);
        CHECK(!game.wave_ramps[0].active,
              "aliased one-tick periods disable safely");
    }
}

static void test_course_v1_gameplay_support(void)
{
    NativeGame game;
    NativeGame twin;
    float highest = -1.0f;
    unsigned surface = 0;
    unsigned step;

    puts("course-v1 gameplay support");
    CHECK(native_level_height(&course_test_level, 0.125f, 0.125f,
                              &highest, &surface) &&
              fabsf(highest - 2.0f) < 0.0001f && surface == 2,
          "generic height lookup selects the upper layered deck (%.3f, region %u)",
          highest, surface);

    native_game_init(&game, &course_test_level);
    native_game_start(&game);
    game.countdown_time = 0;
    CHECK(game.grounded && game.current_surface == 1 &&
              fabsf(game.marble_position.z - game.marble_radius) < 0.0001f,
          "spawn probe preserves the authored lower deck under an overpass");

    for (step = 0; step < 10; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0.05f, 0, 0});
    }
    CHECK(game.grounded && game.current_surface == 1,
          "rolling remains on the z-aware lower course triangle");
    CHECK(game.marble_position.z < 1.0f,
          "course physics never snaps the marble to the overlapping upper deck (z %.3f)",
          game.marble_position.z);
    CHECK(game.checkpoint.z < 1.0f,
          "course cell checkpoint flags preserve a lower-layer respawn");
    {
        NativeFaceRef first_checkpoint = game.checkpoint_course_face;
        game.marble_position.x = 0.375f;
        game.previous_marble_position = game.marble_position;
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        CHECK(game.current_surface == 1 &&
                  game.current_course_face.patch_id == 10 &&
                  game.current_course_face.cell_index == 1 &&
                  game.checkpoint_course_face.cell_index == 1 &&
                  game.checkpoint.x > 0.25f &&
                  (first_checkpoint.patch_id !=
                       game.checkpoint_course_face.patch_id ||
                   first_checkpoint.cell_index !=
                       game.checkpoint_course_face.cell_index),
              "same-region course cells keep distinct checkpoint identity "
              "(surface %u, face %u/%u, checkpoint %u/%u at %.3f)",
              game.current_surface,
              game.current_course_face.patch_id,
              game.current_course_face.cell_index,
              game.checkpoint_course_face.patch_id,
              game.checkpoint_course_face.cell_index,
              game.checkpoint.x);
    }
    game.current_surface = 2;
    game.marble_position.z = -20.0f;
    game.fall_time = 1.11f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.current_surface == 1 && game.marble_position.z < 1.0f &&
              game.current_course_face.patch_id == 10 &&
              game.current_course_face.cell_index == 1 &&
              fabsf(game.respawn_cue_time - 0.45f) < 0.0001f,
          "respawn keeps the checkpoint on its authored face and lower layer");
    {
        NativeLevel local_level = course_test_level;
        NativeGame local_game;
        const Vec3 fall_position = {1.26f, 0.125f, -20.0f};
        Vec3 frozen_position;
        float frozen_elapsed;
        float respawn_cells;
        unsigned cell;
        unsigned frozen_ticks = 0;
        bool moved_while_frozen = false;

        local_level.course = &respawn_course_asset;
        local_level.spawn = (Vec3){0.125f, 0.125f, 0.155f};
        local_level.goal = (Vec3){20.0f, 20.0f, 0.155f};
        local_level.marble_radius = 0.155f;
        local_level.local_respawn_enabled = true;
        local_level.arcade_physics_enabled = true;
        native_game_init(&local_game, &local_level);
        native_game_start(&local_game);
        local_game.countdown_time = 0;
        for (cell = 1; cell < 5; ++cell) {
            local_game.marble_position =
                (Vec3){((float)cell + 0.5f) * 0.25f, 0.125f, 0.155f};
            local_game.previous_marble_position = local_game.marble_position;
            local_game.marble_velocity = (Vec3){0, 0, 0};
            local_game.arcade_planar_body.position_x = (int32_t)llround(
                local_game.marble_position.x * 4.0 *
                (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT));
            local_game.arcade_planar_body.position_y = (int32_t)llround(
                local_game.marble_position.y * 4.0 *
                (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT));
            local_game.arcade_planar_body.velocity_x = 0;
            local_game.arcade_planar_body.velocity_y = 0;
            local_game.arcade_body_time = 0;
            for (unsigned tick = 0; tick < 4; ++tick) {
                native_game_update_controls(&local_game, 1.0f / 120.0f,
                                            (NativeControls){0});
            }
        }
        CHECK(local_game.checkpoint_course_face.cell_index == 2 &&
                  local_game.local_respawn_previous_face.cell_index == 3 &&
                  local_game.local_respawn_candidate_face.cell_index == 4,
              "local respawn retains two completed static cells behind the marble");

        local_game.marble_position = fall_position;
        local_game.previous_marble_position = fall_position;
        local_game.marble_velocity = (Vec3){0, 0, 0};
        local_game.arcade_planar_body.position_x = (int32_t)llround(
            fall_position.x * 4.0 *
            (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT));
        local_game.arcade_planar_body.position_y = (int32_t)llround(
            fall_position.y * 4.0 *
            (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT));
        local_game.arcade_planar_body.velocity_x = 0;
        local_game.arcade_planar_body.velocity_y = 0;
        local_game.arcade_body_time = 0.02f;
        local_game.grounded = false;
        local_game.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
        local_game.arcade_vertical_airborne = true;
        local_game.fall_time = 1.11f;
        for (unsigned tick = 0; tick < 4 && local_game.falls == 0; ++tick) {
            native_game_update_controls(&local_game, 1.0f / 120.0f,
                                        (NativeControls){0});
        }
        respawn_cells = hypotf(
            fall_position.x - local_game.marble_position.x,
            fall_position.y - local_game.marble_position.y) / 0.25f;
        CHECK(local_game.falls == 1 && respawn_cells >= 2.0f &&
                  respawn_cells <= 3.5f &&
                  local_game.current_course_face.cell_index == 2 &&
                  fabsf(local_game.respawn_cue_time - 1.6f) < 0.0001f,
              "arcade course fall respawns %.2f cells back and starts a 1.6 s hold",
              respawn_cells);

        frozen_position = local_game.marble_position;
        frozen_elapsed = local_game.elapsed;
        while (local_game.respawn_cue_time > 0 && frozen_ticks < 240) {
            native_game_update_controls(&local_game, 1.0f / 120.0f,
                                        (NativeControls){1, 0, 0});
            moved_while_frozen = moved_while_frozen ||
                fabsf(local_game.marble_position.x - frozen_position.x) >
                    0.000001f ||
                fabsf(local_game.marble_position.y - frozen_position.y) >
                    0.000001f;
            ++frozen_ticks;
        }
        CHECK(!moved_while_frozen && frozen_ticks >= 192 &&
                  frozen_ticks <= 193 &&
                  fabsf((local_game.elapsed - frozen_elapsed) -
                        (float)frozen_ticks / 120.0f) < 0.0002f,
              "arcade respawn holds controls for %.3f s while the race clock runs",
              (float)frozen_ticks / 120.0f);
        for (unsigned tick = 0; tick < 4; ++tick) {
            native_game_update_controls(&local_game, 1.0f / 120.0f,
                                        (NativeControls){1, 0, 0});
        }
        CHECK(fabsf(local_game.marble_position.x - frozen_position.x) >
                  0.000001f ||
                  fabsf(local_game.marble_position.y - frozen_position.y) >
                  0.000001f,
              "arcade controls resume on the first body after the respawn hold");
    }
    {
        NativeCourseAsset alternate_asset = course_level_asset;
        NativeLevel alternate_level = course_test_level;
        alternate_asset.content_hash = UINT64_C(1);
        alternate_level.course = &alternate_asset;
        native_game_init(&game, &course_test_level);
        native_game_init(&twin, &alternate_level);
        CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
              "gameplay state identity includes the immutable course hash");
    }
    native_game_init(&game, &course_test_level);
    native_game_init(&twin, &course_test_level);
    twin.current_course_face =
        (NativeFaceRef){10, 1, NATIVE_COURSE_FACE_TOP, 0};
    CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
          "gameplay state identity includes the active course face");
    native_game_init(&game, &course_test_level);
    native_game_init(&twin, &course_test_level);
    twin.checkpoint_course_face =
        (NativeFaceRef){10, 1, NATIVE_COURSE_FACE_TOP, 0};
    CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
          "gameplay state identity includes the checkpoint course face");
    native_game_init(&game, &course_test_level);
    native_game_init(&twin, &course_test_level);
    twin.local_respawn_previous.x += 0.25f;
    CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
          "gameplay state identity includes local respawn position history");
    native_game_init(&game, &course_test_level);
    native_game_init(&twin, &course_test_level);
    twin.local_respawn_previous_face =
        (NativeFaceRef){10, 1, NATIVE_COURSE_FACE_TOP, 0};
    CHECK(native_game_state_hash(&game) != native_game_state_hash(&twin),
          "gameplay state identity includes local respawn face history");
}

static bool bind_overlay_course(NativeGame *game)
{
    NativeCourseDynamicInput input = {0};
    overlay_course_asset.content_hash = 0;
    overlay_course_asset.content_hash =
        native_course_content_hash(&overlay_course_asset);
    overlay_course_sidecar.asset_content_hash =
        overlay_course_asset.content_hash;
    overlay_course_sidecar.identity = 0;
    overlay_course_sidecar.identity =
        native_course_dynamic_sidecar_hash(&overlay_course_sidecar);
    return native_course_dynamic_validate_sidecar(&overlay_course_sidecar) &&
           native_course_dynamic_setup(
               &game->course_dynamic, &overlay_course_asset,
               &overlay_course_sidecar, input);
}

static void test_render_view_course_overlay_contract(void)
{
    NativeGame game;
    NativeLevel local_level;
    NativeCourseAsset copied_asset;
    RenderView view;
    RenderView changed;
    HdGpuCourseMeshKey base_key;
    HdGpuCourseMeshKey key;

    puts("RenderView course overlay and renderer cache contract");
    overlay_course_asset.content_hash = 0;
    overlay_course_asset.content_hash =
        native_course_content_hash(&overlay_course_asset);
    native_game_init(&game, &overlay_course_level);
    native_game_start(&game);
    CHECK(bind_overlay_course(&game),
          "renderer contract binds the exact synthetic sidecar");
    game.course_dynamic.previous_geometry_epoch = 3;
    game.course_dynamic.geometry_epoch = 4;
    view = native_game_render_view(&game, 0.5f);
    CHECK(view.course_overlays_valid &&
              view.course_overlay_current.identity ==
                  overlay_course_sidecar.identity &&
              view.course_overlay_current.generation == 4 &&
              view.course_overlay_previous.generation == 3 &&
              render_view_course_overlay(
                  &view, &overlay_course_asset, false) != NULL,
          "RenderView publishes borrowed semantic current/previous views");
    base_key = hd_gpu_course_mesh_key(&view);
    CHECK(base_key.overlay_identity == overlay_course_sidecar.identity &&
              base_key.geometry_epoch == 4,
          "renderer key uses sidecar identity and current geometry epoch");

    game.course_dynamic.generation++;
    view = native_game_render_view(&game, 0.5f);
    key = hd_gpu_course_mesh_key(&view);
    CHECK(hd_gpu_course_mesh_key_equal(base_key, key),
          "owner publication without geometry change preserves the mesh key");
    game.course_dynamic.previous_geometry_epoch++;
    view = native_game_render_view(&game, 0.5f);
    key = hd_gpu_course_mesh_key(&view);
    CHECK(hd_gpu_course_mesh_key_equal(base_key, key),
          "previous geometry epoch does not invalidate authoritative current mesh");
    game.course_dynamic.geometry_epoch++;
    view = native_game_render_view(&game, 0.5f);
    key = hd_gpu_course_mesh_key(&view);
    CHECK(!hd_gpu_course_mesh_key_equal(base_key, key) &&
              key.geometry_epoch == 5,
          "current geometry epoch invalidates the renderer mesh key");

    local_level = overlay_course_level;
    game.level = &local_level;
    view = native_game_render_view(&game, 0.5f);
    base_key = hd_gpu_course_mesh_key(&view);
    local_level.goal.x = nextafterf(local_level.goal.x, INFINITY);
    changed = native_game_render_view(&game, 0.5f);
    key = hd_gpu_course_mesh_key(&changed);
    CHECK(!hd_gpu_course_mesh_key_equal(base_key, key),
          "bitwise finish-goal input change invalidates its baked mesh");

    copied_asset = overlay_course_asset;
    CHECK(render_view_course_overlay(&view, &copied_asset, false) == NULL,
          "same-identity asset at another address cannot borrow the overlay");
    changed = view;
    changed.course_overlay_previous.context = &changed;
    CHECK(render_view_course_overlay(
              &changed, &overlay_course_asset, false) == NULL &&
              hd_gpu_course_mesh_key(&changed).overlay_identity == 0,
          "mismatched borrowed contexts fail closed to immutable geometry");
    changed = view;
    changed.course_overlay_asset_hash ^= UINT64_C(1);
    CHECK(render_view_course_overlay(
              &changed, &overlay_course_asset, false) == NULL &&
              hd_gpu_course_mesh_key(&changed).overlay_identity == 0,
          "asset content mismatch fails closed to immutable renderer key");
    changed = view;
    changed.course_overlay_version_minor++;
    CHECK(render_view_course_overlay(
              &changed, &overlay_course_asset, false) == NULL &&
              hd_gpu_course_mesh_key(&changed).overlay_identity == 0,
          "asset version mismatch fails closed to immutable renderer key");
    game.course_dynamic.owner_count++;
    changed = native_game_render_view(&game, 0.5f);
    CHECK(!changed.course_overlays_valid &&
              hd_gpu_course_mesh_key(&changed).overlay_identity == 0,
          "owner-count mismatch is rejected before RenderView publication");
    game.course_dynamic.owner_count--;
    game.course_dynamic.sidecar_identity ^= UINT64_C(1);
    changed = native_game_render_view(&game, 0.5f);
    CHECK(!changed.course_overlays_valid &&
              hd_gpu_course_mesh_key(&changed).overlay_identity == 0 &&
              hd_gpu_course_mesh_key(&changed).geometry_epoch == 0,
          "runtime token mismatch publishes an immutable renderer key");
}

static void place_on_overlay_cell(NativeGame *game)
{
    game->marble_position = (Vec3){5.0f, 2.0f, 1.72f};
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->grounded = true;
    game->fall_time = 0;
}

static void test_course_dynamic_overlay_consumers(void)
{
    NativeGame game;
    NativeCourseDynamicRuntime runtime_before;
    NativeGame coherent;
    NativeGame unbound;
    NativeGame immutable;
    NativeGame token_mismatch;
    NativeGame asset_mismatch;
    NativeGame unbound_respawn;
    NativeGame mismatch_respawn;
    NativeGame barrier_dynamic;
    NativeGame barrier_immutable;
    NativeGame barrier_mismatch;
    NativeGame barrier_arcade;
    NativeCourseAsset mismatched_asset;
    NativeLevel mismatched_level;
    NativeLevel arcade_level;
    NativeFaceRef initial_checkpoint;

    puts("course dynamic overlay gameplay consumers");
    overlay_course_asset.content_hash = 0;
    overlay_course_asset.content_hash =
        native_course_content_hash(&overlay_course_asset);

    native_game_init(&game, &overlay_course_level);
    native_game_start(&game);
    game.countdown_time = 0;
    initial_checkpoint = game.checkpoint_course_face;
    CHECK(bind_overlay_course(&game),
          "synthetic sidecar validates and binds to its exact asset");
    game.course_dynamic.previous_words[0] = 0;
    game.course_dynamic.words[0] = 1;
    game.course_dynamic.previous_geometry_epoch = 0;
    game.course_dynamic.geometry_epoch = 1;
    place_on_overlay_cell(&game);
    /* Preserve padding too: the assertion below intentionally checks bytes. */
    memcpy(&runtime_before, &game.course_dynamic, sizeof(runtime_before));
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.grounded &&
              game.current_course_face.patch_id == 30 &&
              game.current_course_face.cell_index == 1 &&
              fabsf(game.marble_position.z - 1.97f) < 0.001f,
          "current overlay raises gameplay support to its resolved height (%.3f)",
          game.marble_position.z);
    CHECK(fabsf(game.marble_velocity.z - 30.0f) < 0.01f,
          "matching previous/current faces yield exact 120 Hz deck velocity (%.3f)",
          game.marble_velocity.z);
    CHECK(memcmp(&runtime_before, &game.course_dynamic,
                 sizeof(runtime_before)) == 0,
          "gameplay consumers never mutate dynamic body/tick/generation state");
    CHECK(game.checkpoint_course_face.patch_id == initial_checkpoint.patch_id &&
              game.checkpoint_course_face.cell_index ==
                  initial_checkpoint.cell_index &&
              game.checkpoint.x < 4.0f,
          "a bound dynamic cell never promotes a phase-dependent checkpoint");

    game.course_dynamic.previous_words[0] = 2;
    game.course_dynamic.words[0] = 2;
    game.course_dynamic.previous_geometry_epoch = 2;
    game.course_dynamic.geometry_epoch = 2;
    game.checkpoint = (Vec3){5.0f, 2.0f, 1.97f};
    game.checkpoint_course_face = game.current_course_face;
    game.marble_position = (Vec3){5.0f, 2.0f, -20.0f};
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.grounded = false;
    game.fall_time = 1.11f;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.falls == 1 &&
              fabsf(game.checkpoint.z - 1.97f) < 0.001f &&
              fabsf(game.marble_position.z - 2.22f) < 0.001f &&
              game.current_course_face.cell_index == 1,
          "respawn resamples current dynamic Z without rewriting the checkpoint (%.3f)",
          game.marble_position.z);

    native_game_init(&coherent, &overlay_course_level);
    native_game_start(&coherent);
    coherent.countdown_time = 0;
    CHECK(bind_overlay_course(&coherent),
          "coherent snapshot test binds its exact sidecar");
    place_on_overlay_cell(&coherent);
    initial_checkpoint = coherent.checkpoint_course_face;
    native_game_update_controls(&coherent, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(fabsf(coherent.marble_position.z - 1.72f) < 0.001f &&
              fabsf(coherent.marble_velocity.z) < 0.001f &&
              coherent.checkpoint_course_face.cell_index ==
                  initial_checkpoint.cell_index,
          "coherent bound snapshots have zero velocity and still suppress checkpoints");

    native_game_init(&unbound, &overlay_course_level);
    native_game_start(&unbound);
    unbound.countdown_time = 0;
    CHECK(bind_overlay_course(&unbound),
          "unbound-cell test binds the sidecar");
    unbound.current_course_face =
        (NativeFaceRef){30, 1, NATIVE_COURSE_FACE_TOP, 0};
    unbound.checkpoint_course_face = unbound.current_course_face;
    unbound.checkpoint = (Vec3){5.0f, 2.0f, 1.72f};
    unbound.marble_position = (Vec3){1.0f, 2.0f, 0.72f};
    unbound.previous_marble_position = unbound.marble_position;
    unbound.marble_velocity = (Vec3){0, 0, 0};
    unbound.grounded = true;
    native_game_update_controls(&unbound, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(unbound.checkpoint_course_face.cell_index == 0 &&
              unbound.checkpoint.x < 4.0f,
          "an unbound safe cell retains ordinary checkpoint promotion");

    native_game_init(&immutable, &overlay_course_level);
    native_game_start(&immutable);
    immutable.countdown_time = 0;
    place_on_overlay_cell(&immutable);
    native_game_update_controls(&immutable, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(fabsf(immutable.marble_position.z - 1.72f) < 0.001f &&
              fabsf(immutable.marble_velocity.z) < 0.001f,
          "a NULL/unset runtime uses immutable course geometry");

    native_game_init(&token_mismatch, &overlay_course_level);
    native_game_start(&token_mismatch);
    token_mismatch.countdown_time = 0;
    CHECK(bind_overlay_course(&token_mismatch),
          "token-mismatch test begins with a valid runtime");
    token_mismatch.course_dynamic.previous_words[0] = 0;
    token_mismatch.course_dynamic.words[0] = 1;
    token_mismatch.course_dynamic.sidecar_identity ^= UINT64_C(1);
    place_on_overlay_cell(&token_mismatch);
    native_game_update_controls(&token_mismatch, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(fabsf(token_mismatch.marble_position.z -
                    immutable.marble_position.z) < 0.0001f &&
              fabsf(token_mismatch.marble_velocity.z -
                    immutable.marble_velocity.z) < 0.0001f,
          "a runtime identity-token mismatch is immutable-identical");

    native_game_init(&asset_mismatch, &overlay_course_level);
    native_game_start(&asset_mismatch);
    asset_mismatch.countdown_time = 0;
    CHECK(bind_overlay_course(&asset_mismatch),
          "asset-mismatch test begins with a valid runtime");
    asset_mismatch.course_dynamic.previous_words[0] = 0;
    asset_mismatch.course_dynamic.words[0] = 1;
    mismatched_asset = overlay_course_asset;
    mismatched_asset.content_hash ^= UINT64_C(1);
    mismatched_level = overlay_course_level;
    mismatched_level.course = &mismatched_asset;
    asset_mismatch.level = &mismatched_level;
    place_on_overlay_cell(&asset_mismatch);
    native_game_update_controls(&asset_mismatch, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(fabsf(asset_mismatch.marble_position.z -
                    immutable.marble_position.z) < 0.0001f &&
              fabsf(asset_mismatch.marble_velocity.z -
                    immutable.marble_velocity.z) < 0.0001f,
          "a sidecar/asset hash mismatch is immutable-identical");

    native_game_init(&unbound_respawn, &overlay_course_level);
    native_game_start(&unbound_respawn);
    unbound_respawn.countdown_time = 0;
    CHECK(bind_overlay_course(&unbound_respawn),
          "unbound respawn test binds the sidecar");
    unbound_respawn.course_dynamic.previous_words[0] = 2;
    unbound_respawn.course_dynamic.words[0] = 2;
    unbound_respawn.marble_position = (Vec3){1.0f, 2.0f, -20.0f};
    unbound_respawn.previous_marble_position =
        unbound_respawn.marble_position;
    unbound_respawn.grounded = false;
    unbound_respawn.fall_time = 1.11f;
    native_game_update_controls(&unbound_respawn, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(fabsf(unbound_respawn.checkpoint.z - 0.72f) < 0.001f &&
              fabsf(unbound_respawn.marble_position.z - 0.72f) < 0.001f,
          "an unbound checkpoint keeps legacy respawn Z behavior");

    native_game_init(&mismatch_respawn, &overlay_course_level);
    native_game_start(&mismatch_respawn);
    mismatch_respawn.countdown_time = 0;
    CHECK(bind_overlay_course(&mismatch_respawn),
          "mismatch respawn test begins with a valid runtime");
    mismatch_respawn.course_dynamic.previous_words[0] = 2;
    mismatch_respawn.course_dynamic.words[0] = 2;
    mismatch_respawn.checkpoint = (Vec3){5.0f, 2.0f, 1.72f};
    mismatch_respawn.checkpoint_course_face =
        (NativeFaceRef){30, 1, NATIVE_COURSE_FACE_TOP, 1};
    mismatch_respawn.level = &mismatched_level;
    mismatch_respawn.marble_position = (Vec3){5.0f, 2.0f, -20.0f};
    mismatch_respawn.previous_marble_position =
        mismatch_respawn.marble_position;
    mismatch_respawn.grounded = false;
    mismatch_respawn.fall_time = 1.11f;
    native_game_update_controls(&mismatch_respawn, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(fabsf(mismatch_respawn.checkpoint.z - 1.72f) < 0.001f &&
              fabsf(mismatch_respawn.marble_position.z - 1.72f) < 0.001f,
          "a mismatched sidecar keeps legacy respawn Z behavior");

    native_game_init(&barrier_dynamic, &overlay_course_level);
    native_game_start(&barrier_dynamic);
    barrier_dynamic.countdown_time = 0;
    CHECK(bind_overlay_course(&barrier_dynamic),
          "barrier test binds the exact synthetic sidecar");
    barrier_dynamic.course_dynamic.previous_words[0] = 3;
    barrier_dynamic.course_dynamic.words[0] = 3;
    barrier_dynamic.marble_position = (Vec3){8.2f, 2.0f, 1.8f};
    barrier_dynamic.previous_marble_position =
        barrier_dynamic.marble_position;
    barrier_dynamic.marble_velocity = (Vec3){-1.0f, 0, 0};
    barrier_dynamic.grounded = false;
    barrier_dynamic.fall_time = 0.1f;

    native_game_init(&barrier_immutable, &overlay_course_level);
    native_game_start(&barrier_immutable);
    barrier_immutable.countdown_time = 0;
    barrier_immutable.marble_position = barrier_dynamic.marble_position;
    barrier_immutable.previous_marble_position =
        barrier_immutable.marble_position;
    barrier_immutable.marble_velocity = barrier_dynamic.marble_velocity;
    barrier_immutable.grounded = false;
    barrier_immutable.fall_time = 0.1f;

    native_game_init(&barrier_mismatch, &overlay_course_level);
    native_game_start(&barrier_mismatch);
    barrier_mismatch.countdown_time = 0;
    CHECK(bind_overlay_course(&barrier_mismatch),
          "barrier mismatch test begins with a valid runtime");
    barrier_mismatch.course_dynamic.previous_words[0] = 3;
    barrier_mismatch.course_dynamic.words[0] = 3;
    barrier_mismatch.level = &mismatched_level;
    barrier_mismatch.marble_position = barrier_dynamic.marble_position;
    barrier_mismatch.previous_marble_position =
        barrier_mismatch.marble_position;
    barrier_mismatch.marble_velocity = barrier_dynamic.marble_velocity;
    barrier_mismatch.grounded = false;
    barrier_mismatch.fall_time = 0.1f;

    arcade_level = overlay_course_level;
    arcade_level.arcade_physics_enabled = true;
    native_game_init(&barrier_arcade, &arcade_level);
    native_game_start(&barrier_arcade);
    barrier_arcade.countdown_time = 0;
    CHECK(bind_overlay_course(&barrier_arcade),
          "arcade barrier test binds the exact synthetic sidecar");
    barrier_arcade.course_dynamic.previous_words[0] = 3;
    barrier_arcade.course_dynamic.words[0] = 3;
    barrier_arcade.marble_position = barrier_dynamic.marble_position;
    barrier_arcade.previous_marble_position =
        barrier_arcade.marble_position;
    barrier_arcade.marble_velocity = barrier_dynamic.marble_velocity;
    barrier_arcade.arcade_planar_body.position_x = (int32_t)llround(
        barrier_arcade.marble_position.x * 4.0 *
        (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT));
    barrier_arcade.arcade_planar_body.position_y = (int32_t)llround(
        barrier_arcade.marble_position.y * 4.0 *
        (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT));
    barrier_arcade.arcade_planar_body.velocity_x = (int32_t)llround(
        -1.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT) /
        (0.25 * 30.0));
    barrier_arcade.arcade_planar_body.velocity_y = 0;
    barrier_arcade.grounded = false;
    barrier_arcade.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    barrier_arcade.arcade_vertical_airborne = true;
    barrier_arcade.fall_time = 0.1f;

    native_game_update_controls(&barrier_dynamic, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    native_game_update_controls(&barrier_immutable, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    native_game_update_controls(&barrier_mismatch, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    for (unsigned tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&barrier_arcade, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(barrier_dynamic.marble_position.x > 8.65f &&
              barrier_dynamic.marble_velocity.x > -0.2f &&
              barrier_immutable.marble_position.x < 8.3f &&
              barrier_immutable.marble_velocity.x < -0.9f,
          "sphere barriers consume current overlay wall geometry (x %.3f/%.3f, vx %.3f/%.3f)",
          barrier_dynamic.marble_position.x,
          barrier_immutable.marble_position.x,
          barrier_dynamic.marble_velocity.x,
          barrier_immutable.marble_velocity.x);
    CHECK(barrier_arcade.marble_velocity.x > 0.9f &&
              barrier_arcade.arcade_planar_body.velocity_x > 0,
          "arcade gameplay reflects the fixed-point body from dynamic walls "
          "(vx %.3f body %d)",
          barrier_arcade.marble_velocity.x,
          barrier_arcade.arcade_planar_body.velocity_x);
    CHECK(fabsf(barrier_mismatch.marble_position.x -
                    barrier_immutable.marble_position.x) < 0.0001f &&
              fabsf(barrier_mismatch.marble_velocity.x -
                    barrier_immutable.marble_velocity.x) < 0.0001f,
          "mismatched barrier geometry is immutable-identical");
}

static void sync_test_arcade_pose(NativeGame *game, float x, float y,
                                  float contact_z, bool grounded)
{
    double pos_scale = 4.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT);
    double z_scale = 32.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_Z_SHIFT);
    int32_t x_q19 = (int32_t)llround((double)x * pos_scale);
    int32_t y_q19 = (int32_t)llround((double)y * pos_scale);
    int32_t z_q16 = (int32_t)(INT64_C(0x40000000) +
                              llround((double)contact_z * z_scale));

    game->marble_position = (Vec3){x, y, contact_z + game->marble_radius};
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->arcade_planar_body = (ArcadePlanarBody){x_q19, y_q19, 0, 0};
    game->arcade_vertical_body = (ArcadeVerticalBody){z_q16, 0};
    game->arcade_grounded_z_q16 = z_q16;
    game->arcade_body_start_x_q19 = x_q19;
    game->arcade_body_start_y_q19 = y_q19;
    game->arcade_body_start_z_q16 = z_q16;
    game->arcade_body_time = 0.0f;
    game->grounded = grounded;
    game->arcade_support_state =
        grounded ? ARCADE_SUPPORT_GROUNDED : ARCADE_SUPPORT_AIRBORNE;
    game->arcade_vertical_airborne = !grounded;
}

static void test_all_six_arcade_levels_load_and_advance(void)
{
    NativeGame game;
    size_t i;

    puts("all six arcade levels load and advance");
    CHECK(native_level_count() == 6, "six arcade races are registered");
    for (i = 0; i < 6; ++i) {
        const NativeLevel *lvl = native_level_by_index(i);
        CHECK(lvl != NULL && lvl->course != NULL &&
                  lvl->arcade_physics_enabled && lvl->has_arcade_race &&
                  lvl->arcade_race == (uint8_t)i &&
                  lvl->arcade_region != NULL && lvl->arcade_respawn != NULL,
              "race %zu exposes ROM-free course, region, and respawn metadata",
              i);
        if (lvl == NULL) continue;
        native_game_init(&game, lvl);
        native_game_start(&game);
        CHECK(game.grounded && game.mode == GAME_PLAYING,
              "race %zu starts grounded and active", i);
    }

    native_game_init(&game, native_level_by_index(0));
    native_game_start(&game);
    for (i = 0; i + 1 < 6; ++i) {
        game.mode = GAME_FINISHED;
        CHECK(native_game_advance_level(&game, native_level_by_index(i + 1)) &&
                  game.time_carried > 0.0f && game.grounded &&
                  game.level->arcade_race == (uint8_t)(i + 1),
              "advancing from race %zu to %zu carries remaining time", i, i + 1);
    }
}

static void test_arcade_region_midair_finish(void)
{
    NativeGame game;
    unsigned step;

    puts("arcade region mid-air finish");
    native_game_init(&game, native_level_by_index(1));
    native_game_start(&game);
    game.countdown_time = 0.0f;
    native_arcade_progress_place(&game.arcade_progress, 12);
    sync_test_arcade_pose(&game, 27.875f, 26.875f, -7.80f, false);
    game.arcade_planar_body.velocity_y = INT32_C(0x30000);

    for (step = 0; step < 60 && !game.arcade_region_finished; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 1.0f, 0});
    }
    CHECK(game.arcade_region_finished && game.mode == GAME_FINISHED,
          "crossing Beginner finish region while airborne triggers finish");
}

static void test_arcade_table_respawn_preserves_dynamic_state(void)
{
    NativeGame game;
    uint64_t epoch_before;
    unsigned step;

    puts("arcade table respawn preserves dynamic state");
    native_game_init(&game, native_level_by_index(0));
    native_game_start(&game);
    game.countdown_time = 0.0f;
    for (step = 0; step < 120; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    epoch_before = game.course_dynamic.geometry_epoch;
    CHECK(epoch_before > 0,
          "Practice start hatch advances dynamic geometry epoch");

    sync_test_arcade_pose(&game, 12.375f, 10.375f, -0.50f, true);
    CHECK(native_arcade_progress_save_if_safe(
              &game.arcade_progress, 0, 0, game.arcade_planar_body.position_x,
              game.arcade_planar_body.position_y,
              game.arcade_vertical_body.position_z),
          "downstream safe cell saves progress");

    sync_test_arcade_pose(&game, 1.375f, 1.375f, -0.50f, false);
    game.arcade_vertical_body.position_z =
        game.arcade_grounded_z_q16 - INT32_C(0x900000);
    game.fall_time = 1.2f;
    for (step = 0; step < 8 && game.falls == 0; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.falls == 1 &&
              game.course_dynamic.geometry_epoch >= epoch_before,
          "fall respawn increments falls and preserves live dynamic epoch");
}

static void test_beginner_tube_teleport_hold_and_actors(void)
{
    NativeGame game;
    NativeArcadeActorEvents events = {0};
    bool saw_hold = false;
    bool released = false;
    unsigned step;

    puts("beginner tube teleport hold and actors");
    native_game_init(&game, native_level_by_index(1));
    native_game_start(&game);
    game.countdown_time = 0.0f;
    for (int8_t s = 0; s < 35; ++s) {
        native_arcade_dispatch_slots_transition(&game.arcade_dispatch_slots,
                                                s, (int8_t)(s + 1));
        native_arcade_dispatch_slots_publish_pending(
            &game.arcade_dispatch_slots);
        native_arcade_actors_stream(&game.arcade_actors, s, (int8_t)(s + 1),
                                    &events);
    }
    sync_test_arcade_pose(&game, 21.625f, 21.625f, -6.50f, true);

    for (step = 0; step < 120; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        if (game.arcade_player_state == NATIVE_ARCADE_DISPATCH_STATE_HOLD &&
            game.marble_hidden) {
            saw_hold = true;
        } else if (saw_hold && !game.marble_hidden &&
                   game.arcade_player_state == 0) {
            released = true;
            break;
        }
    }
    CHECK(saw_hold,
          "entering Beginner THROAT_B triggers HOLD state with hidden marble");
    CHECK(released && game.shatter_time == 0.0f &&
              fabsf(game.marble_position.x - 20.875f) < 0.75f &&
              fabsf(game.marble_position.y - 23.125f) < 1.00f,
          "18-body tube hold releases near THROAT_EXIT without shattering "
          "(pos %.3f, %.3f)",
          game.marble_position.x, game.marble_position.y);
}

static void test_silly_catapult_launches_to_upper_deck(void)
{
    NativeGame game;
    float peak_z;
    unsigned step;

    puts("silly catapult launches to upper deck");
    native_game_init(&game, native_level_by_index(4));
    native_game_start(&game);
    game.countdown_time = 0.0f;
    sync_test_arcade_pose(&game, 22.125f, 22.375f, -4.375f, true);
    peak_z = game.marble_position.z;

    for (step = 0; step < 120; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        if (game.marble_position.z > peak_z) {
            peak_z = game.marble_position.z;
        }
    }
    CHECK(peak_z > -2.30f && game.shatter_time == 0.0f &&
              game.marble_position.z > -2.50f,
          "catapult pit launches marble onto upper deck cleanly (peak %.3f, end %.3f)",
          peak_z, game.marble_position.z);
}

static void test_intermediate_warp_tube_transports_to_lower_bridges(void)
{
    NativeGame game;
    bool saw_hold = false;
    bool released = false;
    unsigned step;

    puts("intermediate warp tube transports to lower bridges");
    native_game_init(&game, native_level_by_index(2));
    native_game_start(&game);
    game.countdown_time = 0.0f;
    sync_test_arcade_pose(&game, 18.875f, 20.000f, -2.000f, true);

    for (step = 0; step < 120; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        if (game.arcade_intermediate_warp_hold > 0 && game.marble_hidden) {
            saw_hold = true;
        } else if (saw_hold && game.arcade_intermediate_warp_hold == 0 &&
                   !game.marble_hidden) {
            released = true;
            break;
        }
    }
    CHECK(saw_hold,
          "entering Intermediate lower warp intake engages 18-body hold");
    CHECK(released && game.falls == 0 && game.shatter_time == 0.0f &&
              game.arcade_progress.live_layer == 9u &&
              fabsf(game.marble_position.x - 20.625f) < 0.25f &&
              fabsf(game.marble_position.y - 19.375f) < 0.75f &&
              fabsf((game.marble_position.z - game.marble_radius) + 7.375f) <
                  0.10f &&
              game.marble_velocity.y > 0.5f,
          "18-body warp hold releases onto lower bridge exit without shatter "
          "(pos %.3f, %.3f, %.3f vy %.3f layer %u)",
          game.marble_position.x, game.marble_position.y,
          game.marble_position.z, game.marble_velocity.y,
          (unsigned)game.arcade_progress.live_layer);

    native_game_init(&game, native_level_by_index(2));
    native_game_start(&game);
    game.countdown_time = 0.0f;
    sync_test_arcade_pose(&game, 18.875f, 18.375f, -2.000f, true);
    for (int step = 0; step < 4; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.arcade_intermediate_warp_hold == 18 && game.marble_hidden &&
              game.shatter_time == 0.0f,
          "upper warp intake engages 18-body hold cleanly");

    native_game_init(&game, native_level_by_index(2));
    native_game_start(&game);
    game.countdown_time = 0.0f;
    sync_test_arcade_pose(&game, 19.250f, 18.375f, -2.300f, false);
    for (int step = 0; step < 4; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.arcade_intermediate_warp_hold == 18 && game.marble_hidden &&
              game.shatter_time == 0.0f && !game.arcade_stun.active,
          "recessed funnel pocket drop warps without shatter or dizzy stun");
}

static void test_respawn_stays_near_fall_without_screen_jumps(void)
{
    static const struct {
        size_t level_index;
        float x;
        float y;
        uint8_t layer;
        const char *label;
    } cases[] = {
        {1, 10.375f, 9.625f, 2, "Beginner mid-course plateau"},
        {2, 6.375f, 4.875f, 1, "Intermediate upper bridge approach"},
        {3, 22.125f, 21.375f, 3, "Aerial ridge approach"},
        {4, 23.875f, 22.625f, 2, "Silly reverse runway"},
    };
    size_t i;

    puts("respawn stays near fall without screen jumps");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        NativeGame game;
        const NativeLevel *lvl = native_level_by_index(cases[i].level_index);
        float hz = 0.0f;
        float fall_x, fall_y, fall_z, dx, dy, dz;
        unsigned step;

        CHECK(lvl != NULL &&
                  native_level_height(lvl, cases[i].x, cases[i].y, &hz, NULL),
              "%s height sample resolves", cases[i].label);
        if (lvl == NULL) continue;

        native_game_init(&game, lvl);
        native_game_start(&game);
        game.countdown_time = 0.0f;
        native_arcade_progress_place(&game.arcade_progress, cases[i].layer);
        sync_test_arcade_pose(&game, cases[i].x, cases[i].y, hz, true);
        game.checkpoint = game.marble_position;
        game.checkpoint_course_face = native_course_invalid_face_ref();
        game.local_respawn_candidate = game.marble_position;
        game.local_respawn_candidate_face = native_course_invalid_face_ref();
        game.local_respawn_previous = game.marble_position;
        game.local_respawn_previous_face = native_course_invalid_face_ref();
        for (step = 0; step < 8; ++step) {
            native_game_update_controls(&game, 1.0f / 120.0f,
                                        (NativeControls){0, 0, 0});
        }
        CHECK(game.grounded, "%s settles grounded cleanly", cases[i].label);

        fall_x = cases[i].x;
        fall_y = cases[i].y;
        fall_z = hz;

        {
            int32_t saved_grounded_z = game.arcade_grounded_z_q16;
            sync_test_arcade_pose(&game, 1.375f, 1.375f, fall_z - 6.0f, false);
            game.arcade_grounded_z_q16 = saved_grounded_z;
            game.arcade_vertical_body.position_z =
                saved_grounded_z - INT32_C(0x900000);
            game.fall_time = 1.2f;
        }
        for (step = 0; step < 8 && game.falls == 0; ++step) {
            native_game_update_controls(&game, 1.0f / 120.0f,
                                        (NativeControls){0, 0, 0});
        }
        dx = game.marble_position.x - fall_x;
        dy = game.marble_position.y - fall_y;
        dz = (game.marble_position.z - game.marble_radius) - fall_z;
        CHECK(game.falls == 1 && hypotf(dx, dy) <= 2.00f && fabsf(dz) <= 1.75f,
              "%s respawns locally without screen jump "
              "(falls=%u dxy=%.2f dz=%.2f)",
              cases[i].label, game.falls, hypotf(dx, dy), dz);
    }
}

static void test_silly_reverse_slope_and_arcade_fixes(void)
{
    static const CourseSurface slope_surfaces[1] = {
        {
            .x0 = -10.0f,
            .y0 = -10.0f,
            .x1 = 10.0f,
            .y1 = 10.0f,
            .z = 0.0f,
            .slope_x = 0.25f,
            .slope_y = 0.0f,
            .material = SURFACE_STONE,
            .color = {180, 180, 200},
        },
    };
    NativeLevel normal_lvl = {
        .name = "SLOPE NORMAL",
        .surfaces = slope_surfaces,
        .surface_count = 1,
        .spawn = {0.0f, 0.0f, 0.5f},
        .goal = {8.0f, 0.0f, 2.0f},
        .goal_radius = 1.0f,
        .time_limit = 60.0f,
        .marble_radius = 0.155f,
        .arcade_physics_enabled = true,
        .has_arcade_race = true,
        .arcade_race = 1u,
    };
    NativeLevel silly_lvl = normal_lvl;
    NativeGame normal_game;
    NativeGame silly_game;
    unsigned step;

    puts("Silly Race reversed slope, popup arcade sync, and bonus score");
    silly_lvl.arcade_race = 4u;
    native_game_init(&normal_game, &normal_lvl);
    native_game_init(&silly_game, &silly_lvl);
    native_game_start(&normal_game);
    native_game_start(&silly_game);
    normal_game.countdown_time = 0.0f;
    silly_game.countdown_time = 0.0f;

    for (step = 0; step < 32; ++step) {
        native_game_update_controls(&normal_game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        native_game_update_controls(&silly_game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(normal_game.marble_velocity.x < -0.1f &&
              silly_game.marble_velocity.x > 0.1f,
          "Silly Race accelerates uphill while normal races accelerate downhill "
          "(normal=%.3f silly=%.3f)",
          normal_game.marble_velocity.x, silly_game.marble_velocity.x);

    {
        static const NativeHazardSpec popup_spec[1] = {{
            .type = HAZARD_POPUP_BUMPER,
            .home = {0.5f, 0.0f, -1.0f},
            .surface_index = 0,
            .radius = 0.25f,
            .path_end = {0.5f, 0.0f, 0.25f},
            .hold_duration = 0.05f,
            .windup_duration = 0.05f,
            .flight_duration = 0.50f,
            .recover_duration = 0.10f,
            .impulse = 10.0f,
        }};
        static const CourseSurface flat_surface[1] = {{
            .x0 = -10.0f,
            .y0 = -10.0f,
            .x1 = 10.0f,
            .y1 = 10.0f,
            .z = 0.0f,
            .material = SURFACE_STONE,
        }};
        NativeLevel popup_lvl = normal_lvl;
        NativeGame popup_game;
        uint64_t h0;
        uint64_t h1;
        popup_lvl.surfaces = flat_surface;
        popup_lvl.hazards = popup_spec;
        popup_lvl.hazard_count = 1;
        native_game_init(&popup_game, &popup_lvl);
        native_game_start(&popup_game);
        popup_game.countdown_time = 0.0f;
        sync_test_arcade_pose(&popup_game, 0.20f, 0.0f, 0.0f, true);
        popup_game.hazards[0].phase = HAZARD_MOVING;
        popup_game.hazards[0].phase_time = 0.0f;
        popup_game.hazards[0].position = popup_spec[0].path_end;
        for (step = 0; step < 8; ++step) {
            native_game_update_controls(&popup_game, 1.0f / 120.0f,
                                        (NativeControls){0, 0, 0});
        }
        CHECK(popup_game.arcade_planar_body.velocity_x < 0 &&
                  popup_game.marble_velocity.x < -0.5f,
              "pop-up bumper impulse syncs into arcade planar velocity");
        h0 = native_game_state_hash(&popup_game);
        popup_game.arcade_bonus_score += 1000u;
        h1 = native_game_state_hash(&popup_game);
        CHECK(h0 != h1 && popup_game.arcade_bonus_score == 1000u,
              "arcade bonus score participates in arcade race state hash");
        native_game_start(&popup_game);
        CHECK(popup_game.arcade_bonus_score == 0u,
              "arcade bonus score resets on level start");
    }
}

int main(void)
{
    (void)0;
    test_arcade_screen_controls();
    test_arcade_planar_adapter();
    test_arcade_raw_zero_body_restore();
    test_finish_rollthrough();
    test_landing_threshold();
    test_arcade_vertical_adapter();
    test_arcade_legacy_actor_contract();
    test_shatter_lifecycle();
    test_marble_rolls_off_edges();
    test_ramp_flight_is_not_a_fall();
    test_dizzy_control_and_decay();
    test_steelie_state_and_chase();
    test_steelie_collision_and_determinism();
    test_steelie_course_and_lifecycle();
    test_render_and_restart();
    test_level_marble_radius();
    test_time_carry();
    test_marble_muncher();
    test_acid_ooze();
    test_popup_bumper();
    test_wave_ramp();
    test_course_v1_gameplay_support();
    test_render_view_course_overlay_contract();
    test_course_dynamic_overlay_consumers();
    test_all_six_arcade_levels_load_and_advance();
    test_arcade_region_midair_finish();
    test_arcade_table_respawn_preserves_dynamic_state();
    test_beginner_tube_teleport_hold_and_actors();
    test_silly_catapult_launches_to_upper_deck();
    test_intermediate_warp_tube_transports_to_lower_bridges();
    test_respawn_stays_near_fall_without_screen_jumps();
    test_silly_reverse_slope_and_arcade_fixes();
    if (failures != 0) {
        fprintf(stderr, "%d native game test(s) failed\n", failures);
        return 1;
    }
    puts("native game tests passed");
    return 0;
}
