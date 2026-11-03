#include "native_arcade_stream.h"
#include "native_course_dynamic.h"

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static int failures;

#define CHECK(condition, ...)                                               \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "FAIL: ");                                    \
            fprintf(stderr, __VA_ARGS__);                                   \
            fputc('\n', stderr);                                            \
            ++failures;                                                     \
        }                                                                   \
    } while (0)

static NativeArcadeStreamSpec wide_spec(uint8_t selector)
{
    NativeArcadeStreamSpec spec = {
        -1000, 2000, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN, selector,
    };
    return spec;
}

static NativeArcadeStreamPlayer eligible_player(void)
{
    NativeArcadeStreamPlayer player;

    memset(&player, 0, sizeof(player));
    player.present = true;
    player.active_byte = 1;
    player.state_byte = 0;
    player.mode_byte = 0;
    return player;
}

static NativeArcadeStreamController controller_at(
    const NativeArcadeStreamSpec *spec, int16_t axis)
{
    NativeArcadeStreamController controller;

    native_arcade_stream_power_on(&controller);
    CHECK(native_arcade_stream_setup(
              &controller, spec, axis, NATIVE_ARCADE_STREAM_CLEAR_COUNTER),
          "controller setup succeeds");
    return controller;
}

static NativeArcadeStreamPlan plan_for_progress(
    NativeArcadeStreamController controller,
    const NativeArcadeStreamSpec *spec,
    int16_t progress)
{
    NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT] = {
        eligible_player(), {0},
    };
    NativeArcadeStreamPlan plan;

    controller.prior[0].valid = true;
    controller.prior[0].progress = progress;
    CHECK(native_arcade_stream_prepare(&controller, spec, players, &plan),
          "prepare progress %d", progress);
    return plan;
}

static void test_portable_conversions(void)
{
    puts("portable signed conversions");
    CHECK(native_arcade_stream_q8_to_high(0) == 0, "zero Q24.8");
    CHECK(native_arcade_stream_q8_to_high(7) == 0, "+7 floors to zero");
    CHECK(native_arcade_stream_q8_to_high(8) == 1, "+8 becomes one");
    CHECK(native_arcade_stream_q8_to_high(-1) == -1, "-1 floors to -1");
    CHECK(native_arcade_stream_q8_to_high(-7) == -1, "-7 floors to -1");
    CHECK(native_arcade_stream_q8_to_high(-8) == -1, "-8 becomes -1");
    CHECK(native_arcade_stream_q8_to_high(-9) == -2, "-9 floors to -2");
    CHECK(native_arcade_stream_q8_to_high(INT32_MIN) == 0,
          "INT32_MIN floor conversion wraps its signed high word portably");

    CHECK(native_arcade_stream_native_z_q8_to_raw_high(
              0, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN) == 0x4000,
          "native Z zero maps to raw 0x4000");
    CHECK(native_arcade_stream_native_z_q8_to_raw_high(
              -1, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN) == 0x3fff,
          "negative fractional Z floors below the origin");
    CHECK(native_arcade_stream_native_z_q8_to_raw_high(
              -9, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN) == 0x3ffe,
          "negative Z boundary uses floor arithmetic");
    CHECK(native_arcade_stream_raw_z_high_to_native_q8(
              0x3ffa, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN) == -48,
          "Beginner raw Z high converts back to its Q24.8 lower boundary");

    CHECK(native_arcade_stream_high_to_cell(-9) == -2,
          "negative high word floors to trigger cell -2");
    CHECK(native_arcade_stream_high_to_subcell(-9) == 7,
          "negative high word retains modulo-eight subcell");
    CHECK(native_arcade_stream_high_to_cell(-1) == -1 &&
              native_arcade_stream_high_to_subcell(-1) == 7,
          "-1 high word is cell -1/subcell 7");
}

