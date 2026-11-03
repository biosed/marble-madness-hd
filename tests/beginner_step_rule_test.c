/*
 * The arcade terrain step rule against the real preview courses and marble.
 *
 * Expected numbers come from ROM 0x1C676, 0x1B5C2 and 0x160F6 and were corroborated body by body
 * in live MAME, input only. Replaying the logged runs through this C rule compared, for Beginner,
 * 271,786 bodies with 15,331 reflections and, for Practice, 55,771 bodies with 4,047 reflections,
 * with no false positive and no false negative in either; bodies beside Beginner's moving terrain
 * or in the ROM's band-limit strip are excluded. The vectors below are samples of those bodies.
 * The 50 retained spans are test fixtures only: the rule reads effective cell corners and has no
 * per-edge data.
 */
#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "levels_arcade_preview.h"
#include "native_arcade_progress.h"
#include "native_game.h"
#include "screen_basis.h"
#include "support_capture_fixture.h"

static unsigned failures;

#define CHECK(condition, ...)                                             \
    do {                                                                  \
        if (condition) {                                                   \
            printf("  ok    ");                                           \
        } else {                                                           \
            printf("  FAIL  ");                                           \
            ++failures;                                                    \
        }                                                                  \
        printf(__VA_ARGS__);                                               \
        putchar('\n');                                                      \
    } while (0)

enum { Z0 = 0x4000, WEST = 0, NORTH = 1, EAST = 2, SOUTH = 3 };

static const float world_per_cell = 0.25f;
static const float world_per_raw = 1.0f / 32.0f;

/* ------------------------------------------------------------------ course access */

static void cell_words(const NativeCourseAsset *asset, int a, int b, int32_t corners[4])
{
    const NativeCoursePatch *patch = &asset->patches[0];
    int32_t sentinel = asset->extension->patch_extensions[0].zero_sentinel_delta_q;
    corners[0] = corners[1] = corners[2] = corners[3] = 0;
    if (a < 0 || b < 0 || a >= (int)patch->columns || b >= (int)patch->rows) return;
    for (int corner = 0; corner < 4; ++corner) {
        int32_t delta = asset->extension->cell_corner_deltas_q32
            [patch->corner_height_offset +
             ((size_t)b * patch->columns + (size_t)a) * 4 + (size_t)corner];
        if (delta != sentinel) corners[corner] = Z0 + delta / 8;
    }
}

/* The floor word a grounded marble was snapped to, as 0x1CC62 computes it. */
static int32_t floor_word(const NativeCourseAsset *asset, int a, int b, int fa, int fb)
{
    int32_t c[4];
    int32_t ga, gb;
    int64_t value;
    cell_words(asset, a, b, c);
    if (fb >= fa) {
        ga = c[3] - c[2];
        gb = c[2] - c[0];
    } else {
        ga = c[1] - c[0];
        gb = c[3] - c[1];
    }
    value = (int64_t)c[0] * 65536 + (int64_t)(ga * fa + gb * fb) * 8192;
    return (int32_t)floor((double)value / 65536.0);
}

/* A slow grounded marble in cell (a,b) testing one side at one eighth along it. */
static void steady_eval(const NativeCourseAsset *asset, int side, int a, int b, int eighth,
                        NativeCourseTerrainStepEval *eval)
{
    int fa = side == WEST ? 3 : side == EAST ? 5 : eighth;
    int fb = side == SOUTH ? 3 : side == NORTH ? 5 : eighth;
    int prev_fa = (side == WEST || side == EAST) ? 4 : fa;
    int prev_fb = (side == NORTH || side == SOUTH) ? 4 : fb;
    native_course_terrain_step_eval(asset, NULL, a * 8 + fa, b * 8 + fb, a * 8 + prev_fa,
                                    b * 8 + prev_fb, floor_word(asset, a, b, prev_fa, prev_fb),
                                    eval);
}

static int side_rule(int side, const NativeCourseTerrainStepEval *eval)
{
    if (side == WEST) return eval->x_rule > 0;
    if (side == EAST) return eval->x_rule < 0;
    if (side == SOUTH) return eval->y_rule > 0;
    return eval->y_rule < 0;
}

/* ------------------------------------------------------------------ thresholds and eighths */

static void check_eighths(const NativeCourseAsset *asset, const char *name, int side, int a, int b,
                          const int expected[8])
{
    bool heights = true;
    bool rule = true;
    for (int e = 0; e < 8; ++e) {
        NativeCourseTerrainStepEval eval;
        steady_eval(asset, side, a, b, e, &eval);
        if (eval.edge_height[side] != expected[e]) {
            heights = false;
            printf("    %s eighth %d: height %d, expected %d\n", name, e, eval.edge_height[side],
                   expected[e]);
        }
        if (side_rule(side, &eval) != (expected[e] >= 4)) rule = false;
    }
    CHECK(heights && rule, "%s: edge heights by eighth, and it fires only at 4 or more", name);
}

static void test_eighth_tables(const NativeCourseAsset *asset)
{
    static const int x65[8] = {8, 8, 6, 6, 4, 4, 2, 2};
    static const int rising[8] = {0, 1, 1, 2, 2, 3, 3, 4};
    static const int falling[8] = {4, 4, 3, 3, 2, 2, 1, 1};
    static const int y37_46[8] = {0, 0, -1, -1, -2, -2, -3, -3};
    static const int y81_79[8] = {2, 2, 3, 3, 3, 3, 4, 4};
    static const int y81_80[8] = {4, 4, 5, 5, 5, 5, 6, 6};
    static const int deck16[8] = {16, 16, 16, 16, 16, 16, 16, 16};

    puts("Endpoint eighths, from the ROM's rounding and far-corner quirk");
    check_eighths(asset, "x=65 row 68", WEST, 65, 68, x65);
    check_eighths(asset, "x=62 row 65", WEST, 62, 65, rising);
    check_eighths(asset, "x=68 row 58", WEST, 68, 58, rising);
    check_eighths(asset, "x=71 row 68", WEST, 71, 68, falling);
    check_eighths(asset, "x=37 row 46", WEST, 37, 46, falling);
    check_eighths(asset, "y=37 cell 45 (far corner)", SOUTH, 45, 37, falling);
    check_eighths(asset, "y=37 cell 46 (far corner)", SOUTH, 46, 37, y37_46);
    check_eighths(asset, "y=34 cell 23", SOUTH, 23, 34, rising);
    check_eighths(asset, "y=81 cell 79, riser at most 2 raw", SOUTH, 79, 81, y81_79);
    check_eighths(asset, "y=81 cell 80", SOUTH, 80, 81, y81_80);
    check_eighths(asset, "y=81 cell 81", SOUTH, 81, 81, y37_46);
    check_eighths(asset, "y=72 cell 63", NORTH, 63, 71, deck16);
}

static void test_threshold_and_midpoint(const NativeCourseAsset *asset)
{
    /* Flat cells with a flat higher neighbour on each side, so only Z and eighth change. */
    static const struct {
        const char *name;
        int side, a, b, fire_a, fire_b, mid_a, mid_b, top_raw;
    } cases[] = {
        {"West, x=37 row 41", WEST, 37, 41, 3, 2, 4, 2, -98},
        {"South, y=37 cell 42", SOUTH, 42, 37, 2, 3, 2, 4, -106},
        {"East, x=41 row 53", EAST, 40, 53, 5, 2, 4, 2, -112},
        {"North, y=52 cell 42", NORTH, 42, 51, 2, 5, 2, 4, -112},
    };
    puts("Strict h<=3 miss, h>=4 reflect, and the strict half-cell midpoint");
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        NativeCourseTerrainStepEval eval;
        int32_t a8 = cases[i].a * 8;
        int32_t b8 = cases[i].b * 8;
        int32_t px = a8 + cases[i].mid_a;
        int32_t py = b8 + cases[i].mid_b;
        int32_t top;

        native_course_terrain_step_eval(asset, NULL, a8 + cases[i].fire_a, b8 + cases[i].fire_b,
                                        px, py, Z0, &eval);
        top = Z0 + eval.edge_height[cases[i].side];

        native_course_terrain_step_eval(asset, NULL, a8 + cases[i].fire_a, b8 + cases[i].fire_b,
                                        px, py, top - 4, &eval);
        CHECK(eval.edge_height[cases[i].side] == 4 && side_rule(cases[i].side, &eval),
              "%s: h=4 reflects", cases[i].name);
        native_course_terrain_step_eval(asset, NULL, a8 + cases[i].fire_a, b8 + cases[i].fire_b,
                                        px, py, top - 3, &eval);
        CHECK(eval.edge_height[cases[i].side] == 3 && !side_rule(cases[i].side, &eval),
              "%s: h=3 misses", cases[i].name);
        native_course_terrain_step_eval(asset, NULL, a8 + cases[i].mid_a, b8 + cases[i].mid_b, px,
                                        py, top - 40, &eval);
        CHECK(!side_rule(cases[i].side, &eval), "%s: eighth 4 never fires, even at h=40",
              cases[i].name);
        native_course_terrain_step_eval(asset, NULL, a8 + cases[i].fire_a, b8 + cases[i].fire_b,
                                        px, py, top + 2, &eval);
        CHECK(eval.edge_height[cases[i].side] == -2 && !side_rule(cases[i].side, &eval),
              "%s: Z above the edge passes over it", cases[i].name);
    }
}

static void test_below_wall(const NativeCourseAsset *asset)
{
    /* Live stops in a void slot: heights 26..125 raw below the deck. There is no lower limit. */
    static const struct {
        const char *name;
        int x_word, y_word, z_raw, side, height;
    } cases[] = {
        {"North, (48,57)", 48 * 8 + 4, 57 * 8 + 5, -146, NORTH, 26},
        {"North, (48,57), lower", 48 * 8 + 4, 57 * 8 + 5, -245, NORTH, 125},
        {"South, (48,56)", 48 * 8 + 4, 56 * 8 + 3, -195, SOUTH, 75},
        {"East, (58,47)", 58 * 8 + 6, 47 * 8 + 3, -134, EAST, 14},
        {"East, (58,46)", 58 * 8 + 5, 46 * 8 + 4, -245, EAST, 125},
        {"West, (56,47)", 56 * 8 + 3, 47 * 8 + 3, -165, WEST, 45},
        {"West, (56,47), lower", 56 * 8 + 3, 47 * 8 + 3, -235, WEST, 115},
    };
    puts("A marble below the deck, over a void, cannot pass under it");
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        NativeCourseTerrainStepEval eval;
        native_course_terrain_step_eval(asset, NULL, cases[i].x_word, cases[i].y_word,
                                        cases[i].x_word, cases[i].y_word, Z0 + cases[i].z_raw,
                                        &eval);
        CHECK(eval.edge_height[cases[i].side] == cases[i].height &&
                  side_rule(cases[i].side, &eval),
              "%s: h=%d stops", cases[i].name, cases[i].height);
    }
}

static void test_crossing_rule(const NativeCourseAsset *asset)
{
    NativeCourseTerrainStepEval eval;
    puts("The rule that stops a marble entering a higher cell");
    native_course_terrain_step_eval(asset, NULL, 49 * 8 + 4, 58 * 8 + 1, 49 * 8 + 4, 57 * 8 + 6,
                                    Z0 - 124, &eval);
    CHECK(eval.edge_flag[SOUTH] == 4 && eval.edge_height[SOUTH] == 4 && eval.y_rule == -1,
          "South: live jump onto the (49,58) stone at h=4 bounces");
    native_course_terrain_step_eval(asset, NULL, 49 * 8 + 4, 58 * 8 + 1, 49 * 8 + 4, 57 * 8 + 6,
                                    Z0 - 123, &eval);
    CHECK(eval.edge_height[SOUTH] == 3 && eval.y_rule == 0, "South: the same entry at h=3 passes");
    native_course_terrain_step_eval(asset, NULL, 59 * 8, 46 * 8 + 4, 58 * 8 + 7, 46 * 8 + 4,
                                    Z0 - 128, &eval);
    CHECK(eval.edge_flag[WEST] == 4 && eval.edge_height[WEST] == 8 && eval.x_rule == -1,
          "West: live flight into (59,46) at h=8 bounces");
    native_course_terrain_step_eval(asset, NULL, 46 * 8 + 3, 36 * 8 + 7, 46 * 8 + 3, 37 * 8,
                                    Z0 - 120, &eval);
    CHECK(eval.edge_flag[NORTH] == 4 && eval.edge_height[NORTH] == 4 && eval.y_rule == 1,
          "North: stepping up at y=37 cell 46 bounces on entry (flag 4 reads the far corner)");
    native_course_terrain_step_eval(asset, NULL, 36 * 8 + 7, 40 * 8 + 4, 37 * 8, 40 * 8 + 4,
                                    Z0 - 120, &eval);
    CHECK(eval.edge_flag[EAST] == 4 && eval.x_rule == 1, "East: stepping up at x=37 row 40 bounces");
    native_course_terrain_step_eval(asset, NULL, 36 * 8 + 7, 46 * 8 + 4, 37 * 8, 46 * 8 + 4,
                                    Z0 - 120, &eval);
    CHECK(eval.x_rule == 0, "x=37 row 46 eighth 4 stays open on entry, the mirror of y=37");
}

