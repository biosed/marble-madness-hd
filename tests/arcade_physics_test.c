#include "arcade_physics.h"

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>

static int failures;

#define CHECK(condition, ...)                                             \
    do {                                                                  \
        if (!(condition)) {                                               \
            fprintf(stderr, "FAIL: ");                                  \
            fprintf(stderr, __VA_ARGS__);                                 \
            fputc('\n', stderr);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

static void test_approx_norm_and_cap(void)
{
    ArcadePlanarBody body = {0, 0, 0x40000, 0x40000};

    puts("approximate norm and cap");
    CHECK(arcade_physics_approx_norm(0x30000, 0x10000) == 0x36000,
          "approximate norm preserves the 68010 3/8 minor-axis term");
    arcade_physics_cap_velocity(&body, 0);
    CHECK(body.velocity_x == 0x2e8b0 && body.velocity_y == 0x2e8b0,
          "normal cap uses the quantized vector rescale (%08" PRIx32
          ", %08" PRIx32 ")",
          (uint32_t)body.velocity_x, (uint32_t)body.velocity_y);
    CHECK(arcade_physics_approx_norm(body.velocity_x, body.velocity_y) <=
              ARCADE_PHYSICS_NORMAL_SPEED_CAP,
          "quantized capped norm stays at or below 0x40000");
}

static void test_drag_modes(void)
{
    ArcadePlanarBody body;

    puts("nonlinear drag modes");
    body = (ArcadePlanarBody){0, 0, 0x40000, 0};
    arcade_physics_apply_drag(&body, ARCADE_DRAG_DEFAULT);
    CHECK(body.velocity_x == 0x3b000 && body.velocity_y == 0,
          "default drag subtracts the table residual exactly");

    body = (ArcadePlanarBody){0, 0, 0x40000, 0};
    arcade_physics_apply_drag(&body, ARCADE_DRAG_HIGH);
    CHECK(body.velocity_x == 0x2c000,
          "mode 2 applies four times the interpolated drag");

    body = (ArcadePlanarBody){0, 0, 0x40000, 0};
    arcade_physics_apply_drag(&body, ARCADE_DRAG_ANISOTROPIC);
    CHECK(body.velocity_x == 0x27000,
          "mode 3 applies five times drag to X");

    body = (ArcadePlanarBody){0, 0, 0x40000, 0};
    arcade_physics_apply_drag(&body, ARCADE_DRAG_BOOST);
    CHECK(body.velocity_x == 0x41400,
          "mode 4 adds one quarter of the table value");
}

static void test_live_mame_flat_trace(void)
{
    ArcadePlanarBody body = {0x008c0000, 0x008c0000, 0, 0};
    const ArcadePlanarStep step = {
        -2, -2, 0, 0, true, ARCADE_DRAG_DEFAULT, 0, 0, false, false,
    };

    puts("live MAME flat-start trace");
    arcade_physics_planar_step(&body, &step);
    CHECK(body.position_x == 0x008bfd40 &&
              body.position_y == 0x008c02c0,
          "first body integrates the pre-drag -704/+704 impulse");
    CHECK(body.velocity_x == -456 && body.velocity_y == 304,
          "first body matches live MAME post-drag velocity (%" PRId32
          ", %" PRId32 ")",
          body.velocity_x, body.velocity_y);

    arcade_physics_planar_step(&body, &step);
    CHECK(body.position_x == 0x008bf8b8 &&
              body.position_y == 0x008c06b0,
          "second body preserves input-integrate-drag ordering");
    CHECK(body.velocity_x == -855 && body.velocity_y == 513,
          "second body matches live MAME post-drag velocity (%" PRId32
          ", %" PRId32 ")",
          body.velocity_x, body.velocity_y);
}

static void test_slope_and_gravity(void)
{
    ArcadePlanarBody body = {0, 0, 0, 0};
    ArcadePlanarBody airborne = {0, 0, 0x2000, -0x3000};
    ArcadeVerticalBody vertical = {0x100000, -0x2000};
    ArcadePlanarStep air_step = {0};

    puts("slope threshold and gravity");
    arcade_physics_apply_slope(&body, 11, -12, false);
    CHECK(body.velocity_x == -0x5800 && body.velocity_y == 0x18000,
          "gradient 11 stays base while abs(gradient) 12 boosts fourfold");
    arcade_physics_apply_slope(&body, 11, -12, true);
    CHECK(body.velocity_x == 0 && body.velocity_y == 0,
          "Silly mode reverses the exact slope impulse");
    CHECK(arcade_physics_apply_gravity(0) == -0x6000,
          "gravity subtracts 0x6000 per arcade body");
    CHECK(arcade_physics_apply_gravity(-0x4f000) == -0x50000,
          "terminal fall speed clamps at -0x50000");
    air_step.airborne = true;
    arcade_physics_planar_step(&airborne, &air_step);
    CHECK(airborne.position_x == 0x2000 &&
              airborne.position_y == -0x3000 &&
              airborne.velocity_x == 0x2000 &&
              airborne.velocity_y == -0x3000,
          "airborne planar motion integrates without ground drag");
    arcade_physics_vertical_air_step(&vertical);
    CHECK(vertical.position_z == 0x0f8000 &&
              vertical.velocity_z == -0x8000,
          "state-2 gravity precedes exact arcade Z integration");
}

static void test_height_fall_rule(void)
{
    const int32_t current = INT32_C(0x12345678);

    puts("strict wrapped height-fall rule");
    CHECK(!arcade_physics_height_fall(
              ARCADE_SUPPORT_GROUNDED, current + INT32_C(0x800001), current),
          "state 0 never enters the ROM fall branch");
    CHECK(!arcade_physics_height_fall(
              ARCADE_SUPPORT_EDGE, current + INT32_C(0x800001), current),
          "state 1 never enters the ROM fall branch");
    CHECK(!arcade_physics_height_fall(
              ARCADE_SUPPORT_AIRBORNE, current + INT32_C(0x7fffff), current),
          "state 2 survives one raw below the threshold");
    CHECK(!arcade_physics_height_fall(
              ARCADE_SUPPORT_AIRBORNE, current + INT32_C(0x800000), current),
          "state 2 survives exactly 0x800000");
    CHECK(arcade_physics_height_fall(
              ARCADE_SUPPORT_AIRBORNE, current + INT32_C(0x800001), current),
          "state 2 dies one raw beyond the threshold");

    CHECK(!arcade_physics_height_fall(
              ARCADE_SUPPORT_AIRBORNE, INT32_MAX, INT32_MIN),
          "sub.l wraps INT32_MAX - INT32_MIN to signed -1");
    CHECK(!arcade_physics_height_fall(
              ARCADE_SUPPORT_AIRBORNE,
              INT32_MIN + INT32_C(0x7fffff), INT32_MAX),
          "a wrapped difference of exactly 0x800000 survives");
    CHECK(arcade_physics_height_fall(
              ARCADE_SUPPORT_AIRBORNE,
              INT32_MIN + INT32_C(0x800000), INT32_MAX),
          "a wrapped difference of 0x800001 dies");
}

static void test_support_transaction_golden_vectors(void)
{
    const ArcadePlanarStep se32 = {
        .trackball_x = 96,
        .input_enabled = true,
        .drag_mode = ARCADE_DRAG_DEFAULT,
    };
    ArcadePlanarBody departure = {
        32914130, 29629265, 180593, 73724,
    };
    ArcadePlanarBody edge = {0};
    ArcadePlanarBody airborne = {0};

    puts("ramp-end support transaction golden vectors");
    arcade_physics_begin_planar_body(
        &departure, &se32, ARCADE_SUPPORT_GROUNDED);
    arcade_physics_finish_planar_body(
        &departure, &se32, ARCADE_SUPPORT_EDGE);
    CHECK(departure.velocity_x - 180593 == 33792 &&
              departure.velocity_y == 73724,
          "se32 proves only the +33792 departure velocity and unchanged Y");

    arcade_physics_begin_planar_body(
        &edge, &(ArcadePlanarStep){
            .trackball_x = 1,
            .input_enabled = true,
        }, ARCADE_SUPPORT_EDGE);
    CHECK(edge.position_x == 352 && edge.velocity_x == 352,
          "state 1 accepts input and integrates it before resolution");
    arcade_physics_finish_planar_body(
        &edge, &se32, ARCADE_SUPPORT_AIRBORNE);
    CHECK(edge.velocity_x == 352,
          "a state-2 result suppresses ground drag");

    arcade_physics_begin_planar_body(
        &airborne, &(ArcadePlanarStep){
            .trackball_x = 96,
            .input_enabled = true,
        }, ARCADE_SUPPORT_AIRBORNE);
    CHECK(airborne.position_x == 0 && airborne.velocity_x == 0,
          "state 2 blocks trackball input while retaining the cap/integrate pass");
}

static ArcadeSupportBodyInput support_input(void)
{
    ArcadeSupportBodyInput input = {0};
    input.memory.state = ARCADE_SUPPORT_GROUNDED;
    input.vertical.position_z = INT32_C(0x3fdc0000);
    input.body_start_z = input.vertical.position_z;
    input.grounded_z = input.vertical.position_z;
    input.terrain.floor_z = input.vertical.position_z;
    return input;
}

static int32_t test_u32_as_i32(uint32_t value)
{
    if (value <= (uint32_t)INT32_MAX) {
        return (int32_t)value;
    }
    return -1 - (int32_t)(UINT32_MAX - value);
}

static int32_t test_wrap_add_i32(int32_t left, int32_t right)
{
    return test_u32_as_i32((uint32_t)left + (uint32_t)right);
}

static int32_t test_wrap_sub_i32(int32_t left, int32_t right)
{
    return test_u32_as_i32((uint32_t)left - (uint32_t)right);
}

static void test_terrain_push_exhaustive(void)
{
    static const int32_t push[4] = {
        INT32_C(0x3000), INT32_C(0x2c00),
        INT32_C(0x2800), INT32_C(0x2400),
    };
    static const int16_t heights[] = {
        INT16_MIN, -1, 0, 1, 4, INT16_MAX,
    };

    puts("exact FUN_1706C terrain-push boundaries");
    for (unsigned side = 0; side < 4; ++side) {
        for (unsigned eighth = 0; eighth < 8; ++eighth) {
            for (unsigned flag = 0; flag <= UINT8_MAX; ++flag) {
                for (size_t h = 0;
                     h < sizeof(heights) / sizeof(heights[0]); ++h) {
                    ArcadeSupportTerrain terrain = {0};
                    ArcadePlanarBody body = {
                        INT32_C(0x12345678), -INT32_C(0x1234567), 0, 0,
                    };
                    int32_t expected_x = 0;
                    int32_t expected_y = 0;
                    const int signed_flag = flag < 0x80u
                                                ? (int)flag
                                                : (int)flag - 0x100;
                    const bool flag_qualifies =
                        signed_flag != 0 && signed_flag < 3;

                    terrain.edge_flag[side] = (uint8_t)flag;
                    terrain.edge_height[side] = heights[h];
                    if (flag_qualifies && heights[h] > 0) {
                        switch (side) {
                        case 0:
                            if (eighth < 4) expected_x = push[eighth];
                            break;
                        case 1:
                            if (eighth >= 4) expected_y = -push[7 - eighth];
                            break;
                        case 2:
                            if (eighth >= 4) expected_x = -push[7 - eighth];
                            break;
                        case 3:
                            if (eighth < 4) expected_y = push[eighth];
                            break;
                        }
                    }
                    arcade_physics_apply_terrain_push(
                        &body, &terrain,
                        (int16_t)(20 * 8 + eighth),
                        (int16_t)(21 * 8 + eighth));
                    CHECK(body.position_x == INT32_C(0x12345678) &&
                              body.position_y == -INT32_C(0x1234567) &&
                              body.velocity_x == expected_x &&
                              body.velocity_y == expected_y,
                          "edge %u eighth %u flag %u height %d gives "
                          "(%" PRId32 ",%" PRId32 ")",
                          side, eighth, flag, (int)heights[h],
                          expected_x, expected_y);
                }
            }
        }
    }

    for (unsigned corner = 0; corner < 4; ++corner) {
        for (unsigned fa = 0; fa < 8; ++fa) {
            for (unsigned fb = 0; fb < 8; ++fb) {
                for (int height = -1; height <= 1; ++height) {
                    ArcadeSupportTerrain terrain = {0};
                    ArcadePlanarBody body = {0};
                    int32_t expected_x = 0;
                    int32_t expected_y = 0;
                    bool matches = false;

                    terrain.corner_bits = (uint8_t)(UINT8_C(1) << corner);
                    terrain.edge_height[corner] = (int16_t)height;
                    terrain.corner_height[corner] =
                        height > 0 ? INT16_MIN : INT16_MAX;
                    switch (corner) {
                    case 0: matches = fa < 4 && fb >= 4; break;
                    case 1: matches = fa >= 4 && fb >= 4; break;
                    case 2: matches = fa >= 4 && fb < 4; break;
                    case 3: matches = fa < 4 && fb < 4; break;
                    }
                    if (matches && height > 0) {
                        expected_x = corner == 0 || corner == 3
                                         ? push[fa]
                                         : -push[7 - fa];
                        expected_y = corner == 2 || corner == 3
                                         ? push[fb]
                                         : -push[7 - fb];
                    }
                    arcade_physics_apply_terrain_push(
                        &body, &terrain,
                        (int16_t)(20 * 8 + fa),
                        (int16_t)(21 * 8 + fb));
                    CHECK(body.velocity_x == expected_x &&
                              body.velocity_y == expected_y,
                          "corner %u eighths %u,%u height %d gives "
                          "(%" PRId32 ",%" PRId32 ")",
                          corner, fa, fb, height,
                          expected_x, expected_y);
                }
            }
        }
    }

    {
        ArcadeSupportTerrain terrain = {
            .corner_bits = UINT8_C(0xf0),
            .corner_height = {1, 1, 1, 1},
        };
        ArcadePlanarBody body = {7, 9, 11, 13};
        arcade_physics_apply_terrain_push(&body, &terrain, 0, 7);
        CHECK(body.position_x == 7 && body.position_y == 9 &&
                  body.velocity_x == 11 && body.velocity_y == 13,
              "corner bits 4..7 are ignored");
        arcade_physics_apply_terrain_push(&body, NULL, 0, 0);
        arcade_physics_apply_terrain_push(NULL, &terrain, 0, 0);
        CHECK(body.velocity_x == 11 && body.velocity_y == 13,
              "null terrain/body calls are no-ops");
    }

    {
        ArcadeSupportTerrain terrain = {
            .edge_flag = {1, 2, 0, 0},
            .edge_height = {1, 1, 0, 0},
            .corner_bits = UINT8_C(1) << 0,
            .corner_height = {INT16_MIN, 0, 0, 0},
        };
        ArcadePlanarBody body = {
            17, -23, INT32_MAX - INT32_C(0x1000),
            INT32_MIN + INT32_C(0x1000),
        };
        int32_t expected_x = test_wrap_add_i32(
            test_wrap_add_i32(body.velocity_x, push[0]), push[0]);
        int32_t expected_y = test_wrap_sub_i32(
            test_wrap_sub_i32(body.velocity_y, push[0]), push[0]);
        arcade_physics_apply_terrain_push(
            &body, &terrain, 20 * 8, 21 * 8 + 7);
        CHECK(body.position_x == 17 && body.position_y == -23 &&
                  body.velocity_x == expected_x &&
                  body.velocity_y == expected_y,
              "cardinal plus corner pushes accumulate in ROM order with "
              "32-bit wrapping");
    }
}

static void test_terrain_push_capture_vectors(void)
{
    ArcadeSupportTerrain terrain;
    ArcadePlanarBody body;

    puts("captured P1/P2/P3, UJ and Crest24 terrain pushes");
    terrain = (ArcadeSupportTerrain){
        .edge_flag = {1, 0, 0, 0},
        .edge_height = {3, 0, 0, 0},
    };
    body = (ArcadePlanarBody){0, 0, 239119, 60780};
    arcade_physics_apply_terrain_push(&body, &terrain, 504, 452);
    CHECK(body.velocity_x == 251407 && body.velocity_y == 60780,
          "P1 f2432 adds west +0x3000");

    terrain = (ArcadeSupportTerrain){
        .edge_flag = {0, 0, 0, 2},
        .edge_height = {0, 0, 0, 0},
    };
    body = (ArcadePlanarBody){0, 0, 119513, 24349};
    arcade_physics_apply_terrain_push(&body, &terrain, 562, 464);
    CHECK(body.velocity_x == 119513 && body.velocity_y == 24349,
          "P2 f2472 does not push across a zero-height south edge");

    terrain = (ArcadeSupportTerrain){
        .edge_flag = {0, 0, 1, 0},
        .edge_height = {0, 0, 6, 0},
    };
    body = (ArcadePlanarBody){0, 0, -239109, -62344};
    arcade_physics_apply_terrain_push(&body, &terrain, 390, 443);
    CHECK(body.velocity_x == -250373 && body.velocity_y == -62344,
          "P3 f2438 subtracts east 0x2c00");

    terrain = (ArcadeSupportTerrain){
        .edge_flag = {0, 0, 0, 2},
        .edge_height = {0, 0, 0, 1},
    };
    body = (ArcadePlanarBody){0, 0, 184115, 34237};
    arcade_physics_apply_terrain_push(&body, &terrain, 559, 464);
    CHECK(body.velocity_y == 46525,
          "UJ f2470 south fb0 adds 0x3000");
    body.velocity_y = 46525;
    arcade_physics_apply_terrain_push(&body, &terrain, 565, 466);
    CHECK(body.velocity_y == 56765,
          "UJ f2474 south fb2 adds 0x2800");
    body.velocity_y = 56765;
    arcade_physics_apply_terrain_push(&body, &terrain, 567, 467);
    CHECK(body.velocity_y == 65981,
          "UJ f2476 south fb3 adds 0x2400");

    terrain = (ArcadeSupportTerrain){
        .edge_flag = {2, 0, 0, 0},
        .edge_height = {1, 0, 0, 0},
    };
    body = (ArcadePlanarBody){0, 0, 110656, 124162};
    arcade_physics_apply_terrain_push(&body, &terrain, 425, 420);
    CHECK(body.velocity_x == 121920,
          "Crest24 f1874 west fa1 adds 0x2c00");
    body.velocity_x = 130368;
    arcade_physics_apply_terrain_push(&body, &terrain, 427, 422);
    CHECK(body.velocity_x == 139584,
          "Crest24 f1876 west fa3 adds 0x2400");

    terrain = (ArcadeSupportTerrain){
        .edge_flag = {0, 2, 0, 0},
        .edge_height = {0, 3, 0, 0},
    };
    body = (ArcadePlanarBody){0, 0, 148032, 141058};
    arcade_physics_apply_terrain_push(&body, &terrain, 434, 428);
    CHECK(body.velocity_y == 131842,
          "Crest24 airborne f1882 north fb4 subtracts 0x2400");
    terrain.edge_height[1] = 4;
    body.velocity_y = -131842;
    arcade_physics_apply_terrain_push(&body, &terrain, 436, 428);
    CHECK(body.velocity_y == -141058,
          "Crest24 airborne f1884 retains the north push");
}

static void test_terrain_push_body_order(void)
{
    const ArcadeSupportTerrain terrain = {
        .edge_flag = {1, 0, 0, 0},
        .edge_height = {1, 0, 0, 0},
    };
    const ArcadePlanarStep step = {.drag_mode = ARCADE_DRAG_DEFAULT};
    ArcadePlanarBody body;

    puts("terrain push precedes the grounded-only finish pass");
    body = (ArcadePlanarBody){0};
    arcade_physics_apply_terrain_push(&body, &terrain, 20 * 8, 21 * 8);
    arcade_physics_finish_planar_body(
        &body, &step, ARCADE_SUPPORT_GROUNDED);
    CHECK(body.velocity_x == INT32_C(0x2d3f),
          "grounded push is present before nonlinear drag");

    body = (ArcadePlanarBody){0};
    arcade_physics_apply_terrain_push(&body, &terrain, 20 * 8, 21 * 8);
    arcade_physics_finish_planar_body(&body, &step, ARCADE_SUPPORT_EDGE);
    CHECK(body.velocity_x == INT32_C(0x3000),
          "state 1 receives push but no grounded drag/slope");

    body = (ArcadePlanarBody){0};
    arcade_physics_apply_terrain_push(&body, &terrain, 20 * 8, 21 * 8);
    arcade_physics_finish_planar_body(
        &body, &step, ARCADE_SUPPORT_AIRBORNE);
    CHECK(body.velocity_x == INT32_C(0x3000),
          "state 2 receives push but no grounded drag/slope");
}

static void test_exact_support_capture_vectors(void)
{
    ArcadeSupportBodyInput input;
    ArcadeSupportBodyResult result;

    puts("exact P1/P2/P3 support vectors");
    input = support_input();
    input.vertical.position_z = INT32_C(1071824896);
    input.body_start_z = input.vertical.position_z;
    input.grounded_z = input.vertical.position_z;
    input.x_word = 63 * 8;
    input.y_word = 56 * 8 + 4;
    input.body_start_x_word = 62 * 8;
    input.body_start_y_word = 56 * 8;
    input.terrain.floor_z = 0;
    input.terrain.edge_flag[0] = 1;
    input.terrain.edge_height[0] = 3;
    input.memory.saved_mask = 0xa5;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 1 &&
              result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.memory.saved_mask == 1 &&
              result.memory.saved_grid_x == 63 &&
              result.memory.saved_grid_y == 56 &&
              result.vertical.velocity_z == -0x6000 &&
              result.vertical.position_z == INT32_C(1072021504),
          "P1 f2432 is 0->1 and the bit-0 hold lifts exactly three raw");

    input.memory = result.memory;
    input.vertical = (ArcadeVerticalBody){INT32_C(1071996928), -0x6000};
    input.body_start_z = INT32_C(1072021504);
    input.x_word = 63 * 8 + 4;
    input.y_word = 56 * 8 + 4;
    input.body_start_x_word = 63 * 8;
    input.body_start_y_word = 56 * 8;
    input.terrain = (ArcadeSupportTerrain){0};
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 0 &&
              result.resolver_memory.state == ARCADE_SUPPORT_AIRBORNE &&
              result.memory.state == ARCADE_SUPPORT_AIRBORNE &&
              result.vertical.position_z == INT32_C(1071996928) &&
              result.vertical.velocity_z == -0x6000,
          "P1 f2434 is 1->2 through the strict six-raw floor gap");

    input.memory = result.memory;
    input.vertical = (ArcadeVerticalBody){INT32_C(1071333376), -172032};
    input.body_start_z = INT32_C(1071505408);
    input.grounded_z = INT32_C(1071824896);
    input.terrain.floor_z = INT32_C(1071382528);
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.landed && result.landing_severity == 13 &&
              result.resolver_memory.state == ARCADE_SUPPORT_AIRBORNE &&
              result.memory.state == ARCADE_SUPPORT_GROUNDED &&
              result.vertical.position_z == INT32_C(1071382528) &&
              result.vertical.velocity_z == 0,
          "P1 f2446 lands on d4 with severity 13");

    input = support_input();
    input.x_word = 70 * 8 + 2;
    input.y_word = 58 * 8;
    input.body_start_x_word = 70 * 8;
    input.body_start_y_word = 57 * 8;
    input.terrain.floor_z = 0;
    input.terrain.edge_flag[3] = 2;
    input.terrain.edge_height[3] = 0;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 8 &&
              result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.memory.saved_grid_x == 70 &&
              result.memory.saved_grid_y == 58,
          "P2 f2472 enters state 1 on mask 8");
    input.memory = result.memory;
    input.vertical = (ArcadeVerticalBody){INT32_C(1071357952), -0x6000};
    input.body_start_z = INT32_C(1071382528);
    input.body_start_x_word = input.x_word;
    input.body_start_y_word = input.y_word;
    input.terrain.edge_height[3] = 1;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.vertical.position_z == INT32_C(1071423488),
          "P2 f2474 retains state 1 and lifts one raw");
    input.memory = result.memory;
    input.vertical = (ArcadeVerticalBody){INT32_C(1071382528), -0x6000};
    input.body_start_z = INT32_C(1071407104);
    input.x_word = 72 * 8;
    input.y_word = 58 * 8 + 5;
    input.body_start_x_word = 71 * 8;
    input.body_start_y_word = 58 * 8;
    input.terrain = (ArcadeSupportTerrain){
        .floor_z = INT32_C(1071382528),
    };
    result = arcade_physics_resolve_support_body(&input);
    CHECK(!result.landed && result.memory.state == ARCADE_SUPPORT_GROUNDED &&
              result.memory.saved_mask == 8 &&
              result.vertical.position_z == INT32_C(1071382528) &&
              result.vertical.velocity_z == 0,
          "P2 f2488 clears to state 0 without clearing the stale saved mask");

    input = support_input();
    input.vertical.position_z = INT32_C(1071923200);
    input.body_start_z = input.vertical.position_z;
    input.grounded_z = input.vertical.position_z;
    input.x_word = 48 * 8 + 6;
    input.y_word = 55 * 8 + 3;
    input.body_start_x_word = 49 * 8;
    input.body_start_y_word = 55 * 8;
    input.terrain.floor_z = INT32_C(1071382528);
    input.memory.saved_mask = 1;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 0 &&
              result.resolver_memory.state == ARCADE_SUPPORT_AIRBORNE &&
              result.memory.state == ARCADE_SUPPORT_AIRBORNE &&
              result.memory.saved_mask == 1 &&
              result.memory.saved_grid_x == 48 &&
              result.memory.saved_grid_y == 55,
          "P3 f2438 is direct 0->2 at a 0x84000 floor gap");
    input.memory = result.memory;
    input.vertical = (ArcadeVerticalBody){INT32_C(1071259648), -172032};
    input.body_start_z = INT32_C(1071431680);
    input.grounded_z = INT32_C(1071923200);
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.landed && result.landing_severity == 16,
          "P3 f2450 lands with severity 16");
}