static void test_projection_vectors_and_special_gate(void)
{
    NativeArcadeStreamPlayer player = eligible_player();
    NativeArcadeStreamProjection projection;

    puts("MAME projection vectors and special-Z gate");
    player.x_high = 140;
    player.y_high = 140;
    player.z_high = 16384;
    projection = native_arcade_stream_project_player(&player, -16144);
    CHECK(projection.valid && projection.cross_axis == 136 &&
              projection.progress == 184,
          "Practice MAME vector is 184 (got %d)", projection.progress);

    player.x_high = 220;
    player.y_high = 108;
    player.z_high = 16378;
    projection = native_arcade_stream_project_player(&player, -16152);
    CHECK(projection.cross_axis == 24 && projection.progress == 146,
          "Beginner MAME vector is 146 (got %d)", projection.progress);

    player.x_high = 101;
    player.y_high = 100;
    player.z_high = 1000;
    player.projection_byte = 0x2f;
    player.velocity_x_q19 = 0x4001;
    projection = native_arcade_stream_project_player(&player, 0);
    CHECK(projection.progress == 986,
          "special gate adds exactly two raw Z units");
    player.projection_byte = 0x30;
    CHECK(native_arcade_stream_project_player(&player, 0).progress == 986,
          "projection byte 0x30 enables the gate");
    player.projection_byte = 0x31;
    player.velocity_x_q19 = -0x4001;
    CHECK(native_arcade_stream_project_player(&player, 0).progress == 986,
          "negative velocity uses 68010 signed absolute value");
    player.velocity_x_q19 = 0x4000;
    CHECK(native_arcade_stream_project_player(&player, 0).progress == 984,
          "special velocity comparison is strict at equality");
    player.velocity_x_q19 = INT32_MIN;
    CHECK(native_arcade_stream_project_player(&player, 0).progress == 984,
          "68010 abs(INT32_MIN) wraps negative without C abs UB");
    player.velocity_x_q19 = 0x4001;
    player.x_high = 100;
    CHECK(native_arcade_stream_project_player(&player, 0).progress == 984,
          "even X high disables the special gate");
    player.x_high = 101;
    player.projection_byte = 0x2e;
    CHECK(native_arcade_stream_project_player(&player, 0).progress == 984,
          "other projection bytes disable the special gate");
}

static void test_eligibility_and_selectors(void)
{
    NativeArcadeStreamPlayer player = eligible_player();
    NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT] = {
        eligible_player(), eligible_player(),
    };
    NativeArcadeStreamSpec min_spec = wide_spec(NATIVE_ARCADE_STREAM_SELECT_MIN);
    NativeArcadeStreamSpec max_spec = wide_spec(NATIVE_ARCADE_STREAM_SELECT_MAX);
    NativeArcadeStreamController controller = controller_at(&min_spec, 0);
    NativeArcadeStreamPlan plan;
    static const uint8_t allowed[] = {0, 1, 3, 4, 5};
    size_t i;

    puts("eligibility matrix and two-player selectors");
    for (i = 0; i < COUNT(allowed); ++i) {
        player.state_byte = allowed[i];
        CHECK(native_arcade_stream_player_eligible(&player),
              "state %u is eligible", allowed[i]);
    }
    player.state_byte = 2;
    CHECK(!native_arcade_stream_player_eligible(&player),
          "state 2 is not eligible");
    player.state_byte = 6;
    CHECK(!native_arcade_stream_player_eligible(&player),
          "state 6 is not eligible");
    player.state_byte = 0;
    player.active_byte = 0;
    CHECK(!native_arcade_stream_player_eligible(&player),
          "active byte must equal one");
    player.active_byte = 1;
    player.present = false;
    CHECK(!native_arcade_stream_player_eligible(&player),
          "missing player is ineligible");
    player.present = true;
    player.mode_byte = 2;
    player.conditional_long = 0;
    CHECK(!native_arcade_stream_player_eligible(&player),
          "mode two requires a strictly positive conditional long");
    player.conditional_long = -1;
    CHECK(!native_arcade_stream_player_eligible(&player),
          "negative conditional long is ineligible");
    player.conditional_long = 1;
    CHECK(native_arcade_stream_player_eligible(&player),
          "positive conditional long is eligible");

    controller.prior[0] = (NativeArcadeStreamProjection){0, 40, true};
    controller.prior[1] = (NativeArcadeStreamProjection){0, 200, true};
    CHECK(native_arcade_stream_prepare(
              &controller, &min_spec, players, &plan),
          "minimum selector prepare");
    CHECK(plan.selected_player == 0 && plan.selected_progress == 40,
          "Practice/Beginner select minimum eligible progress");
    CHECK(native_arcade_stream_prepare(
              &controller, &max_spec, players, &plan),
          "maximum selector prepare");
    CHECK(plan.selected_player == 1 && plan.selected_progress == 200,
          "level 4 selects maximum eligible progress");
    players[1].state_byte = 2;
    CHECK(native_arcade_stream_prepare(
              &controller, &max_spec, players, &plan) &&
              plan.selected_player == 0,
          "maximum selector excludes an ineligible second player");
}