static void test_one_sided(const NativeCourseAsset *asset)
{
    NativeCourseTerrainStepEval eval;
    puts("One-sided high-to-low travel");
    /* In the high cell beside the edge, then just over it, at deck height. */
    native_course_terrain_step_eval(asset, NULL, 64 * 8 + 6, 63 * 8 + 4, 64 * 8 + 5, 63 * 8 + 4,
                                    Z0 - 120, &eval);
    CHECK(eval.x_rule == 0 && eval.y_rule == 0, "x=65 high side: nothing fires approaching the edge");
    native_course_terrain_step_eval(asset, NULL, 65 * 8, 63 * 8 + 4, 64 * 8 + 7, 63 * 8 + 4,
                                    Z0 - 120, &eval);
    CHECK(eval.edge_flag[WEST] >= 1 && eval.edge_flag[WEST] <= 2 && eval.edge_height[WEST] == 0 &&
              eval.x_rule == 0,
          "x=65 high side: crossing over at deck height has h=0 and is free");
    native_course_terrain_step_eval(asset, NULL, 65 * 8 + 1, 60 * 8 + 4, 65 * 8 + 2, 60 * 8 + 4,
                                    Z0 - 164, &eval);
    CHECK(eval.x_rule == 1, "x=65 low side: the rule forces vx>=0");
    {
        const NativeCourseAsset *course = asset;
        NativeCourseVec3 position = {65.3f / 4.0f, 60.5f / 4.0f, -164.0f / 32.0f + 0.155f};
        NativeCourseVec3 velocity = {0.5f, 0.25f, 0.0f};
        NativeCourseVec3 start = position;
        CHECK(!native_course_resolve_sphere_barriers_with_overlay(course, NULL, &position,
                                                                  &velocity, 0.155f) &&
                  position.x == start.x && velocity.x == 0.5f,
              "a marble already leaving the wall is untouched");
    }
}

/* ------------------------------------------------------------------ lip */

static NativeCourseCornerOverlayResult overlay_raise(const void *context, uint32_t patch_id,
                                                     uint32_t cell_index, uint8_t corner,
                                                     int32_t *delta_q);

typedef struct RaiseOverlay {
    const NativeCourseAsset *asset;
    int a0, a1, b0, b1;
    int raise_raw;
    bool unresolved;
} RaiseOverlay;

static NativeCourseCornerOverlayResult overlay_raise(const void *context, uint32_t patch_id,
                                                     uint32_t cell_index, uint8_t corner,
                                                     int32_t *delta_q)
{
    const RaiseOverlay *raise = context;
    const NativeCoursePatch *patch = &raise->asset->patches[0];
    int a = (int)(cell_index % patch->columns);
    int b = (int)(cell_index / patch->columns);
    (void)patch_id;
    if (a < raise->a0 || a > raise->a1 || b < raise->b0 || b > raise->b1) {
        return NATIVE_COURSE_CORNER_UNBOUND;
    }
    if (raise->unresolved) return NATIVE_COURSE_CORNER_UNRESOLVED;
    *delta_q = raise->asset->extension->cell_corner_deltas_q32
                   [patch->corner_height_offset + (size_t)cell_index * 4 + corner] +
               raise->raise_raw * 8;
    return NATIVE_COURSE_CORNER_VALUE;
}

static void test_lip(const NativeCourseAsset *asset)
{
    NativeCourseTerrainStepEval eval;
    int32_t z = floor_word(asset, 65, 68, 4, 6);
    static const int expected_z[4] = {-135, -135, -136, -137};

    puts("Lip: bits, the opposite-side arrival exclusion, and the Z hold");
    CHECK(z == Z0 - 137, "x=65 row 68 eighth 6 sits at the -137 floor word");
    for (int fa = 0; fa < 4; ++fa) {
        native_course_terrain_step_eval(asset, NULL, 65 * 8 + fa, 68 * 8 + 6, 65 * 8 + 4,
                                        68 * 8 + 6, z, &eval);
        CHECK(eval.lip_bits == 1 && eval.lip_z_word == Z0 + expected_z[fa],
              "West lip %d eighths from the edge holds Z at %d", fa, expected_z[fa]);
    }
    native_course_terrain_step_eval(asset, NULL, 65 * 8 + 4, 68 * 8 + 6, 65 * 8 + 5, 68 * 8 + 6, z,
                                    &eval);
    CHECK(eval.lip_bits == 0, "no lip at the midpoint");
    native_course_terrain_step_eval(asset, NULL, 65 * 8 + 3, 68 * 8 + 6, 66 * 8, 68 * 8 + 6, z,
                                    &eval);
    CHECK(eval.lip_bits == 0, "West lip is excluded when arriving from the opposite (East) side");
    native_course_terrain_step_eval(asset, NULL, 65 * 8 + 1, 68 * 8 + 6, 64 * 8 + 7, 68 * 8 + 6, z,
                                    &eval);
    CHECK(eval.lip_bits == 1, "West lip stands when arriving from the West, off the high side");

    native_course_terrain_step_eval(asset, NULL, 23 * 8 + 2, 34 * 8 + 3, 23 * 8 + 2, 35 * 8,
                                    floor_word(asset, 23, 34, 2, 4), &eval);
    CHECK(eval.lip_bits == 0, "South lip is excluded when arriving from the opposite (North) side");
    native_course_terrain_step_eval(asset, NULL, 23 * 8 + 2, 34 * 8 + 3, 23 * 8 + 2, 33 * 8 + 7,
                                    floor_word(asset, 23, 34, 2, 4), &eval);
    CHECK(eval.lip_bits == 8, "South lip stands when arriving from the South");

    /* North and East need a small step, which the frozen course lacks: raise cells 2-3 raw. */
    {
        RaiseOverlay raise = {asset, 61, 64, 56, 56, 3, false};
        NativeCourseCornerOverlay overlay = {&raise, overlay_raise, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 5, 62 * 8 + 4,
                                        55 * 8 + 4, Z0 - 120, &eval);
        CHECK(eval.edge_flag[NORTH] == 2 && eval.edge_height[NORTH] == 3 && eval.lip_bits == 2 &&
                  eval.lip_z_word == Z0 - 118,
              "North lip 2 eighths from a 3-raw edge holds Z at -118");
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 5, 62 * 8 + 4,
                                        54 * 8 + 7, Z0 - 120, &eval);
        CHECK(eval.lip_bits == 0, "North lip is excluded when arriving from the opposite (South) side");
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 5, 62 * 8 + 4,
                                        56 * 8, Z0 - 120, &eval);
        CHECK(eval.lip_bits == 2, "North lip stands when arriving from the North");
    }
    {
        RaiseOverlay raise = {asset, 61, 61, 62, 62, 2, false};
        NativeCourseCornerOverlay overlay = {&raise, overlay_raise, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 60 * 8 + 6, 62 * 8 + 4, 60 * 8 + 4,
                                        62 * 8 + 4, Z0 - 120, &eval);
        CHECK(eval.edge_height[EAST] == 2 && eval.lip_bits == 4 && eval.lip_z_word == Z0 - 118 - 0,
              "East lip 1 eighth from a 2-raw edge holds Z at -118");
        native_course_terrain_step_eval(asset, &overlay, 60 * 8 + 6, 62 * 8 + 4, 59 * 8 + 7,
                                        62 * 8 + 4, Z0 - 120, &eval);
        CHECK(eval.lip_bits == 0, "East lip is excluded when arriving from the opposite (West) side");
        native_course_terrain_step_eval(asset, &overlay, 60 * 8 + 6, 62 * 8 + 4, 61 * 8,
                                        62 * 8 + 4, Z0 - 120, &eval);
        CHECK(eval.lip_bits == 4, "East lip stands when arriving from the East");
    }

    /* Support: the lip lifts a real floor and never lowers it. */
    {
        NativeCourseSupportQuery query = {
            .x = 65.2 * world_per_cell, .y = 68.8 * world_per_cell, .probe_z = -137.0 * world_per_raw,
            .max_above = 0.275, .max_below = 40.0, .preferred_skin = 0.335,
            .preferred = native_course_invalid_face_ref(), .forbidden_type_flags = 0,
        };
        NativeCourseTopSample top;
        CHECK(native_course_find_support_with_overlay(asset, NULL, &query, &top) &&
                  fabs(top.height - (-135.0 / 32.0)) < 1e-9,
              "support on the x=65 lip is the held height");
        query.x = 65.7 * world_per_cell;
        CHECK(native_course_find_support_with_overlay(asset, NULL, &query, &top) &&
                  top.height < -136.5 / 32.0,
              "past the midpoint support is the plain floor again");
        query.x = 66.2 * world_per_cell;
        query.y = 60.2 * world_per_cell;
        query.probe_z = -164.0 * world_per_raw;
        CHECK(native_course_find_support_with_overlay(asset, NULL, &query, &top) &&
                  fabs(top.height - (-164.0 / 32.0)) < 1e-9,
              "a floor with no eligible edge is unchanged");
    }
}

/* ------------------------------------------------------------------ corner */

static void test_corner(const NativeCourseAsset *asset)
{
    NativeCourseTerrainStepEval eval;
    puts("Corner rule");
    native_course_terrain_step_eval(asset, NULL, 13 * 8 + 6, 16 * 8 + 5, 13 * 8 + 6, 16 * 8 + 4,
                                    Z0 - 7, &eval);
    CHECK((eval.corner_bits & 0x02) != 0 && eval.corner_height[1] == 5 && eval.x_rule == -1 &&
              eval.y_rule == -1,
          "(13,16) is stopped by the frame corner at (14,17), H5=5, with no cardinal step");
    native_course_terrain_step_eval(asset, NULL, 13 * 8 + 4, 16 * 8 + 5, 13 * 8 + 4, 16 * 8 + 4,
                                    Z0 - 7, &eval);
    CHECK(eval.x_rule == 0 && eval.y_rule == 0, "the corner needs both half cells: fa=4 is free");
}

/* ------------------------------------------------------------------ live vectors */

typedef struct StepVector {
    int x_word, y_word, previous_x_word, previous_y_word, z_word;
    int vx_sign, vy_sign;
    int reflect_x, reflect_y;
} StepVector;