static void test_exact_support_rom_quirks(void)
{
    ArcadeSupportBodyInput input;
    ArcadeSupportBodyResult result;

    puts("support mask/contact/diagonal ROM quirks");
    input = support_input();
    input.x_word = 10 * 8;
    input.y_word = 10 * 8;
    input.body_start_x_word = 10 * 8;
    input.body_start_y_word = 10 * 8;
    input.terrain.floor_z = INT32_C(0x3fdc0000);
    input.terrain.edge_flag[0] = 1;
    input.terrain.edge_height[0] = 3;
    input.memory.saved_mask = 0x80;
    input.memory.surface_tag = 1;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 1 &&
              result.memory.state == ARCADE_SUPPORT_GROUNDED &&
              result.memory.saved_mask == 0x80,
          "a disallowed nonzero $58 mask preserves state and saved mask");

    input.memory.state = ARCADE_SUPPORT_EDGE;
    input.memory.saved_mask = 1;
    input.memory.saved_grid_x = 10;
    input.memory.saved_grid_y = 10;
    input.vertical.position_z = INT32_C(0x3fdc0000);
    input.body_start_z = input.vertical.position_z;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.memory.saved_mask == 1 &&
              result.vertical.position_z == INT32_C(0x3fdf0000),
          "disallowed nonzero $58 still scans a pre-existing state-1 mask");

    input = support_input();
    input.memory.saved_mask = 0x80;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 0 && result.memory.saved_mask == 0x80,
          "a true zero mask does not clear stale $37");

    input = support_input();
    input.memory.state = ARCADE_SUPPORT_EDGE;
    input.memory.saved_mask = UINT8_C(1) << 4;
    input.memory.saved_grid_x = 9;
    input.memory.saved_grid_y = 10;
    input.memory.surface_tag = 1;
    input.x_word = 10 * 8;
    input.y_word = 10 * 8 + 5;
    input.body_start_x_word = 10 * 8;
    input.body_start_y_word = 10 * 8;
    input.vertical.position_z = INT32_C(0x3fdc0000);
    input.body_start_z = input.vertical.position_z;
    input.terrain.edge_flag[1] = 1;
    input.terrain.edge_height[1] = 0;
    input.terrain.corner_height[0] = 3;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 2 &&
              result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.vertical.position_z == INT32_C(0x3fde0000),
          "bit 4 accepts abs delta-x 1 because its ROM -1 test is unreachable");

    input.memory.saved_mask = UINT8_C(1) << 5;
    input.memory.saved_grid_x = 9;
    input.memory.saved_grid_y = 10;
    input.vertical.position_z = INT32_C(0x3fdc0000);
    input.terrain.corner_height[1] = 3;
    input.terrain.floor_z = 0;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_AIRBORNE,
          "bit 5 rejects abs delta-x 1 and promotes when no candidate remains");

    input.memory.state = ARCADE_SUPPORT_EDGE;
    input.memory.saved_mask = UINT8_C(1) << 7;
    input.memory.saved_grid_x = 9;
    input.memory.saved_grid_y = 9;
    input.vertical = (ArcadeVerticalBody){INT32_C(0x3fdc0000), -0x6000};
    input.x_word = 10 * 8 + 2;
    input.y_word = 10 * 8 + 2;
    input.body_start_x_word = input.x_word;
    input.body_start_y_word = input.y_word;
    input.terrain.edge_flag[0] = 1;
    input.terrain.edge_height[0] = 0;
    input.terrain.corner_height[3] = 4;
    input.terrain.floor_z = 0;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.vertical.position_z == INT32_C(0x3fdf0000),
          "bit 7 keeps both already-absolute delta-1 axes and uses max distance");

    input = support_input();
    input.memory.state = ARCADE_SUPPORT_EDGE;
    input.memory.saved_mask = 1;
    input.memory.saved_grid_x = 8;
    input.memory.saved_grid_y = 10;
    input.x_word = 10 * 8;
    input.y_word = 10 * 8;
    input.body_start_x_word = input.x_word;
    input.body_start_y_word = input.y_word;
    input.terrain.edge_flag[0] = 1;
    input.terrain.edge_height[0] = 3;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.vertical.position_z == input.vertical.position_z,
          "an anchor delta of two preserves state 1 without scanning");

    input.memory.saved_grid_x = 9;
    input.terrain.floor_z = 0;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_AIRBORNE,
          "a cardinal saved bit with no eligible distance promotes to state 2");
}