static void test_positive_thresholds(void)
{
    NativeArcadeStreamSpec spec = wide_spec(NATIVE_ARCADE_STREAM_SELECT_MIN);
    NativeArcadeStreamController controller = controller_at(&spec, 0);
    NativeArcadeStreamPlan plan;

    puts("positive thresholds and retained speed");
    plan = plan_for_progress(controller, &spec, 23);
    CHECK(plan.next.speed == 4 && plan.next.axis == 4,
          "progress 23 selects speed four");
    plan = plan_for_progress(controller, &spec, 24);
    CHECK(plan.next.speed == 2 && plan.next.axis == 2,
          "progress 24 selects speed two");
    plan = plan_for_progress(controller, &spec, 55);
    CHECK(plan.next.speed == 2, "progress 55 retains speed-two band");

    controller.active = true;
    controller.direction = 1;
    controller.speed = 4;
    plan = plan_for_progress(controller, &spec, 56);
    CHECK(plan.next.speed == 4, "progress 56 retains prior speed");
    plan = plan_for_progress(controller, &spec, 72);
    CHECK(plan.next.speed == 4, "progress 72 retains prior speed");
    plan = plan_for_progress(controller, &spec, 73);
    CHECK(plan.next.speed == 1, "progress 73 selects speed one");
    plan = plan_for_progress(controller, &spec, 88);
    CHECK(plan.next.active, "progress 88 does not stop positive motion");
    plan = plan_for_progress(controller, &spec, 89);
    CHECK(!plan.next.active, "progress 89 stops after accepted motion");

    controller.active = false;
    controller.direction = -1;
    controller.speed = 0;
    plan = plan_for_progress(controller, &spec, 56);
    CHECK(plan.movement_attempted && !plan.movement_accepted &&
              !plan.next.active && plan.next.direction == -1 &&
              plan.next.speed == 0 && plan.next.axis == 0 &&
              plan.next.phase == 0,
          "inactive progress 56 attempts zero change without storing direction");
    plan = plan_for_progress(controller, &spec, 71);
    CHECK(plan.movement_attempted && !plan.movement_accepted &&
              !plan.next.active && plan.next.direction == -1 &&
              plan.next.speed == 0 && plan.next.axis == 0,
          "inactive progress 71 retains zero speed and prior direction");
    plan = plan_for_progress(controller, &spec, 72);
    CHECK(!plan.movement_attempted,
          "inactive controller does not enter at exact low dead band");
}

static void test_negative_thresholds(void)
{
    NativeArcadeStreamSpec spec = wide_spec(NATIVE_ARCADE_STREAM_SELECT_MIN);
    NativeArcadeStreamController controller = controller_at(&spec, 0);
    NativeArcadeStreamPlan plan;

    puts("negative thresholds and retained speed");
    plan = plan_for_progress(controller, &spec, 217);
    CHECK(plan.next.speed == 4 && plan.next.axis == -4,
          "progress 217 selects negative speed four");
    plan = plan_for_progress(controller, &spec, 216);
    CHECK(plan.next.speed == 2 && plan.next.axis == -2,
          "progress 216 selects negative speed two");
    plan = plan_for_progress(controller, &spec, 185);
    CHECK(plan.next.speed == 2, "progress 185 selects speed two");

    controller.active = true;
    controller.direction = -1;
    controller.speed = 4;
    plan = plan_for_progress(controller, &spec, 184);
    CHECK(plan.next.speed == 4, "progress 184 retains prior speed");
    plan = plan_for_progress(controller, &spec, 168);
    CHECK(plan.next.speed == 4, "progress 168 retains prior speed");
    plan = plan_for_progress(controller, &spec, 167);
    CHECK(plan.next.speed == 1, "progress 167 selects speed one");
    plan = plan_for_progress(controller, &spec, 152);
    CHECK(plan.next.active, "progress 152 does not stop negative motion");
    plan = plan_for_progress(controller, &spec, 151);
    CHECK(!plan.next.active, "progress 151 stops after accepted motion");

    controller.active = false;
    controller.direction = 1;
    controller.speed = 0;
    plan = plan_for_progress(controller, &spec, 169);
    CHECK(plan.movement_attempted && !plan.movement_accepted &&
              !plan.next.active && plan.next.direction == 1 &&
              plan.next.speed == 0 && plan.next.axis == 0 &&
              plan.next.phase == 0,
          "inactive progress 169 attempts zero change without storing direction");
    plan = plan_for_progress(controller, &spec, 184);
    CHECK(plan.movement_attempted && !plan.movement_accepted &&
              !plan.next.active && plan.next.direction == 1 &&
              plan.next.speed == 0 && plan.next.axis == 0,
          "inactive progress 184 retains zero speed and prior direction");
    plan = plan_for_progress(controller, &spec, 168);
    CHECK(!plan.movement_attempted,
          "inactive controller does not enter at exact high dead band");
}