static const StepVector beginner_live_vectors[] = {
    {203, 229, 204, 228, 16353, -1, 1, 1, 0},
    {196, 197, 196, 196, 16361, 1, 1, 0, 1},
    {349, 413, 348, 412, 16264, 1, 1, 0, 1},
    {246, 275, 246, 276, 16317, 1, -1, 0, 1},
    {523, 496, 524, 496, 16220, -1, 1, 1, 0},
    {643, 651, 643, 652, 16176, 0, -1, 0, 1},
    {499, 573, 500, 572, 16248, -1, 1, 1, 1},
    {246, 275, 246, 276, 16317, 1, -1, 0, 1},
    {499, 573, 500, 572, 16248, -1, 1, 1, 1},
    {361, 299, 361, 300, 16264, 0, -1, 0, 1},
    {499, 573, 500, 572, 16248, -1, 1, 1, 1},
    {424, 363, 424, 364, 16264, -1, -1, 0, 1},
    {246, 275, 246, 276, 16317, -1, -1, 0, 1},
    {159, 197, 159, 196, 16361, -1, 1, 0, 1},
    {203, 228, 204, 227, 16353, -1, 1, 1, 0},
    {547, 480, 548, 480, 16212, -1, -1, 1, 0},
    {326, 413, 325, 412, 16264, 1, 1, 1, 1},
    {499, 532, 500, 532, 16258, -1, -1, 1, 0},
    {326, 413, 325, 412, 16264, 1, 1, 1, 1},
    {245, 275, 245, 276, 16317, -1, -1, 0, 1},
    {203, 228, 204, 226, 16353, -1, 1, 1, 0},
    {203, 229, 204, 228, 16353, -1, 1, 1, 0},
    {195, 197, 195, 196, 16361, 1, 1, 0, 1},
    {203, 224, 204, 223, 16354, -1, 1, 1, 0},
    {225, 275, 224, 276, 16328, 1, -1, 0, 1},
    {499, 573, 500, 572, 16248, -1, 1, 1, 1},
    {275, 275, 275, 276, 16304, 1, -1, 0, 1},
    {202, 197, 201, 196, 16361, 1, 1, 0, 1},
    {571, 548, 571, 547, 16176, -1, 1, 0, 0},
    {568, 548, 568, 548, 16178, -1, -1, 0, 0},
    {496, 526, 496, 526, 16263, -1, 1, 0, 0},
    {523, 550, 523, 550, 16246, -1, 1, 0, 0},
    {634, 650, 634, 650, 16177, 0, -1, 0, 0},
    {388, 450, 388, 450, 16262, -1, -1, 0, 0},
    {190, 272, 190, 273, 16348, 1, -1, 0, 0},
    {544, 466, 545, 466, 16220, -1, 1, 0, 0},
    {296, 370, 296, 370, 16267, -1, -1, 0, 0},
    {364, 298, 364, 298, 16265, 1, -1, 0, 0},
    {547, 470, 548, 470, 16217, -1, -1, 0, 0},
    {547, 470, 547, 470, 16217, -1, -1, 0, 0},
};
static const StepVector practice_live_vectors[] = {
    {243, 248, 244, 248, 16348, -1, 0, 1, 0},
    {243, 252, 244, 252, 16348, -1, -1, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {260, 243, 260, 244, 16348, 0, -1, 0, 1},
    {243, 248, 244, 248, 16348, -1, 0, 1, 0},
    {243, 248, 244, 248, 16348, -1, 0, 1, 0},
    {243, 249, 244, 249, 16348, -1, -1, 1, 0},
    {261, 243, 261, 244, 16348, -1, -1, 0, 1},
    {243, 248, 244, 248, 16348, -1, -1, 1, 0},
    {260, 243, 260, 244, 16348, 0, -1, 0, 1},
    {243, 249, 244, 249, 16348, -1, -1, 1, 0},
    {323, 253, 324, 251, 16262, -1, 1, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {260, 243, 260, 244, 16348, 0, -1, 0, 1},
    {243, 248, 244, 248, 16348, -1, -1, 1, 0},
    {243, 248, 244, 248, 16348, -1, 0, 1, 0},
    {243, 255, 244, 255, 16348, -1, -1, 1, 0},
    {243, 248, 244, 248, 16348, -1, 0, 1, 0},
    {260, 243, 260, 244, 16348, 0, -1, 0, 1},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {260, 243, 260, 244, 16348, 0, -1, 0, 1},
    {243, 251, 244, 251, 16348, -1, -1, 1, 0},
    {243, 275, 244, 275, 16349, -1, 0, 1, 0},
    {322, 293, 321, 292, 16348, 1, 1, 0, 0},
    {321, 295, 320, 295, 16347, 1, 1, 0, 0},
    {325, 295, 324, 295, 16348, 1, 1, 0, 0},
    {322, 295, 321, 295, 16348, 1, 1, 0, 0},
    {324, 295, 323, 295, 16348, 1, 1, 0, 0},
    {323, 294, 322, 293, 16348, 1, 1, 0, 0},
    {323, 295, 323, 294, 16347, 1, 1, 0, 0},
    {320, 295, 319, 294, 16348, 1, 1, 0, 0},
    {323, 295, 322, 295, 16347, 1, 1, 0, 0},
    {322, 294, 321, 293, 16347, 1, 1, 0, 0},
    {324, 295, 323, 295, 16348, 1, 1, 0, 0},
    {321, 293, 320, 292, 16348, 1, 1, 0, 0},
};

static void count_vectors(const NativeCourseAsset *asset, const StepVector *vectors, size_t count,
                          int *false_positive, int *false_negative, int *reflects)
{
    *false_positive = *false_negative = *reflects = 0;
    for (size_t i = 0; i < count; ++i) {
        const StepVector *v = &vectors[i];
        NativeCourseTerrainStepEval eval;
        bool px, py;
        native_course_terrain_step_eval(asset, NULL, v->x_word, v->y_word, v->previous_x_word,
                                        v->previous_y_word, v->z_word, &eval);
        px = (eval.x_rule > 0 && v->vx_sign < 0) || (eval.x_rule < 0 && v->vx_sign > 0);
        py = (eval.y_rule > 0 && v->vy_sign < 0) || (eval.y_rule < 0 && v->vy_sign > 0);
        *reflects += v->reflect_x + v->reflect_y;
        *false_positive += (px && !v->reflect_x) + (py && !v->reflect_y);
        *false_negative += (!px && v->reflect_x) + (!py && v->reflect_y);
    }
}

static void test_live_vectors(const NativeCourseAsset *beginner, const NativeCourseAsset *practice)
{
    int fp, fn, reflects;
    puts("Fixed states taken from live MAME bodies");
    count_vectors(beginner, beginner_live_vectors,
                  sizeof(beginner_live_vectors) / sizeof(beginner_live_vectors[0]), &fp, &fn,
                  &reflects);
    CHECK(fp == 0 && fn == 0 && reflects >= 28, "Beginner: %d reflects, %d false positive, %d false negative",
          reflects, fp, fn);
    count_vectors(practice, practice_live_vectors,
                  sizeof(practice_live_vectors) / sizeof(practice_live_vectors[0]), &fp, &fn,
                  &reflects);
    CHECK(fp == 0 && fn == 0 && reflects >= 28, "Practice: %d reflects, %d false positive, %d false negative",
          reflects, fp, fn);
}

/* ------------------------------------------------------------------ coverage */

typedef enum Verdict { VERDICT_PASS, VERDICT_HALF, VERDICT_CROSS } Verdict;

/*
 * A slow steady approach at one eighth along an edge: 0.05 cell per body from 0.95 cell out, with
 * Z on the floor it last stood on or held by the lip. It ends half a cell past the line, so a
 * further edge cannot be mistaken for this one.
 */
static Verdict approach_verdict(const NativeCourseAsset *asset, char axis, int line, int cell,
                                bool from_plus, int eighth)
{
    const int32_t speed = 26214; /* 0.4 word in 16.16. */
    int64_t normal = (int64_t)(line * 8) * 65536 + (from_plus ? 498073 : -498073);
    int tangent = cell * 8 + eighth;
    int word = (int)(normal >> 16);
    int start_cell = word >> 3;
    int32_t z = axis == 'x' ? floor_word(asset, word >> 3, cell, word & 7, eighth)
                            : floor_word(asset, cell, word >> 3, eighth, word & 7);
    for (;;) {
        int previous = word;
        int x_word, y_word, rule;
        int32_t floor_here;
        NativeCourseTerrainStepEval eval;
        normal += from_plus ? -speed : speed;
        word = (int)(normal >> 16);
        if ((from_plus ? line * 8 - word : word - (line * 8 - 1)) > 4) return VERDICT_PASS;
        x_word = axis == 'x' ? word : tangent;
        y_word = axis == 'x' ? tangent : word;
        native_course_terrain_step_eval(asset, NULL, x_word, y_word,
                                        axis == 'x' ? previous : tangent,
                                        axis == 'x' ? tangent : previous, z, &eval);
        rule = axis == 'x' ? eval.x_rule : eval.y_rule;
        if ((rule > 0 && from_plus) || (rule < 0 && !from_plus)) {
            return (word >> 3) == start_cell ? VERDICT_HALF : VERDICT_CROSS;
        }
        floor_here = floor_word(asset, x_word >> 3, y_word >> 3, x_word & 7, y_word & 7);
        z = eval.lip_bits != 0 && eval.lip_z_word > floor_here ? eval.lip_z_word : floor_here;
    }
}

static void test_coverage(const NativeCourseAsset *asset)
{
    const NativeCoursePatch *patch = &asset->patches[0];
    uint64_t hash = UINT64_C(14695981039346656037);
    int edges = 0, blocked = 0, partial = 0, open = 0, high_side_stops = 0;
    /* The 50 retained spans of the earlier table are fixtures for these 5 runs. */
    static const struct { char axis; int line, first, end; } runs[] = {
        {'x', 62, 65, 72}, {'x', 65, 54, 69}, {'x', 68, 58, 72}, {'x', 71, 62, 69}, {'y', 72, 62, 65},
    };
    static const struct { char axis; int line, cell; const char *verdict; } tips[] = {
        {'x', 62, 65, "ppppppph"}, {'x', 65, 68, "hhhhhhpp"}, {'x', 68, 58, "ppppppph"},
        {'x', 71, 68, "hhpppppp"},
        /* Previously missed edges with tips. */
        {'x', 37, 46, "hhpppppp"}, {'y', 34, 23, "ppppppph"}, {'y', 37, 45, "hhcccccc"},
        {'y', 37, 46, "cccccccc"}, {'y', 81, 79, "pppppphh"}, {'y', 81, 81, "cccccccc"},
    };
    /* Previously missed edges with none: wholly blocked, one sample from each run shape. */
    static const struct { char axis; int line, cell; } missed[] = {
        {'y', 17, 16}, {'y', 17, 26}, {'x', 14, 18}, {'x', 20, 19}, {'x', 24, 18}, {'x', 30, 19},
        {'y', 21, 16}, {'y', 21, 26}, {'y', 25, 12}, {'y', 25, 22}, {'y', 25, 32}, {'x', 15, 26},
        {'x', 19, 26}, {'x', 25, 26}, {'x', 29, 26}, {'y', 29, 12}, {'y', 29, 22}, {'y', 29, 32},
        {'y', 34, 28}, {'x', 37, 41}, {'y', 37, 41}, {'x', 41, 53}, {'x', 45, 54}, {'y', 52, 42},
        {'x', 43, 44}, {'x', 47, 45}, {'y', 43, 44}, {'y', 47, 45}, {'x', 52, 42}, {'y', 41, 53},
        {'y', 81, 80}, {'y', 75, 64}, {'y', 79, 64}, {'x', 10, 26}, {'y', 18, 16}, {'y', 26, 11},
    };
    bool retained_ok = true;
    int retained_edges = 0;
    int retained_spans = 0;
    bool tips_ok = true;
    bool missed_ok = true;

    puts("Coverage over the whole frozen Beginner course");
    for (int pass = 0; pass < 2; ++pass) {
        char axis = pass == 0 ? 'x' : 'y';
        int line_max = pass == 0 ? (int)patch->columns : (int)patch->rows;
        int cell_max = pass == 0 ? (int)patch->rows : (int)patch->columns;
        for (int line = 1; line < line_max; ++line) {
            for (int cell = 0; cell < cell_max; ++cell) {
                int32_t minus[4], plus[4];
                int32_t m0, m1, p0, p1;
                bool low_plus;
                char verdict[9] = {0};
                int passes = 0;
                if (axis == 'x') {
                    cell_words(asset, line - 1, cell, minus);
                    cell_words(asset, line, cell, plus);
                    m0 = minus[1]; m1 = minus[3]; p0 = plus[0]; p1 = plus[2];
                } else {
                    cell_words(asset, cell, line - 1, minus);
                    cell_words(asset, cell, line, plus);
                    m0 = minus[2]; m1 = minus[3]; p0 = plus[0]; p1 = plus[1];
                }
                if (!minus[0] || !minus[1] || !minus[2] || !minus[3] ||
                    !plus[0] || !plus[1] || !plus[2] || !plus[3] ||
                    (m0 == p0 && m1 == p1)) {
                    continue;
                }
                ++edges;
                low_plus = p0 + p1 < m0 + m1;
                for (int e = 0; e < 8; ++e) {
                    Verdict v = approach_verdict(asset, axis, line, cell, low_plus, e);
                    verdict[e] = v == VERDICT_PASS ? 'p' : v == VERDICT_HALF ? 'h' : 'c';
                    if (v == VERDICT_PASS) ++passes;
                    if (approach_verdict(asset, axis, line, cell, !low_plus, e) != VERDICT_PASS) {
                        ++high_side_stops;
                    }
                }
                if (passes == 0) ++blocked;
                else if (passes == 8) ++open;
                else ++partial;
                {
                    char text[40];
                    int length = snprintf(text, sizeof text, "%c%d,%d:%s\n", axis, line, cell,
                                          verdict);
                    for (int i = 0; i < length; ++i) {
                        hash ^= (uint8_t)text[i];
                        hash *= UINT64_C(1099511628211);
                    }
                }
                for (size_t i = 0; i < sizeof(tips) / sizeof(tips[0]); ++i) {
                    if (tips[i].axis == axis && tips[i].line == line && tips[i].cell == cell &&
                        strcmp(tips[i].verdict, verdict) != 0) {
                        tips_ok = false;
                        printf("    tip %c=%d cell %d: %s, expected %s\n", axis, line, cell, verdict,
                               tips[i].verdict);
                    }
                }
                for (size_t i = 0; i < sizeof(missed) / sizeof(missed[0]); ++i) {
                    if (missed[i].axis == axis && missed[i].line == line &&
                        missed[i].cell == cell && strcmp(verdict, "hhhhhhhh") != 0) {
                        missed_ok = false;
                        printf("    missed %c=%d cell %d: %s\n", axis, line, cell, verdict);
                    }
                }
                for (size_t i = 0; i < sizeof(runs) / sizeof(runs[0]); ++i) {
                    if (runs[i].axis == axis && runs[i].line == line &&
                        cell >= runs[i].first && cell < runs[i].end) {
                        ++retained_edges;
                        retained_spans += passes == 0 ? 1 : 2;
                        if (passes != 0) {
                            bool tip = false;
                            for (size_t t = 0; t < 4; ++t) {
                                if (tips[t].axis == axis && tips[t].line == line &&
                                    tips[t].cell == cell) {
                                    tip = true;
                                }
                            }
                            if (!tip) retained_ok = false;
                        }
                    }
                }
            }
        }
    }
    CHECK(edges == 277, "%d step edges with a floor on both sides", edges);
    CHECK(blocked == 270 && partial == 7 && open == 0,
          "low side: %d blocked, %d part passable, %d open", blocked, partial, open);
    CHECK(high_side_stops == 0, "high side: %d of 2216 approaches stopped", high_side_stops);
    CHECK(retained_edges == 46 && retained_spans == 50 && retained_ok,
          "the retained table: %d edges, %d spans, all reproduced", retained_edges, retained_spans);
    CHECK(tips_ok, "tip verdicts by eighth");
    CHECK(missed_ok, "%zu previously missed edges are blocked on every eighth",
          sizeof(missed) / sizeof(missed[0]));
    CHECK(hash == UINT64_C(0x5EA5A0940C44E91B),
          "verdict table for all 277 edges pinned (FNV-1a %016llx)", (unsigned long long)hash);
}

static void test_contract(const NativeLevel *beginner, const NativeLevel *practice)
{
    NativeCourseAsset off = *beginner->course;
    NativeCourseVec3 position = {65.49f / 4.0f, 60.5f / 4.0f, -164.0f / 32.0f + 0.155f};
    NativeCourseVec3 velocity = {-1.2f, 0.25f, 0.0f};
    NativeCourseSupportQuery query = {
        .x = 65.2 * world_per_cell, .y = 68.8 * world_per_cell, .probe_z = -137.0 * world_per_raw,
        .max_above = 0.275, .max_below = 40.0, .preferred_skin = 0.335,
        .preferred = native_course_invalid_face_ref(), .forbidden_type_flags = 0,
    };
    NativeCourseTopSample top;

    puts("Where the rule is enabled");
    CHECK((beginner->course->required_features & NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) != 0,
          "Beginner requires the arcade terrain step feature");
    CHECK((practice->course->required_features & NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) == 0,
          "Practice does not: it keeps its proven riser and proxy path");
    CHECK((beginner->course->required_features & NATIVE_COURSE_FEATURE_TERRAIN_RISERS) == 0,
          "Beginner keeps risers off");
    CHECK(!beginner->arcade_physics_enabled, "Beginner motion stays on the legacy path");
    CHECK(native_course_validate(beginner->course, NULL), "Beginner validates");
    CHECK(beginner->course->wall_count == 0, "no authored wall carries the rule");
    {
        NativeCourseAsset bad = *beginner->course;
        NativeCoursePatch patch = beginner->course->patches[0];
        NativeCourseValidationResult result;
        bad.required_features |= NATIVE_COURSE_FEATURE_TERRAIN_RISERS;
        bad.content_hash = native_course_content_hash(&bad);
        CHECK(!native_course_validate(&bad, &result) &&
                  result.code == NATIVE_COURSE_INVALID_FEATURES,
              "the rule cannot be combined with risers");
        bad = *beginner->course;
        patch.origin_x_q = 64;
        bad.patches = &patch;
        bad.content_hash = native_course_content_hash(&bad);
        CHECK(!native_course_validate(&bad, &result) &&
                  result.code == NATIVE_COURSE_INVALID_FEATURES,
              "the rule needs its patch at the arcade origin");
        bad = *practice->course;
        bad.required_features |= NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS;
        bad.content_hash = native_course_content_hash(&bad);
        CHECK(!native_course_validate(&bad, &result) &&
                  result.code == NATIVE_COURSE_INVALID_FEATURES,
              "Practice cannot enable the rule while it keeps risers");
    }

    /* The same corners with the bit clear: nothing in the barrier or the support remains. */
    off.required_features &=
        ~(uint32_t)NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS;
    CHECK(!native_course_resolve_sphere_barriers_with_overlay(&off, NULL, &position, &velocity,
                                                              0.155f) &&
              velocity.x == -1.2f,
          "with the feature clear, the barrier does not act");
    CHECK(native_course_find_support_with_overlay(&off, NULL, &query, &top) &&
              top.height < -136.5 / 32.0,
          "with the feature clear, the lip does not lift the floor");
}

/* ------------------------------------------------------------------ dynamic overlay */

static void test_overlay(const NativeCourseAsset *asset)
{
    NativeCourseTerrainStepEval eval;
    puts("Dynamic overlay: the rule reads effective corners, with no data change");
    native_course_terrain_step_eval(asset, NULL, 62 * 8 + 4, 55 * 8 + 5, 62 * 8 + 4, 55 * 8 + 4,
                                    Z0 - 120, &eval);
    CHECK(eval.edge_flag[NORTH] == 0 && eval.y_rule == 0, "frozen B0: y=56 is flush");
    {
        RaiseOverlay raise = {asset, 61, 64, 56, 56, 3, false};
        NativeCourseCornerOverlay overlay = {&raise, overlay_raise, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 5, 62 * 8 + 4,
                                        55 * 8 + 4, Z0 - 120, &eval);
        CHECK(eval.edge_height[NORTH] == 3 && eval.y_rule == 0 && eval.lip_bits == 2,
              "B1 shape, y=56 up 3 raw: a lip, no wall");
    }
    {
        RaiseOverlay raise = {asset, 61, 64, 56, 56, 5, false};
        NativeCourseCornerOverlay overlay = {&raise, overlay_raise, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 5, 62 * 8 + 4,
                                        55 * 8 + 4, Z0 - 120, &eval);
        CHECK(eval.edge_height[NORTH] == 5 && eval.y_rule == -1 && eval.lip_bits == 0,
              "B2 shape, y=56 up 5 raw: a wall (not in the frozen preview)");
        native_course_terrain_step_eval(asset, &overlay, 65 * 8 + 3, 56 * 8 + 4, 65 * 8 + 4,
                                        56 * 8 + 4, Z0 - 164, &eval);
        CHECK(eval.edge_height[WEST] == 49 && eval.x_rule == 1,
              "x=65 row 56 follows the raised top, 49 raw above the low floor");
    }
    {
        RaiseOverlay raise = {asset, 61, 64, 56, 56, 0, true};
        NativeCourseCornerOverlay overlay = {&raise, overlay_raise, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 5, 62 * 8 + 4,
                                        55 * 8 + 4, Z0 - 120, &eval);
        CHECK(eval.edge_flag[NORTH] != 0 && eval.y_rule == 0,
              "an unresolved corner has no floor, so it cannot wall anything off");
    }
}

/* ------------------------------------------------------------------ integrated barriers */

static void test_barrier_response(const NativeLevel *level)
{
    const NativeCourseAsset *course = level->course;
    const float radius = level->marble_radius;
    puts("Barrier response: axis restore, reversed speed, nothing else");
    {
        /* One 120 Hz tick inward, from outside the half cell into it. */
        NativeCourseVec3 position = {65.49f / 4.0f, 60.5f / 4.0f, -164.0f / 32.0f + radius};
        NativeCourseVec3 velocity = {-1.2f, 0.25f, -0.5f};
        NativeCourseBarrierResult result;
        float previous_x = position.x - velocity.x / 120.0f;
        float y = position.y;
        float z = position.z;
        CHECK(native_course_resolve_sphere_barriers_with_overlay_result(
                  course, NULL, &position, &velocity, radius, &result) &&
                  position.x == previous_x && velocity.x == 1.2f && position.y == y &&
                  velocity.y == 0.25f && position.z == z && velocity.z == -0.5f &&
                  result.terrain_step_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
                  result.terrain_step_position.x == previous_x,
              "legacy: X returns one tick and is the only reported terrain-step axis");
    }
    {
        NativeCourseVec3 previous = {65.7f / 4.0f, 60.5f / 4.0f, -164.0f / 32.0f + radius};
        NativeCourseVec3 position = {65.49f / 4.0f, 60.6f / 4.0f, -164.0f / 32.0f + radius};
        NativeCourseVec3 velocity = {-1.2f, 0.25f, 0.0f};
        float y = position.y;
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay(
                  course, NULL, &previous, &position, &velocity, radius) &&
                  position.x == previous.x && velocity.x == 1.2f && position.y == y,
              "arcade entry: X returns to the body start, Y stays");
    }
    {
        NativeCourseVec3 position = {48.5f / 4.0f, 56.45f / 4.0f, -195.0f / 32.0f + radius};
        NativeCourseVec3 velocity = {0.0f, -1.0f, -4.0f};
        CHECK(native_course_resolve_sphere_barriers_with_overlay(course, NULL, &position, &velocity,
                                                                 radius) &&
                  velocity.y == 1.0f,
              "75 raw below the deck, over a void, the marble still cannot pass under");
    }
    {
        NativeCourseVec3 position = {70.0f / 4.0f, 70.5f / 4.0f, -208.0f / 32.0f + radius};
        NativeCourseVec3 velocity = {-1.0f, 0.0f, 0.0f};
        NativeCourseBarrierResult result = {
            .terrain_step_axes = NATIVE_COURSE_BARRIER_AXIS_X |
                                 NATIVE_COURSE_BARRIER_AXIS_Y,
        };
        CHECK(!native_course_resolve_sphere_barriers_with_overlay_result(
                  course, NULL, &position, &velocity, radius, &result) &&
                  result.terrain_step_axes == 0,
              "away from any edge the barrier does nothing and reports no stopped axis");
    }
}

/* ------------------------------------------------------------------ the rolling marble */

static void place(NativeGame *game, const NativeLevel *level, float x_cells, float y_cells,
                  float floor_raw)
{
    native_game_init(game, level);
    native_game_start(game);
    for (int i = 0; i < 361; ++i) native_game_update(game, 1.0f / 120.0f, 0);
    game->marble_position.x = x_cells * world_per_cell;
    game->marble_position.y = y_cells * world_per_cell;
    game->marble_position.z = floor_raw * world_per_raw + level->marble_radius * 1.12f;
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->grounded = true;
    game->fall_time = 0;
}

static bool place_on_course(NativeGame *game, const NativeLevel *level,
                            float x_cells, float y_cells)
{
    int x_word = (int)floorf(x_cells * 8.0f);
    int y_word = (int)floorf(y_cells * 8.0f);
    double floor_height =
        (float)(floor_word(level->course, x_word >> 3, y_word >> 3,
                          x_word & 7, y_word & 7) - Z0) * world_per_raw;
    NativeCourseSupportQuery query = {
        .x = x_cells * world_per_cell,
        .y = y_cells * world_per_cell,
        .probe_z = floor_height,
        .max_above = 0.5,
        .max_below = 0.5,
        .preferred_skin = 0,
        .preferred = native_course_invalid_face_ref(),
        .forbidden_type_flags = 0,
    };
    NativeCourseTopSample top;
    if (!native_course_find_support(level->course, &query, &top)) return false;
    place(game, level, x_cells, y_cells,
          (float)(top.height / world_per_raw));
    game->marble_position.z =
        (float)top.height + level->marble_radius * 1.12f;
    game->previous_marble_position = game->marble_position;
    game->current_course_face = top.ref;
    return true;
}

static NativeControls push_and_hold(const NativeGame *game, bool x_wall, float push, float hold)
{
    float tangent = x_wall ? game->marble_position.y : game->marble_position.x;
    float tangent_v = x_wall ? game->marble_velocity.y : game->marble_velocity.x;
    float correct = fmaxf(-1.0f, fminf(1.0f, (hold - tangent) * 12.0f - tangent_v * 3.0f));
    NativeControls controls = {x_wall ? push : correct, x_wall ? correct : push, 0};
    return controls;
}

typedef struct Crossing {
    const char *name;
    bool x_wall;
    float line, start_x, start_y, floor_raw, push;
} Crossing;

static void test_rolling_marble(const NativeLevel *level)
{
    /* Driven at the wall from the low side for 2 s. Stand-off: W,S at least .5; E,N at least .375. */
    static const Crossing blocked[] = {
        {"x=62, y=70.5, West side", true, 62, 63.5f, 70.5f, -136.0f, -1.0f},
        {"x=65, y=66.5, West side", true, 65, 66.5f, 66.5f, -146.0f, -1.0f},
        {"x=68, y=70.5, West side", true, 68, 69.5f, 70.5f, -208.0f, -1.0f},
        {"x=71, y=64.5, West side", true, 71, 72.5f, 64.5f, -208.0f, -1.0f},
        {"y=72, x=63.5, North side", false, 72, 63.5f, 70.5f, -136.0f, 1.0f},
        {"y=17, x=16.5, North side", false, 17, 16.5f, 15.8f, -6.0f, 1.0f},
        {"x=14, y=18.5, East side", true, 14, 12.8f, 18.5f, -11.0f, 1.0f},
        {"x=37, y=41.5, West side", true, 37, 39.0f, 41.5f, -120.0f, -1.0f},
        {"y=37, x=42.5, South side", false, 37, 42.5f, 39.0f, -120.0f, -1.0f},
        {"x=41, y=53.5, East side", true, 41, 39.0f, 53.5f, -120.0f, 1.0f},
        {"y=52, x=42.5, North side", false, 52, 42.5f, 50.0f, -120.0f, 1.0f},
    };
    static const Crossing open_side[] = {
        {"x=62 from the deck", true, 62, 60.5f, 70.5f, -120.0f, 1.0f},
        {"x=65 from ramp one", true, 65, 63.5f, 66.5f, -126.0f, 1.0f},
        {"y=72 from the deck", false, 72, 63.5f, 73.5f, -120.0f, -1.0f},
        {"y=34 from the deck", false, 34, 28.5f, 32.5f, -36.0f, 1.0f},
        {"x=37 from the ramp", true, 37, 35.5f, 41.5f, -98.0f, 1.0f},
    };
    static const Crossing step_up[] = {
        {"x=65 tip at y=68.9", true, 65, 66.0f, 68.9f, -136.4f, -1.0f},
        {"x=62 tip at y=65.2", true, 62, 63.0f, 65.2f, -120.8f, -1.0f},
        {"x=71 tip at y=68.7", true, 71, 72.0f, 68.7f, -208.0f, -1.0f},
    };
    puts("The rolling marble");
    for (size_t i = 0; i < sizeof(blocked) / sizeof(blocked[0]); ++i) {
        const Crossing *c = &blocked[i];
        NativeGame game;
        float line = c->line * world_per_cell;
        float hold = (c->x_wall ? c->start_y : c->start_x) * world_per_cell;
        float closest = INFINITY;
        /* A terrain-step-stopped axis stays final through slope projection. */
        float bound = ((c->push > 0 ? 0.375f : 0.5f) - 0.01f) * world_per_cell;
        unsigned falls;
        place(&game, level, c->start_x, c->start_y, c->floor_raw);
        falls = game.falls;
        /* Twenty seconds also covers W/S/E beyond the old 15.5 s run-through. */
        for (int step = 0; step < 2400; ++step) {
            float at = c->x_wall ? game.marble_position.x : game.marble_position.y;
            native_game_update_controls(&game, 1.0f / 120.0f, push_and_hold(&game, c->x_wall, c->push, hold));
            at = c->x_wall ? game.marble_position.x : game.marble_position.y;
            closest = fminf(closest, c->push > 0 ? line - at : at - line);
        }
        CHECK(game.falls == falls && closest >= bound,
              "%s: holds the low side, closest %.3f cells", c->name, closest / world_per_cell);
    }
    for (size_t i = 0; i < sizeof(open_side) / sizeof(open_side[0]); ++i) {
        const Crossing *c = &open_side[i];
        NativeGame game;
        float line = c->line * world_per_cell;
        float hold = (c->x_wall ? c->start_y : c->start_x) * world_per_cell;
        bool crossed = false;
        place(&game, level, c->start_x, c->start_y, c->floor_raw);
        for (int step = 0; step < 240 && !crossed; ++step) {
            float at;
            native_game_update_controls(&game, 1.0f / 120.0f, push_and_hold(&game, c->x_wall, c->push, hold));
            at = c->x_wall ? game.marble_position.x : game.marble_position.y;
            crossed = c->push > 0 ? at > line + 0.04f : at < line - 0.04f;
        }
        CHECK(crossed, "%s: rolls off freely", c->name);
    }
    for (size_t i = 0; i < sizeof(step_up) / sizeof(step_up[0]); ++i) {
        const Crossing *c = &step_up[i];
        NativeGame game;
        float line = c->line * world_per_cell;
        float hold = c->start_y * world_per_cell;
        bool crossed = false;
        place(&game, level, c->start_x, c->start_y, c->floor_raw);
        for (int step = 0; step < 240 && !crossed; ++step) {
            native_game_update_controls(&game, 1.0f / 120.0f, push_and_hold(&game, true, c->push, hold));
            crossed = game.marble_position.x < line - 0.04f;
        }
        CHECK(crossed, "%s: passes the open tip", c->name);
    }
}

static void test_north_slope_long_hold(const NativeLevel *level)
{
    const NativeCourseAsset *asset = level->course;
    const NativeCoursePatch *patch = &asset->patches[0];
    const float bound = (0.375f - 0.01f) * world_per_cell;
    int sloped = 0;
    int flat = 0;
    int held = 0;
    bool held_all = true;

    puts("Long hold against every higher North edge");
    for (int line = 1; line < (int)patch->rows; ++line) {
        for (int cell = 0; cell < (int)patch->columns; ++cell) {
            int32_t minus[4], plus[4];
            int32_t low_slope;
            NativeGame game;
            float x_cells;
            float y_cells;
            float wall;
            float closest = INFINITY;
            unsigned falls;

            cell_words(asset, cell, line - 1, minus);
            cell_words(asset, cell, line, plus);
            if (!minus[0] || !minus[1] || !minus[2] || !minus[3] ||
                !plus[0] || !plus[1] || !plus[2] || !plus[3] ||
                (minus[2] == plus[0] && minus[3] == plus[1]) ||
                plus[0] + plus[1] <= minus[2] + minus[3]) {
                continue;
            }

            low_slope = minus[2] + minus[3] - minus[0] - minus[1];
            if (low_slope == 0) ++flat;
            else ++sloped;
            x_cells = (float)cell + 0.5f;
            y_cells = (float)line - 1.2f;
            wall = (float)line * world_per_cell;
            if (!place_on_course(&game, level, x_cells, y_cells)) {
                held_all = false;
                printf("    no support at North edge y=%d cell %d\n",
                       line, cell);
                continue;
            }
            falls = game.falls;
            for (int step = 0; step < 2400; ++step) {
                NativeControls controls = push_and_hold(
                    &game, false, 1.0f, x_cells * world_per_cell);
                native_game_update_controls(&game, 1.0f / 120.0f,
                                            controls);
                closest = fminf(closest, wall - game.marble_position.y);
            }
            if (game.falls != falls || closest < bound) {
                held_all = false;
                printf("    North edge y=%d cell %d slope=%d: falls %u->%u, closest %.3f cells\n",
                       line, cell, low_slope, falls, game.falls,
                       closest / world_per_cell);
            } else {
                ++held;
            }
        }
    }
    CHECK(sloped == 50 && flat == 16,
          "enumerates all %d sloped and %d flat North controls", sloped,
          flat);
    CHECK(held_all && held == 66,
          "%d of 66 hold for 20 s without creep, run-through, or a fall",
          held);
}

/* ------------------------------------------------------------------ lip arrival in production */

static NativeFaceRef top_face(const NativeCourseAsset *asset, int a, int b)
{
    NativeFaceRef ref = {
        asset->patches[0].id,
        (uint32_t)b * asset->patches[0].columns + (uint32_t)a,
        NATIVE_COURSE_FACE_TOP,
        0,
    };
    return ref;
}

/* Production support height in raw, at the middle of a position word. */
static double support_raw(const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
                          int x_word, int y_word, double probe_raw, NativeFaceRef preferred)
{
    NativeCourseSupportQuery query = {
        .x = (x_word + 0.5) / 32.0, .y = (y_word + 0.5) / 32.0, .probe_z = probe_raw / 32.0,
        .max_above = 0.275, .max_below = 40.0, .preferred_skin = 0.335,
        .preferred = preferred, .forbidden_type_flags = 0,
    };
    NativeCourseTopSample top;
    if (!native_course_find_support_with_overlay(asset, overlay, &query, &top)) return NAN;
    return top.height * 32.0;
}

typedef struct LipSide {
    const char *name;
    int x_word, y_word;
    double probe_raw, held_raw;
    int opposite_a, opposite_b;
    int neighbour_a, neighbour_b;
} LipSide;

static void check_lip_side(const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
                           const LipSide *side)
{
    NativeCourseAsset off = *asset;
    double plain, from_opposite, from_neighbour, same_cell, no_face;
    int a = side->x_word >> 3;
    int b = side->y_word >> 3;

    off.required_features &=
        ~(uint32_t)NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS;
    plain = support_raw(&off, overlay, side->x_word, side->y_word, side->probe_raw,
                        native_course_invalid_face_ref());
    from_opposite = support_raw(asset, overlay, side->x_word, side->y_word, side->probe_raw,
                                top_face(asset, side->opposite_a, side->opposite_b));
    from_neighbour = support_raw(asset, overlay, side->x_word, side->y_word, side->probe_raw,
                                 top_face(asset, side->neighbour_a, side->neighbour_b));
    same_cell = support_raw(asset, overlay, side->x_word, side->y_word, side->probe_raw,
                            top_face(asset, a, b));
    no_face = support_raw(asset, overlay, side->x_word, side->y_word, side->probe_raw,
                          native_course_invalid_face_ref());
    CHECK(from_opposite == plain && plain < side->held_raw - 0.5,
          "%s lip: arriving from the opposite side, support stays on the floor (%.3f, not %.3f)",
          side->name, from_opposite, side->held_raw);
    CHECK(fabs(from_neighbour - side->held_raw) < 1e-9,
          "%s lip: arriving off the high side, support holds at %.3f", side->name, from_neighbour);
    CHECK(fabs(same_cell - side->held_raw) < 1e-9 && fabs(no_face - side->held_raw) < 1e-9,
          "%s lip: from the same cell, or with no previous face, support holds", side->name);
}

/*
 * One real game tick from the given start to x=65.125, y=68.9, having last stood on cell from_a.
 * The edge is 2 raw above the floor there, well away from an eighth boundary in Y.
 */
static float west_lip_tick(const NativeLevel *level, float start_x, int from_a)
{
    NativeGame game;
    place(&game, level, start_x, 68.9f, -136.5f);
    game.marble_position.z = -136.5f * world_per_raw + level->marble_radius;
    game.previous_marble_position = game.marble_position;
    game.current_course_face = top_face(level->course, from_a, 68);
    game.marble_velocity.x = (65.125f - start_x) * world_per_cell * 120.0f;
    native_game_update(&game, 1.0f / 120.0f, 0);
    return game.marble_position.z;
}

static void test_lip_arrival(const NativeLevel *level)
{
    const NativeCourseAsset *asset = level->course;
    const LipSide west = {
        "West", 65 * 8 + 1, 68 * 8 + 6, floor_word(asset, 65, 68, 1, 6) - Z0, -135.0,
        66, 68, 64, 68,
    };
    const LipSide south = {
        "South", 23 * 8 + 6, 34 * 8 + 1, floor_word(asset, 23, 34, 6, 1) - Z0,
        floor_word(asset, 23, 34, 6, 1) - Z0 + 3.0, 23, 35, 23, 33,
    };
    const LipSide north = {"North", 62 * 8 + 4, 55 * 8 + 6, -120.0, -117.0, 62, 54, 62, 56};
    const LipSide east = {"East", 60 * 8 + 6, 62 * 8 + 4, -120.0, -118.0, 59, 62, 61, 62};
    RaiseOverlay raise_north = {asset, 61, 64, 56, 56, 3, false};
    RaiseOverlay raise_east = {asset, 61, 61, 62, 62, 2, false};
    NativeCourseCornerOverlay overlay_north = {
        &raise_north, overlay_raise, 1, 1, NULL,
    };
    NativeCourseCornerOverlay overlay_east = {
        &raise_east, overlay_raise, 1, 1, NULL,
    };

    puts("Lip arrival through the production support path, all four sides, both directions");
    check_lip_side(asset, NULL, &west);
    check_lip_side(asset, NULL, &south);
    check_lip_side(asset, &overlay_north, &north);
    check_lip_side(asset, &overlay_east, &east);
    {
        NativeFaceRef wild = top_face(asset, 66, 68);
        wild.cell_index = UINT32_MAX;
        CHECK(fabs(support_raw(asset, NULL, west.x_word, west.y_word, west.probe_raw, wild) -
                   west.held_raw) < 1e-9,
              "a face outside the patch says nothing about arrival");
        wild = top_face(asset, 66, 68);
        wild.patch_id += 1;
        CHECK(fabs(support_raw(asset, NULL, west.x_word, west.y_word, west.probe_raw, wild) -
                   west.held_raw) < 1e-9,
              "nor does a face on another patch");
    }
    /* A face left far behind by a flight says nothing either. */
    {
        /* In the air over the low side of y=34, one raw under the edge at -36. */
        const int x_word = 25 * 8 + 2;
        const int y_word = 34 * 8 + 1;
        const double probe = -37.0;
        double same = support_raw(asset, NULL, x_word, y_word, probe, top_face(asset, 25, 34));
        CHECK(fabs(same + 36.0) < 1e-9 &&
                  support_raw(asset, NULL, x_word, y_word, probe, top_face(asset, 22, 35)) == same,
              "a last contact three cells away does not suppress the South lip (%.3f raw)", same);
        CHECK(support_raw(asset, NULL, x_word, y_word, probe, top_face(asset, 25, 35)) < -45.0,
              "the cell directly north does");
    }
    /* The lip only lifts: here it would hold below the floor, so support keeps the floor. */
    {
        NativeCourseTerrainStepEval eval;
        int32_t z = floor_word(asset, 23, 34, 2, 3);
        double raw = support_raw(asset, NULL, 23 * 8 + 2, 34 * 8 + 3, z - Z0,
                                 top_face(asset, 23, 34));
        NativeCourseAsset off = *asset;
        off.required_features &=
            ~(uint32_t)NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS;
        native_course_terrain_step_eval(asset, NULL, 23 * 8 + 2, 34 * 8 + 3, 23 * 8 + 2, 34 * 8 + 3,
                                        z, &eval);
        CHECK(eval.lip_bits == 8 && eval.lip_z_word < z + 1 &&
                  raw == support_raw(&off, NULL, 23 * 8 + 2, 34 * 8 + 3, z - Z0,
                                     native_course_invalid_face_ref()),
              "a lip that would hold at or below the floor leaves support alone");
    }
    /* The same end state through native_game, which keeps the face it last stood on. */
    {
        float from_east = west_lip_tick(level, 66.0f, 66);
        float from_west = west_lip_tick(level, 64.875f, 64);
        float same_cell = west_lip_tick(level, 65.4f, 65);
        float radius_raw = level->marble_radius / world_per_raw;
        float east_raw = from_east / world_per_raw - radius_raw;
        float west_raw = from_west / world_per_raw - radius_raw;
        float same_raw = same_cell / world_per_raw - radius_raw;
        CHECK(west_raw > -135.2f && same_raw > -135.2f,
              "a real game tick arriving off the high side, or within the cell, lifts to the lip "
              "(%.3f, %.3f raw)", west_raw, same_raw);
        CHECK(east_raw < -135.6f,
              "a real game tick arriving from the opposite side does not (%.3f raw)", east_raw);
    }
}

/* ------------------------------------------------------------------ extreme inputs */

static NativeCourseCornerOverlayResult overlay_literal(const void *context, uint32_t patch_id,
                                                       uint32_t cell_index, uint8_t corner,
                                                       int32_t *delta_q)
{
    const int32_t *literal = context;
    (void)patch_id;
    (void)cell_index;
    *delta_q = literal[corner];
    return NATIVE_COURSE_CORNER_VALUE;
}

typedef struct LimitOverlay {
    uint32_t cell_index[2];
    int32_t delta_q[2];
} LimitOverlay;

static NativeCourseCornerOverlayResult overlay_limit(const void *context, uint32_t patch_id,
                                                     uint32_t cell_index, uint8_t corner,
                                                     int32_t *delta_q)
{
    const LimitOverlay *limit = context;
    (void)patch_id;
    (void)corner;
    for (int i = 0; i < 2; ++i) {
        if (cell_index == limit->cell_index[i]) {
            *delta_q = limit->delta_q[i];
            return NATIVE_COURSE_CORNER_VALUE;
        }
    }
    return NATIVE_COURSE_CORNER_UNBOUND;
}

static bool eval_same(const NativeCourseAsset *asset, int32_t x0, int32_t y0, int32_t px0,
                      int32_t py0, int32_t z0, int32_t x1, int32_t y1, int32_t px1, int32_t py1,
                      int32_t z1)
{
    NativeCourseTerrainStepEval first, second;
    return native_course_terrain_step_eval(asset, NULL, x0, y0, px0, py0, z0, &first) &&
           native_course_terrain_step_eval(asset, NULL, x1, y1, px1, py1, z1, &second) &&
           memcmp(&first, &second, sizeof(first)) == 0;
}

static void test_extreme_inputs(const NativeLevel *level)
{
    const NativeCourseAsset *asset = level->course;
    const float radius = level->marble_radius;
    const int x = 65 * 8 + 3;
    const int y = 68 * 8 + 6;
    const int edge = Z0 - 135;
    NativeCourseTerrainStepEval eval;

    puts("Extreme inputs: word arithmetic wraps as the 68010's, and the wrapper fails closed");
    /* Heights are word subtractions, whatever the int32 input. */
    native_course_terrain_step_eval(asset, NULL, x, y, x + 1, y, INT32_MIN, &eval);
    CHECK(eval.edge_height[WEST] == edge && eval.x_rule == 1,
          "z=INT32_MIN reads as word 0: h=%d", eval.edge_height[WEST]);
    native_course_terrain_step_eval(asset, NULL, x, y, x + 1, y, INT32_MAX, &eval);
    CHECK(eval.edge_height[WEST] == edge + 1 && eval.x_rule == 1,
          "z=INT32_MAX reads as word -1: h=%d", eval.edge_height[WEST]);
    native_course_terrain_step_eval(asset, NULL, x, y, x + 1, y, edge + 0x8000, &eval);
    CHECK(eval.edge_height[WEST] == -32768 && eval.x_rule == 0,
          "edge-z of -0x8000 is the lowest word, which is above the edge");
    native_course_terrain_step_eval(asset, NULL, x, y, x + 1, y, edge - 0x8000, &eval);
    CHECK(eval.edge_height[WEST] == -32768 && eval.x_rule == 0,
          "edge-z of +0x8000 wraps to the same word");
    native_course_terrain_step_eval(asset, NULL, x, y, x + 1, y, edge - 0x7FFF, &eval);
    CHECK(eval.edge_height[WEST] == 0x7FFF && eval.x_rule == 1,
          "edge-z of +0x7FFF is the highest word, and it stops the marble");
    /* Every input is reduced the same way. */
    CHECK(eval_same(asset, INT32_MIN, y, x, y, Z0, 0, y, x, y, Z0),
          "x=INT32_MIN is word 0");
    CHECK(eval_same(asset, INT32_MAX, y, x, y, Z0, -1, y, x, y, Z0),
          "x=INT32_MAX is word -1");
    CHECK(eval_same(asset, x, INT32_MIN, x, y, Z0, x, 0, x, y, Z0),
          "y=INT32_MIN is word 0");
    CHECK(eval_same(asset, x, INT32_MAX, x, y, Z0, x, -1, x, y, Z0),
          "y=INT32_MAX is word -1");
    CHECK(eval_same(asset, x, y, INT32_MIN, INT32_MAX, Z0, x, y, 0, -1, Z0),
          "previous INT32_MIN and INT32_MAX reduce too");
    /* High bits that leave the low word on a real wall change nothing. */
    {
        const int32_t low = INT32_MIN;
        const int32_t high = 0x7FFF0000;
        CHECK(eval_same(asset, low + x, high + y, high + x + 1, low + y, low + Z0 - 164,
                        x, y, x + 1, y, Z0 - 164),
              "high bits are ignored on every input, on the real wall");
        native_course_terrain_step_eval(asset, NULL, low + x, high + y, high + x + 1, low + y,
                                        low + Z0 - 164, &eval);
        CHECK(eval.x_rule == 1 && eval.edge_height[WEST] == 29,
              "and the rule still fires there: h=%d", eval.edge_height[WEST]);
    }
    /* Corner heights, at the frame corner of (13,16). */
    native_course_terrain_step_eval(asset, NULL, 13 * 8 + 6, 16 * 8 + 5, 13 * 8 + 6, 16 * 8 + 4,
                                    INT32_MIN, &eval);
    CHECK((eval.corner_bits & 0x02) != 0 && eval.corner_height[1] == Z0 - 2,
          "corner heights wrap the same way: H5=%d", eval.corner_height[1]);
    /* Lip Z across the word boundary: this cell at word -0x8000, the edge one above, Z at 0x7FFF. */
    {
        const NativeCoursePatch *patch = &asset->patches[0];
        LimitOverlay words = {
            {(uint32_t)55 * patch->columns + 62, (uint32_t)56 * patch->columns + 62},
            {(-32768 - Z0) * 8 - patch->origin_z_q, (-32767 - Z0) * 8 - patch->origin_z_q},
        };
        NativeCourseCornerOverlay overlay = {&words, overlay_limit, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 6, 62 * 8 + 4,
                                        55 * 8 + 6, 0x7FFF, &eval);
        CHECK(eval.edge_flag[NORTH] == 2 && eval.edge_height[NORTH] == 2 && eval.lip_bits == 2 &&
                  eval.lip_z_word == -32767,
              "lip Z wraps with the word add: %d", eval.lip_z_word);
    }
    /* An edge at word 0x8001 is the signed word -0x7FFF, which is below this cell. */
    {
        const NativeCoursePatch *patch = &asset->patches[0];
        LimitOverlay words = {
            {(uint32_t)56 * patch->columns + 62, UINT32_MAX},
            {(0x8001 - Z0) * 8 - patch->origin_z_q, 0},
        };
        NativeCourseCornerOverlay overlay = {&words, overlay_limit, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 6, 62 * 8 + 4,
                                        55 * 8 + 6, Z0 - 120, &eval);
        CHECK(eval.edge_flag[NORTH] == 4 && eval.lip_bits == 0 && eval.y_rule == 0,
              "a neighbour at word 0x8001 orders below this cell, signed: flag %d",
              eval.edge_flag[NORTH]);
    }
    /* Exactly +0x10000 raw is the same word, so the real course has no step there. */
    {
        RaiseOverlay raise = {asset, 61, 64, 56, 56, 0x10000, false};
        NativeCourseCornerOverlay overlay = {&raise, overlay_raise, 1, 1, NULL};
        native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 6, 62 * 8 + 4,
                                        55 * 8 + 6, Z0 - 120, &eval);
        CHECK(eval.edge_flag[NORTH] == 0 && eval.edge_height[NORTH] == 0 && eval.lip_bits == 0 &&
                  eval.y_rule == 0,
              "a neighbour exactly +0x10000 raw up is flush: flag %d, lip %d",
              eval.edge_flag[NORTH], eval.lip_bits);
        CHECK(support_raw(asset, &overlay, 62 * 8 + 4, 55 * 8 + 6, -120.0,
                          top_face(asset, 62, 55)) == -120.0,
              "and production support does not lift there");
    }
    /* Overlay values at the limits, on the cell north of (62,55). */
    {
        const NativeCoursePatch *patch = &asset->patches[0];
        int32_t literal[2] = {INT32_MAX, INT32_MIN};
        /* A nonzero origin too, so the sum itself must not overflow. */
        NativeCoursePatch shifted = *patch;
        NativeCourseAsset moved = *asset;
        shifted.origin_z_q = 1024;
        moved.patches = &shifted;
        for (int i = 0; i < 2; ++i) {
            LimitOverlay limit = {{(uint32_t)56 * patch->columns + 62, UINT32_MAX},
                                  {literal[i], 0}};
            NativeCourseCornerOverlay overlay = {
                &limit, overlay_limit, 1, 1, NULL,
            };
            /* Worked in full, then reduced: both limits have a low word above this cell's. */
            int64_t full = Z0 + (int64_t)floor(((double)patch->origin_z_q + literal[i]) / 8.0);
            int16_t expected = (int16_t)((full & 0xFFFF) >= 0x8000 ? (full & 0xFFFF) - 0x10000
                                                                   : (full & 0xFFFF));
            NativeCourseVec3 position = {62.5f / 4.0f, 55.7f / 4.0f, -120.0f / 32.0f + radius};
            NativeCourseVec3 velocity = {0.25f, 0.25f, 0.0f};
            CHECK(native_course_terrain_step_eval(asset, &overlay, 62 * 8 + 4, 55 * 8 + 5,
                                                  62 * 8 + 4, 55 * 8 + 4, 0, &eval) &&
                      eval.edge_flag[NORTH] == 2 && eval.edge_height[NORTH] == expected,
                  "overlay delta %d: flag %d, word height %d", literal[i], eval.edge_flag[NORTH],
                  eval.edge_height[NORTH]);
            native_course_resolve_sphere_barriers_with_overlay(asset, &overlay, &position,
                                                               &velocity, radius);
            CHECK(isfinite(position.y) && isfinite(velocity.y),
                  "the barrier runs on that overlay and stays finite");
            /* The self cell moves too, and each limit's low word stays above it. */
            full = Z0 + (int64_t)floor(((double)shifted.origin_z_q + literal[i]) / 8.0);
            expected = (int16_t)((full & 0xFFFF) >= 0x8000 ? (full & 0xFFFF) - 0x10000
                                                           : (full & 0xFFFF));
            CHECK(native_course_terrain_step_eval(&moved, &overlay, 62 * 8 + 4, 55 * 8 + 5,
                                                  62 * 8 + 4, 55 * 8 + 4, 0, &eval) &&
                      eval.edge_flag[NORTH] == 2 && eval.edge_height[NORTH] == expected,
                  "the corner sum is exact with a nonzero origin: word height %d",
                  eval.edge_height[NORTH]);
        }
    }
    /* Slopes of -0x8000 on both axes: the slope square must not overflow an int. */
    {
        const NativeCoursePatch *patch = &asset->patches[0];
        int32_t base = -120 * 8 - patch->origin_z_q;
        int32_t literal[4] = {base, base, base + 0x8000 * 8, base + 0x10000 * 8};
        NativeCourseCornerOverlay overlay = {
            literal, overlay_literal, 1, 1, NULL,
        };
        NativeCourseVec3 position = {62.25f / 4.0f, 55.625f / 4.0f, -120.0f / 32.0f + radius};
        NativeCourseVec3 velocity = {0.0f, 0.0f, 0.0f};
        native_course_resolve_sphere_barriers_with_overlay(asset, &overlay, &position, &velocity,
                                                           radius);
        CHECK(isfinite(position.x) && isfinite(position.z),
              "both slopes at -0x8000 evaluate without overflow");
    }
    /* World coordinates with no 68010 word: the barrier does not act on them. */
    {
        static const float huge_xy[] = {FLT_MAX, -FLT_MAX, 1.0e30f, -1.0e30f, 1.0e9f, -1.0e9f,
                                        2048.0f, 1024.0f, -1024.5f};
        /* 2038.625 is a raw of 65236, whose low word would be a tall wall if it wrapped. */
        static const float huge_z[] = {FLT_MAX, -FLT_MAX, 1.0e30f, -1.0e30f, 1.0e9f, -1.0e9f,
                                       512.5f, -1536.5f, 2038.625f};
        const NativeCourseVec3 at_wall = {65.49f / 4.0f, 60.5f / 4.0f, -164.0f / 32.0f + radius};
        bool quiet = true;
        for (size_t i = 0; i < 3 * sizeof(huge_xy) / sizeof(huge_xy[0]); ++i) {
            size_t count = sizeof(huge_xy) / sizeof(huge_xy[0]);
            NativeCourseVec3 position = at_wall;
            NativeCourseVec3 velocity = {-1.2f, 0.25f, 0.0f};
            NativeCourseVec3 start;
            if (i / count == 0) position.x = huge_xy[i % count];
            else if (i / count == 1) position.y = huge_xy[i % count];
            else if (i % count < sizeof(huge_z) / sizeof(huge_z[0])) position.z = huge_z[i % count];
            else continue;
            start = position;
            if (native_course_resolve_sphere_barriers_with_overlay(asset, NULL, &position, &velocity,
                                                                   radius) ||
                memcmp(&position, &start, sizeof(position)) != 0 || velocity.x != -1.2f) {
                quiet = false;
                printf("    case %zu acted\n", i);
            }
        }
        CHECK(quiet, "huge X, Y or Z: no reflection and no change");
        {
            /* Exactly 65536 words away: a wrapped word would land back on the wall. */
            NativeCourseVec3 position = at_wall;
            NativeCourseVec3 velocity = {-1.2f, 0.25f, 0.0f};
            position.x += 2048.0f;
            CHECK(!native_course_resolve_sphere_barriers_with_overlay(asset, NULL, &position,
                                                                      &velocity, radius) &&
                      velocity.x == -1.2f,
                  "an X 65536 words away does not alias onto the wall");
            position = at_wall;
            position.y += 2048.0f;
            CHECK(!native_course_resolve_sphere_barriers_with_overlay(asset, NULL, &position,
                                                                      &velocity, radius) &&
                      velocity.x == -1.2f,
                  "nor does a Y");
        }
        {
            /* In the word range the rule has no lower Z limit, however far below. */
            NativeCourseVec3 position = at_wall;
            NativeCourseVec3 velocity = {-1.2f, 0.25f, 0.0f};
            position.z = -1024.5f;
            CHECK(native_course_resolve_sphere_barriers_with_overlay(asset, NULL, &position,
                                                                     &velocity, radius) &&
                      velocity.x == 1.2f,
                  "a Z with a word still stops the marble, far below the deck");
        }
    }
    {
        static const float huge[] = {FLT_MAX, -FLT_MAX, 1.0e30f, -1.0e30f};
        bool quiet = true;
        for (size_t i = 0; i < sizeof(huge) / sizeof(huge[0]); ++i) {
            NativeCourseVec3 position = {65.49f / 4.0f, 60.5f / 4.0f, -164.0f / 32.0f + radius};
            NativeCourseVec3 velocity = {huge[i], huge[i], 0.0f};
            NativeCourseVec3 previous = {huge[i], huge[i], -164.0f / 32.0f + radius};
            NativeCourseVec3 start = position;
            if (native_course_resolve_sphere_barriers_with_overlay(asset, NULL, &position,
                                                                   &velocity, radius) ||
                memcmp(&position, &start, sizeof(position)) != 0 || velocity.x != huge[i]) {
                quiet = false;
            }
            velocity = (NativeCourseVec3){-1.2f, 0.25f, 0.0f};
            if (native_course_resolve_arcade_sphere_barriers_with_overlay(
                    asset, NULL, &previous, &position, &velocity, radius) ||
                memcmp(&position, &start, sizeof(position)) != 0 || velocity.x != -1.2f) {
                quiet = false;
            }
        }
        CHECK(quiet, "huge velocity or previous position: no reflection and no change");
    }
    /* A huge probe has no Z word, so the lip cannot lift. */
    {
        NativeCourseAsset off = *asset;
        static const struct { double probe, above, below, skin; bool preferred; } queries[] = {
            {-DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, false},
            {-DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, true},
            {DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, true},
            {-1.0e30, 1.0e31, 1.0e31, 1.0e31, false},
            {1.0e30, 1.0e31, 1.0e31, 1.0e31, false},
        };
        bool ok = true;
        off.required_features &=
            ~(uint32_t)NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS;
        for (size_t i = 0; i < sizeof(queries) / sizeof(queries[0]); ++i) {
            NativeCourseSupportQuery query = {
                .x = (65 * 8 + 1.5) / 32.0, .y = (68 * 8 + 6.5) / 32.0,
                .probe_z = queries[i].probe, .max_above = queries[i].above,
                .max_below = queries[i].below, .preferred_skin = queries[i].skin,
                .preferred = queries[i].preferred ? top_face(asset, 65, 68)
                                                  : native_course_invalid_face_ref(),
                .forbidden_type_flags = 0,
            };
            NativeCourseTopSample with, without;
            bool found_with = native_course_find_support_with_overlay(asset, NULL, &query, &with);
            bool found_without = native_course_find_support_with_overlay(&off, NULL, &query, &without);
            if (found_with != found_without || (found_with && with.height != without.height)) {
                ok = false;
                printf("    query %zu: %d %d\n", i, found_with, found_without);
            }
        }
        CHECK(ok, "huge support probes: the same answer as with the rule off");
    }
}