static void test_exact_support_strict_boundaries(void)
{
    ArcadeSupportBodyInput input = support_input();
    ArcadeSupportBodyResult result;

    puts("strict six/eight-raw support boundaries");
    input.vertical.position_z = INT32_C(0x3fe20000);
    input.body_start_z = input.vertical.position_z;
    input.terrain.floor_z = INT32_C(0x3fdc0000);
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_GROUNDED,
          "exactly six raw clears to support without direct-air promotion");
    input.vertical.position_z += INT32_C(0x10000);
    input.body_start_z = input.vertical.position_z;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_AIRBORNE,
          "six raw plus one promotes directly to state 2");

    input = support_input();
    input.memory.state = ARCADE_SUPPORT_EDGE;
    input.memory.saved_mask = 1;
    input.memory.saved_grid_x = 10;
    input.memory.saved_grid_y = 10;
    input.x_word = 10 * 8;
    input.y_word = 10 * 8;
    input.body_start_x_word = input.x_word;
    input.body_start_y_word = input.y_word;
    input.terrain.edge_flag[0] = 1;
    input.terrain.edge_height[0] = 0;
    input.vertical.position_z = INT32_C(0x3fe40000);
    input.body_start_z = INT32_C(0x3fdc0000);
    input.terrain.floor_z = 0;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_EDGE,
          "exactly eight raw does not fire the late body-start gate");
    input.vertical.position_z += INT32_C(0x10000);
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.resolver_memory.state == ARCADE_SUPPORT_EDGE &&
              result.memory.state == ARCADE_SUPPORT_AIRBORNE,
          "eight raw plus one fires the late body-start gate");
}

