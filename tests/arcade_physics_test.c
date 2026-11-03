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
    test_support_transaction_golden_vectors();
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
