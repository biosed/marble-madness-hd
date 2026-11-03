#include "arcade_physics.h"

#include <inttypes.h>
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
    CHECK(vertical.position_z == 0x0fe000 &&
              vertical.velocity_z == -0x8000,
          "vertical air step integrates before exact arcade gravity");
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

int main(void)
{
    test_approx_norm_and_cap();
    test_drag_modes();
    test_live_mame_flat_trace();
    test_slope_and_gravity();
    test_loss_of_control_input();
    if (failures != 0) {
        fprintf(stderr, "%d arcade physics test(s) failed\n", failures);
        return 1;
    }
    puts("arcade physics tests passed");
    return 0;
}