static void test_exact_support_mask_boundaries(void)
{
    ArcadeSupportTerrain terrain = {0};
    ArcadeSupportBodyInput input;
    ArcadeSupportBodyResult result;

    puts("full cardinal/diagonal mask boundaries");
    for (int side = 0; side < 4; ++side) {
        terrain.edge_flag[side] = 1;
        terrain.edge_height[side] = 0;
    }
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 3, 10 * 8 + 4,
              10 * 8 + 4, 10 * 8 + 4) == 1,
          "west alone owns fa=3");
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 4, 10 * 8 + 5,
              10 * 8 + 4, 10 * 8 + 4) == 2,
          "north alone owns fb=5");
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 5, 10 * 8 + 4,
              10 * 8 + 4, 10 * 8 + 4) == 4,
          "east alone owns fa=5");
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 4, 10 * 8 + 3,
              10 * 8 + 4, 10 * 8 + 4) == 8,
          "south alone owns fb=3");
    terrain.edge_height[0] = -1;
    CHECK((arcade_physics_support_edge_mask(
               &terrain, 10 * 8 + 3, 10 * 8 + 4,
               10 * 8 + 4, 10 * 8 + 4) & 1) == 0,
          "cardinal height -1 is excluded");
    terrain.edge_height[0] = 4;
    CHECK((arcade_physics_support_edge_mask(
               &terrain, 10 * 8 + 3, 10 * 8 + 4,
               10 * 8 + 4, 10 * 8 + 4) & 1) == 0,
          "cardinal height 4 is excluded");
    terrain = (ArcadeSupportTerrain){
        .corner_bits = 0x0f,
        .corner_height = {3, 3, 3, 3},
    };
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 3, 10 * 8 + 5,
              9 * 8, 11 * 8) == 0x10,
          "north-west diagonal constructs bit 4");
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 5, 10 * 8 + 5,
              11 * 8, 11 * 8) == 0x20,
          "north-east diagonal constructs bit 5");
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 5, 10 * 8 + 3,
              11 * 8, 9 * 8) == 0x40,
          "south-east diagonal constructs bit 6");
    CHECK(arcade_physics_support_edge_mask(
              &terrain, 10 * 8 + 3, 10 * 8 + 3,
              9 * 8, 9 * 8) == 0x80,
          "south-west diagonal constructs bit 7");
    terrain.corner_height[0] = 4;
    CHECK((arcade_physics_support_edge_mask(
               &terrain, 10 * 8 + 3, 10 * 8 + 5,
               9 * 8, 11 * 8) & 0x10) == 0,
          "diagonal height 4 is excluded");
    terrain.corner_height[0] = -20;
    CHECK((arcade_physics_support_edge_mask(
               &terrain, 10 * 8 + 3, 10 * 8 + 5,
               9 * 8, 11 * 8) & 0x10) != 0,
          "diagonal masks deliberately have no lower height bound");

    input = support_input();
    input.memory.surface_tag = 0x12;
    input.x_word = 10 * 8;
    input.y_word = 10 * 8;
    input.body_start_x_word = input.x_word;
    input.body_start_y_word = input.y_word;
    input.body_start_z = input.vertical.position_z - INT32_C(0x90000);
    input.terrain.floor_z = 0;
    input.terrain.edge_flag[0] = 1;
    input.terrain.edge_height[0] = 0;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.memory.saved_mask == 1,
          "allowed nonzero $58=0x12 adopts the mask but suppresses the late gate");

    input = support_input();
    input.memory.state = ARCADE_SUPPORT_EDGE;
    input.memory.saved_mask = 1;
    input.memory.saved_grid_x = 10;
    input.memory.saved_grid_y = 10;
    input.memory.surface_tag = 1;
    input.x_word = 10 * 8 + 4;
    input.y_word = 10 * 8 + 5;
    input.body_start_x_word = input.x_word;
    input.body_start_y_word = input.y_word;
    input.terrain.floor_z = 0;
    input.terrain.edge_flag[0] = 1;
    input.terrain.edge_height[0] = 5;
    input.terrain.edge_flag[1] = 1;
    input.terrain.edge_height[1] = 0;
    result = arcade_physics_resolve_support_body(&input);
    CHECK(result.edge_mask == 2 &&
              result.memory.state == ARCADE_SUPPORT_EDGE &&
              result.vertical.position_z ==
                  input.vertical.position_z + INT32_C(0x10000),
          "saved cardinal distance 4 reads table index 4 value 4");
}