static void test_phase_dirty_and_fallback(void)
{
    NativeArcadeStreamSpec spec = wide_spec(NATIVE_ARCADE_STREAM_SELECT_MIN);
    NativeArcadeStreamController controller = controller_at(&spec, 0);
    NativeArcadeStreamPlayer absent[NATIVE_ARCADE_STREAM_PLAYER_COUNT] = {{0}};
    NativeArcadeStreamPlan plan;

    puts("phase, sticky dirty, and fallback");
    controller.active = true;
    controller.direction = 1;
    controller.speed = 1;
    controller.phase = 7;
    controller.prior[0] = (NativeArcadeStreamProjection){0, 72, true};
    plan = plan_for_progress(controller, &spec, 72);
    CHECK(plan.phase_boundary_crossed && plan.next.phase == 8 &&
              plan.next.playfield_dirty,
          "phase 7->8 marks the playfield dirty");
    CHECK(native_arcade_stream_commit(&controller, &plan),
          "commit dirty phase plan");
    native_arcade_stream_acknowledge_dirty(&controller);
    plan = plan_for_progress(controller, &spec, 72);
    CHECK(!plan.phase_boundary_crossed && !plan.next.playfield_dirty,
          "phase 8->9 stays clean after acknowledgment");
    controller.phase = 511;
    controller.playfield_dirty = false;
    plan = plan_for_progress(controller, &spec, 72);
    CHECK(plan.next.phase == 0 && plan.phase_boundary_crossed,
          "phase wraps modulo 512 and dirties its coarse cell");

    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = 1;
    controller.speed = 2;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan),
          "positive fallback prepare");
    CHECK(plan.used_fallback && plan.selected_progress == 56 &&
              plan.next.axis == 2 && plan.next.fallback_target == 58,
          "speed-two positive fallback synthesizes 56 then advances it");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = -1;
    controller.speed = 2;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan),
          "negative fallback prepare");
    CHECK(plan.selected_progress == 184 && plan.next.axis == -2 &&
              plan.next.fallback_target == 182,
          "speed-two negative fallback synthesizes 184 then retreats it");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = -1;
    controller.speed = 4;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 216 && plan.next.speed == 2 &&
              plan.next.fallback_target == 214,
          "speed-four negative fallback target 216 obeys the strict edge");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = 1;
    controller.speed = 4;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 24 && plan.next.speed == 2 &&
              plan.next.fallback_target == 26,
          "speed-four fallback target 24 obeys the strict threshold edge");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = 1;
    controller.speed = 1;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 72 &&
              plan.next.fallback_target == 73,
          "default positive fallback synthesizes 72 and advances");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = -1;
    controller.speed = 1;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 168 &&
              plan.next.fallback_target == 167,
          "default negative fallback synthesizes 168 and retreats");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = 1;
    controller.speed = 2;
    controller.fallback_target = 60;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 60 &&
              plan.next.fallback_target == 62,
          "existing nonzero fallback is consumed and updated");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = 1;
    controller.speed = 1;
    controller.fallback_target = 88;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 88 && plan.next.active &&
              plan.next.fallback_target == 89 &&
              native_arcade_stream_commit(&controller, &plan),
          "positive fallback advances through exact stop threshold 88");
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 89 && !plan.next.active &&
              plan.next.fallback_target == 90 &&
              native_arcade_stream_commit(&controller, &plan),
          "positive fallback updates and independently stops above 88");
    controller = controller_at(&spec, 0);
    controller.active = true;
    controller.direction = -1;
    controller.speed = 1;
    controller.fallback_target = 152;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 152 && plan.next.active &&
              plan.next.fallback_target == 151 &&
              native_arcade_stream_commit(&controller, &plan),
          "negative fallback advances through exact stop threshold 152");
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.selected_progress == 151 && !plan.next.active &&
              plan.next.fallback_target == 150 &&
              native_arcade_stream_commit(&controller, &plan),
          "negative fallback updates and independently stops below 152");
    {
        NativeArcadeStreamSpec fixed_spec = {
            0, 0, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
            NATIVE_ARCADE_STREAM_SELECT_MIN,
        };
        controller = controller_at(&fixed_spec, 0);
        controller.active = true;
        controller.direction = 1;
        controller.speed = 2;
        CHECK(native_arcade_stream_prepare(
                  &controller, &fixed_spec, absent, &plan) &&
                  plan.bound_rejected &&
                  plan.next.fallback_target == 56 && !plan.next.active,
              "rejected movement retains the synthesized fallback target");
    }

    controller = controller_at(&spec, 0);
    controller.fallback_target = 123;
    plan = plan_for_progress(controller, &spec, 23);
    CHECK(plan.next.fallback_target == 0,
          "a real eligible projection clears fallback before movement");
    controller = controller_at(&spec, 0);
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, absent, &plan) &&
              plan.polled && !plan.movement_attempted,
          "no eligible player while inactive performs no movement");
}