/* ------------------------------------------------------------------ the route */

static void test_route_is_legal(const NativeCourseAsset *asset)
{
    const int samples = 2000;
    int stops = 0;
    puts("The route, against the exact rule");
    for (size_t i = 0; i + 1 < asset->route_count; ++i) {
        double x0 = native_course_q_to_float(asset->route[i].x_q) * 32.0;
        double y0 = native_course_q_to_float(asset->route[i].y_q) * 32.0;
        double x1 = native_course_q_to_float(asset->route[i + 1].x_q) * 32.0;
        double y1 = native_course_q_to_float(asset->route[i + 1].y_q) * 32.0;
        bool stopped = false;
        for (int k = 1; k <= samples && !stopped; ++k) {
            int px = (int)floor(x0 + (x1 - x0) * (k - 1) / samples);
            int py = (int)floor(y0 + (y1 - y0) * (k - 1) / samples);
            int nx = (int)floor(x0 + (x1 - x0) * k / samples);
            int ny = (int)floor(y0 + (y1 - y0) * k / samples);
            int32_t c[4];
            NativeCourseTerrainStepEval eval;
            cell_words(asset, px >> 3, py >> 3, c);
            if (!c[0] || !c[1] || !c[2] || !c[3]) continue;
            native_course_terrain_step_eval(asset, NULL, nx, ny, px, py,
                                            floor_word(asset, px >> 3, py >> 3, px & 7, py & 7),
                                            &eval);
            if ((eval.x_rule > 0 && x1 < x0) || (eval.x_rule < 0 && x1 > x0) ||
                (eval.y_rule > 0 && y1 < y0) || (eval.y_rule < 0 && y1 > y0)) {
                stopped = true;
                printf("    leg %zu stops at word (%d,%d)\n", i, nx, ny);
            }
        }
        stops += stopped;
    }
    CHECK(stops == 0, "%d of %zu route legs cross a closed edge", stops, asset->route_count - 1);
}