static void check_stun_envelope(uint8_t severity,
                                const uint8_t *expected_levels,
                                unsigned expected_bodies)
{
    ArcadeStunState stun = {0};

    CHECK(arcade_physics_add_stun(&stun, severity),
          "severity %u remains recoverable", (unsigned)severity);
    CHECK(stun.active && stun.level == 0 && stun.target == severity,
          "severity %u landing installs active {0,%u} without stepping",
          (unsigned)severity, (unsigned)severity);
    CHECK(arcade_physics_stun_visible_bodies(&stun) == expected_bodies,
          "severity %u has the exact %u following-body envelope",
          (unsigned)severity, expected_bodies);
    for (unsigned body = 0; body < expected_bodies; ++body) {
        ArcadePlanarBody authority = {0};
        const uint8_t expected_target =
            body < severity ? (uint8_t)(severity - body) : 0;
        const int32_t expected_impulse =
            INT32_C(11) * (31 - expected_levels[body]) * 8;

        CHECK(stun.active && stun.level == expected_levels[body] &&
                  stun.target == expected_target,
              "severity %u body %u enters at {%u,%u}",
              (unsigned)severity, body + 1,
              (unsigned)expected_levels[body],
              (unsigned)expected_target);
        arcade_physics_apply_input(&authority, 8, 0, 1,
                                   (int8_t)stun.level);
        CHECK(authority.velocity_x == expected_impulse &&
                  authority.velocity_y == 0,
              "severity %u body %u uses counter %u input authority",
              (unsigned)severity, body + 1,
              (unsigned)expected_levels[body]);
        arcade_physics_step_stun(&stun);
    }
    CHECK(!stun.active && stun.level == 0 && stun.target == 0,
          "severity %u clears only after the last recovery body",
          (unsigned)severity);
}