static void test_inclusive_bounds_and_signed_sectors(void)
{
    NativeArcadeStreamSpec spec = {
        10, 4, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
        NATIVE_ARCADE_STREAM_SELECT_MIN,
    };
    NativeArcadeStreamController controller = controller_at(&spec, 13);
    NativeArcadeStreamPlan plan;

    puts("inclusive bounds, rollback, and signed sectors");
    controller.active = true;
    controller.direction = 1;
    controller.speed = 1;
    controller.phase = 7;
    controller.prior[0] = (NativeArcadeStreamProjection){0, 72, true};
    plan = plan_for_progress(controller, &spec, 72);
    CHECK(plan.movement_accepted && plan.next.axis == 14,
          "inclusive upper bound is accepted");
    CHECK(native_arcade_stream_commit(&controller, &plan),
          "commit inclusive upper bound");
    native_arcade_stream_acknowledge_dirty(&controller);
    plan = plan_for_progress(controller, &spec, 72);
    CHECK(plan.bound_rejected && plan.next.axis == 14 &&
              plan.next.phase == 8 && !plan.next.active &&
              !plan.phase_boundary_crossed && !plan.next.playfield_dirty,
          "upper overflow restores axis/phase and clears active");

    controller = controller_at(&spec, 11);
    controller.active = true;
    controller.direction = -1;
    controller.speed = 1;
    controller.prior[0] = (NativeArcadeStreamProjection){0, 168, true};
    plan = plan_for_progress(controller, &spec, 168);
    CHECK(plan.movement_accepted && plan.next.axis == 10,
          "inclusive lower bound is accepted");
    CHECK(native_arcade_stream_commit(&controller, &plan),
          "commit inclusive lower bound");
    plan = plan_for_progress(controller, &spec, 168);
    CHECK(plan.bound_rejected && plan.next.axis == 10 && !plan.next.active,
          "lower overflow rolls back and clears active");

    controller = controller_at(&spec, 14);
    controller.direction = -1;
    plan = plan_for_progress(controller, &spec, 23);
    CHECK(plan.bound_rejected && !plan.next.active &&
              plan.next.direction == -1 && plan.next.axis == 14 &&
              plan.next.phase == 0,
          "inactive positive rejection preserves contrary prior direction");
    controller = controller_at(&spec, 10);
    controller.direction = 1;
    plan = plan_for_progress(controller, &spec, 217);
    CHECK(plan.bound_rejected && !plan.next.active &&
              plan.next.direction == 1 && plan.next.axis == 10 &&
              plan.next.phase == 0,
          "inactive negative rejection preserves contrary prior direction");

    CHECK(native_arcade_stream_sector(-1, 0) == -1,
          "delta -1 floors to signed sector -1");
    CHECK(native_arcade_stream_sector(-16, 0) == -1,
          "delta -16 is signed sector -1");
    CHECK(native_arcade_stream_sector(-17, 0) == -2,
          "delta -17 floors to signed sector -2");
    CHECK(native_arcade_stream_sector(2048, 0) == -128,
          "sector low byte sign-extends 0x80");
    CHECK(native_arcade_stream_sector(4096, 0) == 0,
          "sector uses exact int8 wrap semantics");
}