/* Digital input with pure steering, the same way a player would hold a line. */
static uint32_t follow_route(const NativeGame *game, size_t *index)
{
    const NativeCourseAsset *course = game->level->course;
    float dx, dy, distance, desired, control_x, control_y, horizontal, vertical;
    uint32_t input = 0;
    for (;;) {
        const NativeCourseRouteNode *node = &course->route[*index];
        float radius = native_course_q_to_float(node->radius_q);
        dx = native_course_q_to_float(node->x_q) - game->marble_position.x;
        dy = native_course_q_to_float(node->y_q) - game->marble_position.y;
        if (*index + 1 >= course->route_count || dx * dx + dy * dy > radius * radius) break;
        ++*index;
    }
    distance = fmaxf(0.001f, hypotf(dx, dy));
    desired = fminf(7.0f, 2.5f + distance * 1.2f);
    control_x = dx / distance * desired - game->marble_velocity.x * 0.95f;
    control_y = dy / distance * desired - game->marble_velocity.y * 0.95f;
    horizontal = marble_screen_right(control_x, control_y) / MARBLE_SCREEN_AXIS;
    vertical = marble_screen_down(control_x, control_y) / MARBLE_SCREEN_AXIS;
    if (horizontal > 0.35f) input |= INPUT_RIGHT;
    else if (horizontal < -0.35f) input |= INPUT_LEFT;
    if (vertical > 0.35f) input |= INPUT_DOWN;
    else if (vertical < -0.35f) input |= INPUT_UP;
    return input;
}