static void test_stun_golden_vectors(void)
{
    static const uint8_t severity0_levels[] = {0, 1};
    static const uint8_t severity13_levels[] = {
        0, 1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1,
    };
    static const uint8_t severity15_levels[] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 7, 6, 5, 4, 3, 2, 1,
    };

    puts("landing severity and stun-byte golden vectors");
    CHECK(arcade_physics_landing_severity(1071874048,
                                          1071382528) == 15,
          "se32 Q16 drop 491520 yields integer severity 15");
    CHECK(arcade_physics_landing_severity(1071824896,
                                          1071382528) == 13,
          "se48 Q16 drop 442368 yields integer severity 13");
    check_stun_envelope(0, severity0_levels, 2);
    check_stun_envelope(13, severity13_levels, 14);
    check_stun_envelope(15, severity15_levels, 16);
    {
        ArcadeStunState relanding = {3, 4, true};
        const bool was_active = relanding.active;
        CHECK(arcade_physics_add_stun(&relanding, 1),
              "an active severity-one re-landing remains recoverable");
        arcade_physics_finish_stun_body(&relanding, true, was_active);
        CHECK(relanding.active && relanding.level == 4 &&
                  relanding.target == 4,
              "active {3,4} plus severity one tail-steps to {4,4}");
    }
    {
        ArcadeStunState relanding = {3, 4, true};
        const bool was_active = relanding.active;
        CHECK(arcade_physics_add_stun(&relanding, 0),
              "an active severity-zero re-landing remains recoverable");
        arcade_physics_finish_stun_body(&relanding, true, was_active);
        CHECK(relanding.active && relanding.level == 4 &&
                  relanding.target == 3,
              "active {3,4} plus severity zero tail-steps to {4,3}");
    }
    CHECK(!arcade_physics_add_stun(&(ArcadeStunState){0}, 64),
          "severity 64 crosses the exact midpoint crash boundary");
}