static void test_prior_lag_counter_and_setup(void)
{
    NativeArcadeStreamSpec spec = wide_spec(NATIVE_ARCADE_STREAM_SELECT_MIN);
    NativeArcadeStreamSpec practice = native_arcade_stream_practice_spec();
    NativeArcadeStreamSpec beginner = native_arcade_stream_beginner_spec();
    NativeArcadeStreamController controller = controller_at(&spec, 0);
    NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT] = {
        eligible_player(), {0},
    };
    NativeArcadeStreamPlan plan;

    puts("prior-body lag, counter gating, and setup lifecycle");
    players[0].x_high = 100;
    players[0].y_high = 100;
    players[0].z_high = 0;
    native_arcade_stream_refresh_projections(&controller, players);
    CHECK(controller.prior[0].progress == -16,
          "first stored projection is -16");
    players[0].x_high = -100;
    players[0].y_high = -100;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan) &&
              plan.selected_progress == -16,
          "prepare consumes prior projection, not current raw coordinates");
    CHECK(native_arcade_stream_commit(&controller, &plan),
          "commit prior-lag plan");
    native_arcade_stream_refresh_projections(&controller, players);
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan) &&
              plan.selected_progress == 188,
          "post-body refresh becomes the next body's projection");

    controller = controller_at(&spec, 0);
    controller.prior[0] = (NativeArcadeStreamProjection){0, 23, true};
    native_arcade_stream_inject_submitted_frame_counter(&controller, 1);
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan) && !plan.polled &&
              !plan.movement_attempted,
          "inactive controller skips non-multiple-of-eight counter");
    native_arcade_stream_inject_submitted_frame_counter(&controller, 8);
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan) && plan.polled &&
              plan.movement_attempted,
          "inactive controller polls on counter multiple of eight");
    controller.active = true;
    controller.direction = 1;
    controller.speed = 1;
    native_arcade_stream_inject_submitted_frame_counter(&controller, 1);
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan) && plan.polled,
          "active controller polls on every injected ordinary body");

    native_arcade_stream_power_on(&controller);
    controller.direction = -1;
    controller.fallback_target = 184;
    controller.submitted_frame_counter = 99;
    controller.speed = 4;
    controller.active = true;
    controller.playfield_dirty = true;
    CHECK(native_arcade_stream_setup(
              &controller, &practice, practice.axis_min,
              NATIVE_ARCADE_STREAM_CLEAR_COUNTER),
          "Practice direct setup");
    CHECK(controller.axis == practice.axis_min &&
              native_arcade_stream_sector(controller.axis,
                                          practice.axis_min) == 0 &&
              controller.direction == -1 &&
              controller.fallback_target == 184 &&
              controller.speed == 0 && !controller.active &&
              !controller.playfield_dirty &&
              controller.submitted_frame_counter == 0,
          "setup resets movement, preserves latent direction/fallback, and clears counter");
    CHECK(native_arcade_stream_axis_max(&practice) == -15784 &&
              native_arcade_stream_axis_max(&beginner) == -15232,
          "constructors publish exact inclusive Practice/Beginner maxima");
    controller.submitted_frame_counter = 77;
    CHECK(native_arcade_stream_setup(
              &controller, &beginner, beginner.axis_min,
              NATIVE_ARCADE_STREAM_CARRY_COUNTER) &&
              native_arcade_stream_sector(controller.axis,
                                          beginner.axis_min) == 0 &&
              controller.submitted_frame_counter == 77,
          "course-advance setup carries the externally injected counter");
    CHECK(!native_arcade_stream_setup(
              &controller, &beginner, (int16_t)(beginner.axis_min - 1),
              NATIVE_ARCADE_STREAM_CLEAR_COUNTER),
          "setup rejects an unproved out-of-range initial axis");
}

static NativeCourseType integration_types[] = {
    {0, 0, 0, 0, 0},
    {1, 0, 0, 0, NATIVE_COURSE_TYPE_RENDER_TOP |
                    NATIVE_COURSE_TYPE_TOP_COLLISION},
};
static NativeCourseCell integration_cells[] = {{1, 1, 0, 3, 0}};
static NativeCoursePatch integration_patches[] = {{
    .id = 1,
    .columns = 1,
    .rows = 1,
    .cell_size_q = 64,
    .corner_height_count = 4,
    .cell_count = 1,
    .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
}};
static const int32_t integration_corners[] = {0, 0, 0, 0};
static const uint8_t integration_masks[] = {3};
static const NativeCourseExtension integration_extension = {
    .byte_size = sizeof(NativeCourseExtension),
    .cell_corner_deltas_q32 = integration_corners,
    .cell_corner_delta_q32_count = COUNT(integration_corners),
    .render_triangle_masks = integration_masks,
    .render_triangle_mask_count = COUNT(integration_masks),
};
static NativeCourseAsset integration_asset = {
    .magic = NATIVE_COURSE_MAGIC,
    .version_major = NATIVE_COURSE_VERSION_MAJOR,
    .version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .q_shift = NATIVE_COURSE_Q_SHIFT,
    .region_count = 1,
    .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                         NATIVE_COURSE_FEATURE_RENDER_MASKS,
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .name = "STREAM INTEGRATION",
    .name_length = 18,
    .bounds_max_x_q = 64,
    .bounds_max_y_q = 64,
    .types = integration_types,
    .type_count = COUNT(integration_types),
    .patches = integration_patches,
    .patch_count = COUNT(integration_patches),
    .cells = integration_cells,
    .cell_count = COUNT(integration_cells),
    .extension = &integration_extension,
};
static const uint16_t integration_words[] = {123};
static const NativeCourseDynamicWordSpan integration_spans[] = {{
    0, 1, integration_words,
}};
static const NativeCourseDynamicStatePatch integration_states[] = {{
    integration_spans, COUNT(integration_spans),
}};
static const NativeCourseDynamicStep integration_steps[] = {{
    .op = NATIVE_COURSE_DYNAMIC_HOLD,
    .duration_bodies = 1,
}};
static const NativeCourseDynamicProgram integration_programs[] = {{
    .id = 99,
    .activation = NATIVE_COURSE_DYNAMIC_STREAMED_OWNER,
    .stream_min = 1,
    .stream_max = 1,
    .states = integration_states,
    .state_count = COUNT(integration_states),
    .steps = integration_steps,
    .step_count = COUNT(integration_steps),
}};
static NativeCourseDynamicSidecar integration_sidecar = {
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .asset_version_major = NATIVE_COURSE_VERSION_MAJOR,
    .asset_version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .programs = integration_programs,
    .program_count = COUNT(integration_programs),
};