static void test_route_is_rideable(const NativeLevel *level)
{
    NativeGame game;
    size_t index = 0;
    int step = 0;
    native_game_init(&game, level);
    native_game_start(&game);
    for (; step < 12000 && game.mode != GAME_FINISHED; ++step) {
        native_game_update(&game, 1.0f / 120.0f, follow_route(&game, &index));
    }
    CHECK(game.mode == GAME_FINISHED && game.falls == 0,
          "following the route finishes without a fall (step %d, mode %d, falls %u, node %zu of %zu)",
          step, game.mode, game.falls, index, level->course->route_count);
}

static NativeCourseCornerOverlayResult unresolved_corner(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    (void)context;
    (void)patch_id;
    (void)cell_index;
    (void)corner_index;
    (void)delta_q;
    return NATIVE_COURSE_CORNER_UNRESOLVED;
}

static void test_exact_support_evidence(const NativeCourseAsset *practice)
{
    NativeCourseArcadeSupportEvidence evidence;
    NativeCourseCornerOverlay unresolved = {
        .lookup = unresolved_corner,
    };

    puts("Exact integer support evidence");
    CHECK(native_course_arcade_support_evidence(
              practice, NULL, 63 * 8, 56 * 8 + 4,
              62 * 8, 56 * 8, 0x3fe2, &evidence) &&
              evidence.floor_z == 0 &&
              evidence.terrain.edge_flag[WEST] == 1 &&
              evidence.terrain.edge_height[WEST] == 3,
          "P1 f2432 exposes literal-zero d4 and the exact west lip");
    CHECK(native_course_arcade_support_evidence(
              practice, NULL, 70 * 8 + 2, 58 * 8,
              70 * 8, 57 * 8, 0x3fdc, &evidence) &&
              evidence.floor_z == 0 &&
              evidence.terrain.edge_flag[SOUTH] == 2 &&
              evidence.terrain.edge_height[SOUTH] == 0,
          "P2 f2472 exposes the exact south lip");
    CHECK(native_course_arcade_support_evidence(
              practice, NULL, 48 * 8 + 6, 55 * 8 + 3,
              49 * 8, 55 * 8, 0x3fe4, &evidence) &&
              evidence.floor_z == INT32_C(1071382528),
          "P3 f2438 reconstructs d4 bit-exactly");
    memset(&evidence, 0x5a, sizeof(evidence));
    CHECK(!native_course_arcade_support_evidence(
              practice, &unresolved, 63 * 8, 56 * 8 + 4,
              62 * 8, 56 * 8, 0x3fe2, &evidence) &&
              evidence.floor_z == 0 && evidence.terrain.corner_bits == 0,
          "an unresolved bound dynamic corner fails closed, never as void");
}

