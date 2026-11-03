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