static void test_prepare_commit_and_dynamic_integration(void)
{
    NativeArcadeStreamSpec spec = {
        0, 32, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
        NATIVE_ARCADE_STREAM_SELECT_MIN,
    };
    NativeArcadeStreamController controller = controller_at(&spec, 15);
    NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT] = {
        eligible_player(), eligible_player(),
    };
    NativeArcadeStreamPlan plan;
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicInput input = {0};
    int tick;

    puts("prepare-before-commit and synthetic dynamic sidecar integration");
    players[0].x_high = -1;
    players[0].y_high = -9;
    players[1].x_high = 24;
    players[1].y_high = 32;
    players[1].state_byte = 2;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan) &&
              plan.output.player_position_valid[1],
          "active player with stream-disallowed state remains trigger-valid");
    players[1].active_byte = 0;
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan) &&
              !plan.output.player_position_valid[1],
          "present player with inactive byte is not trigger-valid");
    players[1].present = false;
    controller.active = true;
    controller.direction = 1;
    controller.speed = 1;
    controller.prior[0] = (NativeArcadeStreamProjection){0, 72, true};
    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan),
          "prepare candidate sector");
    CHECK(controller.axis == 15 &&
              native_arcade_stream_sector(controller.axis, spec.axis_min) == 0,
          "prepare leaves controller axis uncommitted");
    CHECK(plan.next.axis == 16 && plan.output.stream_position == 1,
          "prepared output exposes candidate sector one");
    CHECK(plan.output.player_position_valid[0] &&
              plan.output.player_cell_x[0] == -1 &&
              plan.output.player_cell_y[0] == -2 &&
              plan.output.player_subcell_x[0] == 7 &&
              plan.output.player_subcell_y[0] == 7 &&
              !plan.output.player_position_valid[1],
          "prepared output carries signed trigger cells and subcells");

    integration_asset.content_hash = 0;
    integration_asset.content_hash =
        native_course_content_hash(&integration_asset);
    integration_sidecar.asset_content_hash = integration_asset.content_hash;
    integration_sidecar.identity = 0;
    integration_sidecar.identity =
        native_course_dynamic_sidecar_hash(&integration_sidecar);
    CHECK(native_course_dynamic_validate_sidecar(&integration_sidecar),
          "synthetic integration sidecar validates");
    native_course_dynamic_power_on(&runtime);
    CHECK(native_course_dynamic_setup(
              &runtime, &integration_asset, &integration_sidecar, input),
          "dynamic runtime setup outside sector one");
    input.player_x[0] = plan.output.player_cell_x[0];
    input.player_y[0] = plan.output.player_cell_y[0];
    input.player_position_valid[0] =
        plan.output.player_position_valid[0];
    input.stream_position = plan.output.stream_position;
    input.stream_position_valid = plan.output.stream_position_valid;
    native_course_dynamic_set_input(&runtime, input);
    for (tick = 0; tick < NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY; ++tick) {
        (void)native_course_dynamic_tick_120hz(&runtime);
    }
    CHECK(runtime.owners[0].active && runtime.owners[0].pending_valid,
          "dynamic sidecar observes candidate sector before axis commit");
    CHECK(controller.axis == 15,
          "dynamic tick still precedes controller commit");
    CHECK(native_arcade_stream_commit(&controller, &plan) &&
              controller.axis == 16,
          "commit applies candidate after dynamic input consumption");

    CHECK(native_arcade_stream_prepare(
              &controller, &spec, players, &plan),
          "prepare stale-plan test");
    native_arcade_stream_inject_submitted_frame_counter(&controller, 9);
    CHECK(!native_arcade_stream_commit(&controller, &plan),
          "commit rejects a plan after injected state changed");
}