static int16_t capture_high_word(int32_t value)
{
    uint16_t bits = (uint16_t)((uint32_t)value >> 16);
    return bits < UINT16_C(0x8000)
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static void test_support_capture_fixture(const NativeCourseAsset *practice)
{
    static const char *const case_name[] = {
        "P1/P2", "P3", "crest24", "crest48", "st48",
        "shortcut-sA48", "shortcut-sA60", "shortcut-sA48f",
    };
    static const size_t expected_case_rows[] = {19, 8, 9, 22, 5, 9, 9, 9};
    const size_t row_count = sizeof(support_capture_fixture) /
                             sizeof(support_capture_fixture[0]);
    size_t case_rows[sizeof(expected_case_rows) /
                     sizeof(expected_case_rows[0])] = {0};
    size_t mismatches = 0;

    puts("Ninety captured support body transactions");
    for (size_t i = 0; i < row_count; ++i) {
        const SupportCaptureFixture *fixture = &support_capture_fixture[i];
        NativeCourseArcadeSupportEvidence evidence;
        ArcadeSupportBodyInput input = {0};
        ArcadeSupportBodyResult result;
        if (fixture->case_id < sizeof(case_rows) / sizeof(case_rows[0])) {
            ++case_rows[fixture->case_id];
        }
        bool ok = native_course_arcade_support_evidence(
            practice, NULL,
            capture_high_word(fixture->x),
            capture_high_word(fixture->y),
            capture_high_word(fixture->start_x),
            capture_high_word(fixture->start_y),
            capture_high_word(fixture->z), &evidence);
        if (!ok) {
            ++mismatches;
            printf("    %s f%u: no exact evidence\n",
                   case_name[fixture->case_id], fixture->frame);
            continue;
        }
        input.memory = (ArcadeSupportMemory){
            (ArcadeSupportState)fixture->state,
            fixture->saved_mask,
            fixture->saved_x,
            fixture->saved_y,
            fixture->surface_tag,
        };
        input.vertical = (ArcadeVerticalBody){fixture->z, fixture->vz};
        input.body_start_z = fixture->body_start_z;
        input.grounded_z = fixture->grounded_z;
        input.x_word = capture_high_word(fixture->x);
        input.y_word = capture_high_word(fixture->y);
        input.body_start_x_word = capture_high_word(fixture->start_x);
        input.body_start_y_word = capture_high_word(fixture->start_y);
        memcpy(input.terrain.edge_flag, evidence.terrain.edge_flag,
               sizeof(input.terrain.edge_flag));
        memcpy(input.terrain.edge_height, evidence.terrain.edge_height,
               sizeof(input.terrain.edge_height));
        input.terrain.corner_bits = evidence.terrain.corner_bits;
        memcpy(input.terrain.corner_height, evidence.terrain.corner_height,
               sizeof(input.terrain.corner_height));
        input.terrain.floor_z = evidence.floor_z;
        input.terrain.gradient_x = evidence.gradient_x;
        input.terrain.gradient_y = evidence.gradient_y;
        result = arcade_physics_resolve_support_body(&input);
        if (evidence.floor_z != fixture->expected_floor_z ||
            result.vertical.position_z != fixture->expected_z ||
            result.vertical.velocity_z != fixture->expected_vz ||
            result.memory.state !=
                (ArcadeSupportState)fixture->expected_state ||
            result.memory.saved_mask != fixture->expected_mask ||
            result.memory.saved_grid_x != fixture->expected_saved_x ||
            result.memory.saved_grid_y != fixture->expected_saved_y ||
            result.landed != fixture->landed ||
            result.landing_severity != fixture->severity) {
            ++mismatches;
            printf("    %s f%u: d4 %d/%d z %d/%d vz %d/%d "
                   "state %u/%u mask %u/%u grid %d,%d/%d,%d land %d/%d "
                   "sev %u/%u\n",
                   case_name[fixture->case_id], fixture->frame,
                   evidence.floor_z, fixture->expected_floor_z,
                   result.vertical.position_z, fixture->expected_z,
                   result.vertical.velocity_z, fixture->expected_vz,
                   (unsigned)result.memory.state,
                   (unsigned)fixture->expected_state,
                   (unsigned)result.memory.saved_mask,
                   (unsigned)fixture->expected_mask,
                   result.memory.saved_grid_x, result.memory.saved_grid_y,
                   fixture->expected_saved_x, fixture->expected_saved_y,
                   result.landed, fixture->landed,
                   (unsigned)result.landing_severity,
                   (unsigned)fixture->severity);
        }
    }
    CHECK(mismatches == 0,
          "%zu capture mismatches across P1/P2/P3, crests, st48 and shortcuts",
          mismatches);
    CHECK(row_count == 90 &&
              memcmp(case_rows, expected_case_rows,
                     sizeof(expected_case_rows)) == 0,
          "typed fixture pins exactly 90 rows: 19 P1/P2, 8 P3, 9 crest24, "
          "22 crest48, 5 st48 and 9 per shortcut");
    CHECK(support_shortcut_finish_fixture[0].frame == 2304 &&
              support_shortcut_finish_fixture[0].x_q19 == 39554021 &&
              support_shortcut_finish_fixture[0].y_q19 == 33559854 &&
              support_shortcut_finish_fixture[1].frame == 2304 &&
              support_shortcut_finish_fixture[1].x_q19 == 39556909 &&
              support_shortcut_finish_fixture[1].y_q19 == 33564257 &&
              support_shortcut_finish_fixture[2].frame == 2222 &&
              support_shortcut_finish_fixture[2].x_q19 == 39630456 &&
              support_shortcut_finish_fixture[2].y_q19 == 33589427,
          "all three full-shortcut finish frame/Q19 goldens are pinned");
    {
        const SupportAirborneFinishFixture *finish =
            &support_airborne_finish_fixture[0];
        NativeArcadeRegionResult result;
        CHECK(finish->frame == 2168 && finish->support == 2 &&
                  finish->state_before == 0 && finish->state_after == 6 &&
                  finish->live_layer_before == 4 &&
                  finish->live_layer_after == 0xFF &&
                  finish->body_start_x == 37828768 &&
                  finish->body_start_y == 36143564 &&
                  finish->body_start_z == 1064550400 &&
                  finish->x == 37622756 && finish->y == 35993912 &&
                  finish->z == 1064222720 &&
                  finish->velocity_x == -206012 &&
                  finish->velocity_y == -149652 &&
                  finish->velocity_z == -327680,
              "crest48 f2168 pins the passive airborne far-side finish body");
        CHECK(native_arcade_region_departure(
                  &native_arcade_region_practice,
                  finish->live_layer_before,
                  finish->body_start_cell_x,
                  finish->body_start_cell_y,
                  finish->cell_x,
                  finish->cell_y,
                  &result) &&
                  result.event == NATIVE_ARCADE_REGION_EVENT_FINISH &&
                  result.record_index == 8 &&
                  result.old_layer == finish->live_layer_before &&
                  result.new_layer == finish->live_layer_after,
              "crest48 f2168 leaves row 68 into the finish while airborne");
    }
}

static void test_practice_support_integration(const NativeLevel *practice)
{
    NativeGame game;
    NativeCourseArcadeSupportEvidence evidence;

    puts("Practice-only exact support integration");
    native_game_init(&game, practice);
    native_game_start(&game);
    CHECK(game.arcade_support_saved_mask == 0 &&
              game.arcade_support_saved_grid_x == 0 &&
              game.arcade_support_saved_grid_y == 0 &&
              game.arcade_support_surface_tag == 0 &&
              game.arcade_body_start_z_q16 ==
                  game.arcade_vertical_body.position_z,
          "race reset clears saved support fields and captures contact Z");
    game.countdown_time = 0;
    for (int tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(game.arcade_support_state == ARCADE_SUPPORT_GROUNDED &&
              game.grounded && !game.arcade_stun.active &&
              game.shatter_time == 0,
          "the first exact Practice body remains supported without a false landing");
    CHECK(native_course_arcade_support_evidence(
              practice->course, NULL,
              capture_high_word(game.arcade_planar_body.position_x),
              capture_high_word(game.arcade_planar_body.position_y),
              capture_high_word(game.arcade_body_start_x_q19),
              capture_high_word(game.arcade_body_start_y_q19),
              capture_high_word(game.arcade_vertical_body.position_z),
              &evidence) &&
              evidence.floor_z == game.arcade_vertical_body.position_z,
          "the authoritative vertical body is the exact integer contact plane");
}

static size_t exact_event_count(const NativeGame *game,
                                NativeGameEventType type)
{
    size_t count = 0;
    for (size_t i = 0; i < game->event_count; ++i) {
        if (game->events[i].type == type) ++count;
    }
    return count;
}

static size_t exact_event_index(const NativeGame *game,
                                NativeGameEventType type)
{
    for (size_t i = 0; i < game->event_count; ++i) {
        if (game->events[i].type == type) return i;
    }
    return SIZE_MAX;
}

static const NativeGameEvent *exact_event(const NativeGame *game,
                                          NativeGameEventType type)
{
    size_t index = exact_event_index(game, type);
    return index < game->event_count ? &game->events[index] : NULL;
}

static bool exact_event_lists_equal(const NativeGame *left,
                                    const NativeGame *right)
{
    if (left->event_count != right->event_count) return false;
    for (size_t i = 0; i < left->event_count; ++i) {
        const NativeGameEvent *a = &left->events[i];
        const NativeGameEvent *b = &right->events[i];
        if (a->type != b->type ||
            a->position.x != b->position.x ||
            a->position.y != b->position.y ||
            a->position.z != b->position.z ||
            a->normal.x != b->normal.x ||
            a->normal.y != b->normal.y ||
            a->normal.z != b->normal.z ||
            a->strength != b->strength ||
            a->surface_index != b->surface_index ||
            a->material != b->material ||
            a->actor_index != b->actor_index ||
            a->hazard_type != b->hazard_type ||
            a->hazard_phase != b->hazard_phase) {
            return false;
        }
    }
    return true;
}

static bool prepare_exact_practice_landing(
    NativeGame *game, const NativeLevel *practice, uint8_t severity,
    int32_t clearance_q16, int32_t velocity_q16,
    ArcadeStunState initial_stun)
{
    const double z_units_per_world =
        32.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_Z_SHIFT);
    const int32_t z_origin_q16 = INT32_C(0x40000000);
    NativeCourseArcadeSupportEvidence evidence;
    int32_t start_z;

    native_game_init(game, practice);
    native_game_start(game);
    game->countdown_time = 0;
    if (!native_course_arcade_support_evidence(
            practice->course, NULL,
            capture_high_word(game->arcade_planar_body.position_x),
            capture_high_word(game->arcade_planar_body.position_y),
            capture_high_word(game->arcade_planar_body.position_x),
            capture_high_word(game->arcade_planar_body.position_y),
            capture_high_word(game->arcade_vertical_body.position_z),
            &evidence)) {
        return false;
    }
    start_z = evidence.floor_z + clearance_q16;
    game->arcade_vertical_body = (ArcadeVerticalBody){start_z, velocity_q16};
    game->arcade_body_start_z_q16 = start_z;
    game->arcade_grounded_z_q16 =
        evidence.floor_z + (int32_t)severity * INT32_C(0x8000);
    game->arcade_stun = initial_stun;
    game->arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    game->arcade_support_saved_mask = 0;
    game->arcade_support_saved_grid_x = 0;
    game->arcade_support_saved_grid_y = 0;
    game->arcade_support_surface_tag = 0;
    game->arcade_vertical_airborne = true;
    game->arcade_body_time = 0;
    game->grounded = false;
    game->fall_time = 1.0f / 30.0f;
    game->marble_position.z =
        (float)(((double)start_z - (double)z_origin_q16) /
                z_units_per_world) + game->marble_radius;
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0};
    game->event_count = 0;
    return true;
}