static void test_loss_of_control_input(void)
{
    ArcadePlanarBody normal = {0, 0, 0, 0};
    ArcadePlanarBody reduced = {0, 0, 0, 0};

    puts("loss-of-control input scaling");
    arcade_physics_apply_input(&normal, 8, 0, 0, 0);
    arcade_physics_apply_input(&reduced, 8, 0, 1, 15);
    CHECK(normal.velocity_x == 2816,
          "normal trackball impulse is delta times 0x160");
    CHECK(reduced.velocity_x == 1408,
          "state 1 quantizes and halves input at counter 15");
}

static void test_diagonal_confinement(void)
{
    const ArcadePlanarStep airborne = {.airborne = true};
    ArcadePlanarBody body;
    int32_t previous_x;
    int32_t previous_y;

    puts("global diagonal confinement");
    body = (ArcadePlanarBody){
        17391083, 27085278, -97973, 74540,
    };
    arcade_physics_planar_step(&body, &airborne);
    CHECK(body.position_x == 17379366 && body.position_y == 27073561 &&
              body.velocity_x == 74540 && body.velocity_y == -97973,
          "aA matches the bit-exact MAME position and velocity swap");

    body = (ArcadePlanarBody){
        17849833, 27401946, -98832, 85862,
    };
    arcade_physics_planar_step(&body, &airborne);
    CHECK(body.position_x == 17843348 && body.position_y == 27395461 &&
              body.velocity_x == 85862 && body.velocity_y == -98832,
          "aB matches the bit-exact MAME position and velocity swap");

    {
        ArcadePlanarBody expected = {
            17391083, 27085278, -97973, 74540,
        };
        const ArcadePlanarStep grounded = {0};
        body = expected;
        arcade_physics_integrate(&expected);
        CHECK(arcade_physics_apply_confinement(
                  &expected, 17391083, 27085278),
              "the grounded ordering fixture reaches the upper boundary");
        arcade_physics_apply_drag(&expected, ARCADE_DRAG_DEFAULT);
        arcade_physics_planar_step(&body, &grounded);
        CHECK(body.position_x == expected.position_x &&
                  body.position_y == expected.position_y &&
                  body.velocity_x == expected.velocity_x &&
                  body.velocity_y == expected.velocity_y,
              "grounded confinement runs after integration and before drag");
    }

    previous_x = INT32_C(100) * INT32_C(0x10000);
    previous_y = INT32_C(248) * INT32_C(0x10000) + INT32_C(0xffff);
    body = (ArcadePlanarBody){previous_x, previous_y, 0, 1};
    arcade_physics_planar_step(&body, &airborne);
    CHECK(body.position_x == previous_x && body.position_y == previous_y &&
              body.velocity_x == 1 && body.velocity_y == 0,
          "upper crossing from strip word 284 to 285 preserves old normal");

    previous_x = INT32_C(100) * INT32_C(0x10000) + INT32_C(0xffff);
    previous_y = -INT32_C(32) * INT32_C(0x10000);
    body = (ArcadePlanarBody){previous_x, previous_y, 1, 0};
    arcade_physics_planar_step(&body, &airborne);
    CHECK(body.position_x == previous_x && body.position_y == previous_y &&
              body.velocity_x == 0 && body.velocity_y == 1,
          "lower crossing from strip word 4 to 3 preserves old normal");

    body = (ArcadePlanarBody){
        INT32_C(100) * INT32_C(0x10000),
        -INT32_C(32) * INT32_C(0x10000), 1, 0,
    };
    CHECK(!arcade_physics_apply_confinement(&body, 7, 9) &&
              body.velocity_x == 1 && body.velocity_y == 0,
          "inclusive lower strip word 4 does not hit");
    body = (ArcadePlanarBody){
        INT32_C(100) * INT32_C(0x10000),
        INT32_C(248) * INT32_C(0x10000), 0, 1,
    };
    CHECK(!arcade_physics_apply_confinement(&body, 7, 9) &&
              body.velocity_x == 0 && body.velocity_y == 1,
          "inclusive upper strip word 284 does not hit");
    body = (ArcadePlanarBody){
        INT32_C(100) * INT32_C(0x10000),
        INT32_C(249) * INT32_C(0x10000), 1, 0,
    };
    CHECK(!arcade_physics_apply_confinement(&body, 7, 9),
          "an outside body moving inward is not reflected");

    body = (ArcadePlanarBody){
        INT32_C(100) * INT32_C(0x10000),
        INT32_C(249) * INT32_C(0x10000),
        INT32_MAX - 2, INT32_MAX,
    };
    CHECK(arcade_physics_apply_confinement(&body, 123, 456) &&
              body.position_x == 121 && body.position_y == 454 &&
              body.velocity_x == INT32_MAX &&
              body.velocity_y == INT32_MAX - 2,
          "tangent uses wrapped velocity sum before arithmetic shift");
}

int main(void)
{
    test_approx_norm_and_cap();
    test_drag_modes();
    test_live_mame_flat_trace();
    test_slope_and_gravity();
    test_height_fall_rule();
    test_support_transaction_golden_vectors();
    test_terrain_push_exhaustive();
    test_terrain_push_capture_vectors();
    test_terrain_push_body_order();
    test_exact_support_capture_vectors();
    test_exact_support_rom_quirks();
    test_exact_support_strict_boundaries();
    test_exact_support_mask_boundaries();
    test_stun_golden_vectors();
    test_loss_of_control_input();
    test_diagonal_confinement();
    if (failures != 0) {
        fprintf(stderr, "%d arcade physics test(s) failed\n", failures);
        return 1;
    }
    puts("arcade physics tests passed");
    return 0;
}