static void test_hash_sensitivity_and_replay(void)
{
    NativeArcadeStreamSpec spec = wide_spec(NATIVE_ARCADE_STREAM_SELECT_MIN);
    NativeArcadeStreamController base = controller_at(&spec, 0);
    NativeArcadeStreamController changed;
    NativeArcadeStreamController replay_a = base;
    NativeArcadeStreamController replay_b = base;
    NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT] = {
        eligible_player(), {0},
    };
    uint64_t base_hash = native_arcade_stream_state_hash(&base);
    int body;

    puts("explicit-field hash sensitivity and replay");
    CHECK(base_hash == UINT64_C(0x81d23fd7003c2305),
          "zeroed explicit-field state has the pinned standard FNV-1a hash");
#define HASH_DIFF(field, value)                                             \
    do {                                                                    \
        changed = base;                                                     \
        changed.field = (value);                                            \
        CHECK(native_arcade_stream_state_hash(&changed) != base_hash,       \
              "hash includes " #field);                                    \
    } while (0)
    HASH_DIFF(axis, 1);
    HASH_DIFF(phase, 1);
    HASH_DIFF(fallback_target, 1);
    HASH_DIFF(submitted_frame_counter, 1);
    HASH_DIFF(direction, 1);
    HASH_DIFF(speed, 1);
    HASH_DIFF(active, true);
    HASH_DIFF(playfield_dirty, true);
#undef HASH_DIFF
    changed = base;
    changed.prior[0].cross_axis = 1;
    CHECK(native_arcade_stream_state_hash(&changed) != base_hash,
          "hash includes projection cross axis");
    changed = base;
    changed.prior[0].progress = 1;
    CHECK(native_arcade_stream_state_hash(&changed) != base_hash,
          "hash includes projection progress");
    changed = base;
    changed.prior[0].valid = true;
    CHECK(native_arcade_stream_state_hash(&changed) != base_hash,
          "hash includes projection validity");
    changed = base;
    changed.prior[1].cross_axis = -1;
    CHECK(native_arcade_stream_state_hash(&changed) != base_hash,
          "hash includes player-two projection cross axis");
    changed = base;
    changed.prior[1].progress = -1;
    CHECK(native_arcade_stream_state_hash(&changed) != base_hash,
          "hash includes player-two projection progress");
    changed = base;
    changed.prior[1].valid = true;
    CHECK(native_arcade_stream_state_hash(&changed) != base_hash,
          "hash includes player-two projection validity");
    CHECK(native_arcade_stream_state_hash(NULL) == 0,
          "null state has an explicit zero hash");

    players[0].x_high = 140;
    players[0].y_high = 140;
    players[0].z_high = 16384;
    for (body = 0; body < 40; ++body) {
        NativeArcadeStreamPlan plan_a;
        NativeArcadeStreamPlan plan_b;
        uint32_t counter = (uint32_t)(body * 3);
        native_arcade_stream_inject_submitted_frame_counter(&replay_a, counter);
        native_arcade_stream_inject_submitted_frame_counter(&replay_b, counter);
        native_arcade_stream_refresh_projections(&replay_a, players);
        native_arcade_stream_refresh_projections(&replay_b, players);
        CHECK(native_arcade_stream_prepare(
                  &replay_a, &spec, players, &plan_a) &&
                  native_arcade_stream_prepare(
                      &replay_b, &spec, players, &plan_b),
              "replay prepares body %d", body);
        CHECK(native_arcade_stream_commit(&replay_a, &plan_a) &&
                  native_arcade_stream_commit(&replay_b, &plan_b),
              "replay commits body %d", body);
        CHECK(native_arcade_stream_state_hash(&replay_a) ==
                  native_arcade_stream_state_hash(&replay_b),
              "replay hash matches at body %d", body);
    }
}

int main(void)
{
    test_portable_conversions();
    test_projection_vectors_and_special_gate();
    test_eligibility_and_selectors();
    test_positive_thresholds();
    test_negative_thresholds();
    test_phase_dirty_and_fallback();
    test_inclusive_bounds_and_signed_sectors();
    test_prior_lag_counter_and_setup();
    test_prepare_commit_and_dynamic_integration();
    test_hash_sensitivity_and_replay();
    if (failures != 0) {
        fprintf(stderr, "%d native arcade stream test(s) failed\n", failures);
        return 1;
    }
    puts("native arcade stream tests passed");
    return 0;
}