static void advance_exact_body(NativeGame *game)
{
    for (unsigned tick = 0; tick < 4; ++tick) {
        native_game_update_controls(game, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
}

static void test_practice_exact_landing_events(const NativeLevel *practice)
{
    NativeGame hard;
    NativeGame mild;
    NativeGame shatter;
    NativeGame active;
    NativeGame twin_a;
    NativeGame twin_b;
    NativeSurfaceSample sample;
    const NativeGameEvent *impact;
    const NativeGameEvent *dizzy;

    puts("Practice exact landing presentation events");
    CHECK(prepare_exact_practice_landing(
              &hard, practice, 13, INT32_C(0x10000),
              -INT32_C(0x10000), (ArcadeStunState){0}),
          "hard exact-Practice landing fixture resolves integer course evidence");
    advance_exact_body(&hard);
    impact = exact_event(&hard, GAME_EVENT_IMPACT);
    dizzy = exact_event(&hard, GAME_EVENT_DIZZY);
    CHECK(impact != NULL && dizzy != NULL &&
              exact_event_count(&hard, GAME_EVENT_IMPACT) == 1 &&
              exact_event_count(&hard, GAME_EVENT_DIZZY) == 1 &&
              exact_event_index(&hard, GAME_EVENT_IMPACT) <
                  exact_event_index(&hard, GAME_EVENT_DIZZY),
          "recoverable hard landing emits one IMPACT before its DIZZY cue");
    CHECK(impact != NULL &&
              native_level_surface_sample(
                  practice, hard.wave_ramps, hard.wave_ramp_count,
                  hard.marble_position.x, hard.marble_position.y, &sample) &&
              impact->position.x == hard.marble_position.x &&
              impact->position.y == hard.marble_position.y &&
              impact->position.z == hard.marble_position.z &&
              impact->normal.x == sample.normal.x &&
              impact->normal.y == sample.normal.y &&
              impact->normal.z == sample.normal.z &&
              impact->surface_index == sample.surface_index &&
              impact->material == sample.material &&
              impact->strength > 1.28f && impact->strength < 1.30f,
          "IMPACT retains resolved position/normal/surface/material and speed");

    CHECK(prepare_exact_practice_landing(
              &mild, practice, 0, INT32_C(0x8000),
              -INT32_C(0x2000), (ArcadeStunState){0}),
          "mild exact-Practice landing fixture resolves integer course evidence");
    advance_exact_body(&mild);
    CHECK(exact_event_count(&mild, GAME_EVENT_IMPACT) == 0 &&
              exact_event_count(&mild, GAME_EVENT_DIZZY) == 1 &&
              mild.grounded && mild.shatter_time == 0,
          "mild landing stays below the native IMPACT threshold");

    CHECK(prepare_exact_practice_landing(
              &shatter, practice, 64, INT32_C(0x10000),
              -INT32_C(0x10000), (ArcadeStunState){0}),
          "shatter exact-Practice landing fixture resolves integer course evidence");
    advance_exact_body(&shatter);
    CHECK(exact_event_count(&shatter, GAME_EVENT_SHATTER) == 1 &&
              exact_event_count(&shatter, GAME_EVENT_IMPACT) == 0 &&
              exact_event_count(&shatter, GAME_EVENT_DIZZY) == 0 &&
              shatter.shatter_time > 0 && !shatter.grounded,
          "exact shatter supersedes IMPACT and DIZZY without duplication");

    CHECK(prepare_exact_practice_landing(
              &active, practice, 0, INT32_C(0x10000),
              -INT32_C(0x10000), (ArcadeStunState){3, 4, true}),
          "active-stun re-landing fixture resolves integer course evidence");
    advance_exact_body(&active);
    CHECK(exact_event_count(&active, GAME_EVENT_IMPACT) == 1 &&
              exact_event_count(&active, GAME_EVENT_DIZZY) == 0 &&
              active.arcade_stun.active,
          "active re-landing emits one IMPACT without repeating DIZZY");
    advance_exact_body(&active);
    CHECK(exact_event_count(&active, GAME_EVENT_IMPACT) == 0 &&
              exact_event_count(&active, GAME_EVENT_DIZZY) == 0 &&
              exact_event_count(&active, GAME_EVENT_SHATTER) == 0,
          "the following supported body does not duplicate landing events");

    CHECK(prepare_exact_practice_landing(
              &twin_a, practice, 13, INT32_C(0x10000),
              -INT32_C(0x10000), (ArcadeStunState){0}) &&
              prepare_exact_practice_landing(
                  &twin_b, practice, 13, INT32_C(0x10000),
                  -INT32_C(0x10000), (ArcadeStunState){0}),
          "deterministic twin landing fixtures resolve integer course evidence");
    for (unsigned tick = 0; tick < 4; ++tick) {
        native_game_update_controls(&twin_a, 1.0f / 120.0f,
                                    (NativeControls){0});
        native_game_update_controls(&twin_b, 1.0f / 120.0f,
                                    (NativeControls){0});
    }
    CHECK(native_game_state_hash(&twin_a) == native_game_state_hash(&twin_b) &&
              exact_event_lists_equal(&twin_a, &twin_b),
          "identical exact landings produce identical state hashes and event payloads");
}

int main(void)
{
    const NativeLevel *beginner = native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    const NativeLevel *practice = native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    test_contract(beginner, practice);
    test_exact_support_evidence(practice->course);
    test_support_capture_fixture(practice->course);
    test_practice_support_integration(practice);
    test_practice_exact_landing_events(practice);
    test_eighth_tables(beginner->course);
    test_threshold_and_midpoint(beginner->course);
    test_below_wall(beginner->course);
    test_crossing_rule(beginner->course);
    test_one_sided(beginner->course);
    test_lip(beginner->course);
    test_corner(beginner->course);
    test_overlay(beginner->course);
    test_live_vectors(beginner->course, practice->course);
    test_coverage(beginner->course);
    test_barrier_response(beginner);
    test_rolling_marble(beginner);
    test_north_slope_long_hold(beginner);
    test_lip_arrival(beginner);
    test_extreme_inputs(beginner);
    test_route_is_legal(beginner->course);
    test_route_is_rideable(beginner);
    if (failures != 0) {
        printf("Beginner step rule tests failed: %u\n", failures);
        return 1;
    }
    puts("Beginner step rule tests passed");
    return 0;
}
