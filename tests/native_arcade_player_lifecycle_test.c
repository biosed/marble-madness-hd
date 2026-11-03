#include "native_arcade_player_lifecycle.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, ...)                                               \
    do {                                                                    \
        if (!(condition)) {                                                 \
            ++failures;                                                     \
            if (failures <= 40) {                                           \
                fprintf(stderr, "FAIL: " __VA_ARGS__);                      \
                fputc('\n', stderr);                                        \
            }                                                               \
        }                                                                   \
    } while (0)

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static NativeArcadeBody normal_body(void)
{
    NativeArcadeBody body;

    memset(&body, 0, sizeof(body));
    body.active = NATIVE_ARCADE_BODY_LIVE;
    body.support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    return body;
}

static NativeArcadePlayerLifecycle normal_lifecycle(void)
{
    NativeArcadePlayerLifecycle lifecycle;

    memset(&lifecycle, 0, sizeof(lifecycle));
    native_arcade_player_lifecycle_init(&lifecycle);
    return lifecycle;
}

static void set_recovery(NativeArcadeBody *body,
                         NativeArcadePlayerLifecycle *lifecycle,
                         uint8_t animation)
{
    body->state = NATIVE_ARCADE_MARBLE_RECOVERING;
    lifecycle->animation = animation;
    lifecycle->animation_cursor = 0;
    lifecycle->animation_rate = 2;
    lifecycle->recovery_active = true;
}

static void set_stunned(NativeArcadeBody *body,
                        NativeArcadePlayerLifecycle *lifecycle,
                        int counter)
{
    body->state = NATIVE_ARCADE_MARBLE_STUNNED;
    body->counter_56 = (int8_t)counter;
    lifecycle->animation = NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_ENTRY;
    lifecycle->animation_cursor = 0;
    lifecycle->animation_rate = 2;
    lifecycle->recovery_active = false;
}

static void check_actions(const NativeArcadePlayerActionResult *result,
                          const NativeArcadePlayerAction *expected,
                          size_t count,
                          const char *name)
{
    size_t i;

    CHECK(native_arcade_player_action_result_valid(result),
          "%s result validates", name);
    CHECK(result->action_count == count,
          "%s action count (%zu, expected %zu)", name,
          result->action_count, count);
    for (i = 0; i < count && i < result->action_count; ++i) {
        CHECK(result->actions[i].type == expected[i].type &&
                  result->actions[i].value == expected[i].value,
              "%s action %zu (%u/%u, expected %u/%u)", name, i,
              result->actions[i].type, result->actions[i].value,
              expected[i].type, expected[i].value);
    }
}

static void test_zero_severity_recovery(void)
{
    static const NativeArcadePlayerAction landing[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RECOVER},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_B},
    };
    static const NativeArcadePlayerAction complete[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_B},
        {NATIVE_ARCADE_PLAYER_ACTION_ORIENTATION_BODY, 0},
    };
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadePlayerActionResult result;
    ArcadeStunState stun = {99, 99, false};

    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 0,
                                               &result),
          "zero landing succeeds");
    CHECK(result.transition ==
              NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERABLE_LANDING,
          "zero landing is recoverable");
    check_actions(&result, landing, COUNT(landing), "zero landing");
    CHECK(body.state == NATIVE_ARCADE_MARBLE_RECOVERING &&
              body.counter_56 == 0 && body.counter_57 == 0 &&
              lifecycle.recovery_active,
          "zero landing retains explicit active state at zero/zero");
    CHECK(native_arcade_player_lifecycle_stun_value(&body, &lifecycle,
                                                     &stun) &&
              stun.active && stun.level == 0 && stun.target == 0,
          "zero/zero recovery crosses explicit stun value boundary");

    CHECK(native_arcade_player_lifecycle_recovery_tail(
              &body, &lifecycle, &result),
          "first zero tail succeeds");
    CHECK(result.transition ==
              NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_STEP &&
              result.action_count == 0 && body.counter_56 == 1 &&
              body.counter_57 == 0 && lifecycle.recovery_active,
          "first zero tail grows to one and remains active");

    CHECK(native_arcade_player_lifecycle_recovery_tail(
              &body, &lifecycle, &result),
          "second zero tail succeeds");
    CHECK(result.transition ==
              NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_COMPLETE &&
              body.state == NATIVE_ARCADE_MARBLE_NORMAL &&
              body.counter_56 == 0 && body.counter_57 == 0 &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_NONE &&
              !lifecycle.recovery_active,
          "second zero tail clears recovery");
    check_actions(&result, complete, COUNT(complete), "zero complete");
}

static void test_state_one_relanding_and_tails(void)
{
    static const NativeArcadePlayerAction reland[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_B},
    };
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadePlayerActionResult result;

    set_recovery(&body, &lifecycle,
                 NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP);
    lifecycle.animation_cursor = 4;
    lifecycle.animation_tick = 1;
    body.counter_56 = 3;
    body.counter_57 = 4;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 0,
                                               &result),
          "active recovery relanding succeeds");
    check_actions(&result, reland, COUNT(reland), "state-one reland");
    CHECK(body.counter_56 == 3 && body.counter_57 == 4 &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP &&
              lifecycle.animation_cursor == 4 &&
              lifecycle.animation_tick == 1,
          "state-one relanding preserves animation and counters");
    CHECK(native_arcade_player_lifecycle_recovery_tail(
              &body, &lifecycle, &result) &&
              body.counter_56 == 4 && body.counter_57 == 3 &&
              result.action_count == 0,
          "same-body state-one tail executes after relanding");
}

static void test_state_five_tail(void)
{
    static const NativeArcadePlayerAction complete[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_B},
        {NATIVE_ARCADE_PLAYER_ACTION_ORIENTATION_BODY, 0},
    };
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadePlayerActionResult result;

    set_stunned(&body, &lifecycle, 2);
    lifecycle.animation_tick = 1;
    CHECK(native_arcade_player_lifecycle_stun_tail(&body, &lifecycle,
                                                   &result) &&
              result.transition ==
                  NATIVE_ARCADE_PLAYER_TRANSITION_STUN_STEP &&
              body.counter_56 == 1 && result.action_count == 0,
          "state-five first tail decrements only");
    CHECK(native_arcade_player_lifecycle_stun_tail(&body, &lifecycle,
                                                   &result) &&
              result.transition ==
                  NATIVE_ARCADE_PLAYER_TRANSITION_STUN_COMPLETE &&
              body.state == NATIVE_ARCADE_MARBLE_NORMAL &&
              body.counter_56 == 0 &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_NONE &&
              lifecycle.animation_tick == 1,
          "state-five second tail clears pointer but preserves tick");
    check_actions(&result, complete, COUNT(complete), "state-five complete");

    body = normal_body();
    lifecycle = normal_lifecycle();
    set_stunned(&body, &lifecycle, 0);
    CHECK(native_arcade_player_lifecycle_stun_tail(&body, &lifecycle,
                                                   &result) &&
              result.transition ==
                  NATIVE_ARCADE_PLAYER_TRANSITION_STUN_COMPLETE,
          "state-five zero tail completes immediately");
}

static void test_tails_exhaustive(void)
{
    unsigned level;
    unsigned target;

    for (level = 0; level <= 127; ++level) {
        for (target = 0; target <= 127; ++target) {
            NativeArcadeBody body = normal_body();
            NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
            NativeArcadePlayerActionResult result;
            unsigned expected_target = target == 0 ? 0 : target - 1;
            unsigned expected_level;
            bool completes;

            set_recovery(&body, &lifecycle,
                         NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_ENTRY);
            body.counter_56 = (int8_t)level;
            body.counter_57 = (int8_t)target;
            expected_level = expected_target >= level
                                 ? level + 1
                                 : (level == 0 ? 0 : level - 1);
            completes = expected_level == 0;
            CHECK(native_arcade_player_lifecycle_recovery_tail(
                      &body, &lifecycle, &result),
                  "state-one tail %u/%u succeeds", level, target);
            CHECK((unsigned)(uint8_t)body.counter_56 == expected_level &&
                      (unsigned)(uint8_t)body.counter_57 == expected_target,
                  "state-one tail %u/%u exact counters", level, target);
            CHECK((result.transition ==
                       NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_COMPLETE) ==
                      completes &&
                      (body.state == NATIVE_ARCADE_MARBLE_NORMAL) ==
                          completes &&
                      lifecycle.recovery_active == !completes &&
                      result.action_count == (completes ? 3u : 0u),
                  "state-one tail %u/%u exact completion", level, target);
        }
    }

    for (level = 0; level <= 127; ++level) {
        NativeArcadeBody body = normal_body();
        NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
        NativeArcadePlayerActionResult result;
        unsigned expected = level == 0 ? 0 : level - 1;
        bool completes = expected == 0;

        set_stunned(&body, &lifecycle, (int)level);
        CHECK(native_arcade_player_lifecycle_stun_tail(
                  &body, &lifecycle, &result),
              "state-five tail %u succeeds", level);
        CHECK((unsigned)(uint8_t)body.counter_56 == expected &&
                  (result.transition ==
                       NATIVE_ARCADE_PLAYER_TRANSITION_STUN_COMPLETE) ==
                      completes &&
                  (body.state == NATIVE_ARCADE_MARBLE_NORMAL) == completes &&
                  result.action_count == (completes ? 3u : 0u),
              "state-five tail %u exact result", level);
    }
}

static void test_fatal_field_order(void)
{
    static const NativeArcadePlayerAction placement[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_B},
        {NATIVE_ARCADE_PLAYER_ACTION_PLACE, 4},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESPAWN},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_B},
    };
    static const NativeArcadePlayerAction shatter[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_B},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_SHATTER},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_B},
    };
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadePlayerActionResult result;

    set_recovery(&body, &lifecycle,
                 NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP);
    body.velocity_x = 11;
    body.velocity_y = -22;
    body.counter_56 = 31;
    body.counter_57 = 31;
    body.surface_tag = 9;
    body.x = 101;
    body.y = 202;
    body.z = 303;
    body.layer = 4;
    lifecycle.fatal_selector_20 = 240;
    lifecycle.hold_22 = UINT32_C(0x11223344);
    lifecycle.hold_26 = UINT32_C(0x55667788);
    lifecycle.animation_tick = 1;
    lifecycle.animation_rate = 7;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 2,
                                               &result),
          "fatal placement landing succeeds");
    CHECK(result.transition ==
              NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_PLACEMENT,
          "fatal selector 240 places");
    check_actions(&result, placement, COUNT(placement), "fatal placement");
    CHECK(body.state == NATIVE_ARCADE_MARBLE_RESPAWNING &&
              body.velocity_x == 0 && body.velocity_y == 0 &&
              body.velocity_z == 0 && body.counter_56 == 0 &&
              body.counter_57 == 0x64 && body.support == 0 &&
              body.surface_tag == 0 && lifecycle.hold_22 == 0 &&
              lifecycle.hold_26 == 0 &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_NONE &&
              lifecycle.animation_tick == 0 &&
              lifecycle.animation_rate == 2 &&
              !lifecycle.recovery_active,
          "fatal placement applies exact owned-field sequence");
    CHECK(body.x == 101 && body.y == 202 && body.z == 303 &&
              body.layer == 4,
          "placement action leaves external position/layer values for caller");

    body = normal_body();
    lifecycle = normal_lifecycle();
    set_stunned(&body, &lifecycle, 31);
    body.counter_57 = 31;
    body.velocity_x = 11;
    body.velocity_y = -22;
    lifecycle.fatal_selector_20 = -15;
    lifecycle.hold_22 = 7;
    lifecycle.hold_26 = 8;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 2,
                                               &result),
          "fatal state-five shatter succeeds");
    CHECK(result.transition ==
              NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_SHATTER,
          "fatal selector -15 shatters");
    check_actions(&result, shatter, COUNT(shatter), "fatal shatter");
    CHECK(body.state == NATIVE_ARCADE_MARBLE_SHATTERING &&
              body.active == NATIVE_ARCADE_BODY_LIVE &&
              body.velocity_x == 0 && body.velocity_y == 0 &&
              body.counter_56 == 2 && body.counter_57 == 33 &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER &&
              lifecycle.animation_tick == 0 &&
              lifecycle.animation_rate == 2 &&
              lifecycle.hold_22 == 7 && lifecycle.hold_26 == 8,
          "fatal shatter applies reset then shatter fields");
}

static void test_fatal_selector_exhaustive(void)
{
    int value;

    for (value = INT16_MIN;; ++value) {
        NativeArcadeBody body = normal_body();
        NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
        NativeArcadePlayerActionResult result;
        bool places = value < -15 || value > 239;

        lifecycle.fatal_selector_20 = (int16_t)value;
        CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 64,
                                                   &result),
              "selector %d landing succeeds", value);
        CHECK(result.transition ==
                  (places
                       ? NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_PLACEMENT
                       : NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_SHATTER),
              "selector %d exact fatal split", value);
        CHECK(body.state ==
                  (places ? NATIVE_ARCADE_MARBLE_RESPAWNING
                          : NATIVE_ARCADE_MARBLE_SHATTERING),
              "selector %d exact final state", value);
        if (value == INT16_MAX) break;
    }
}

static void test_state_six_and_animation_fields(void)
{
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadePlayerActionResult result;

    body.state = NATIVE_ARCADE_MARBLE_STATE_6;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 0,
                                               &result) &&
              body.state == NATIVE_ARCADE_MARBLE_RECOVERING &&
              body.active == NATIVE_ARCADE_BODY_STATE_3,
          "recoverable state six first changes active to three");

    body = normal_body();
    lifecycle = normal_lifecycle();
    body.state = NATIVE_ARCADE_MARBLE_STATE_6;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 64,
                                               &result) &&
              body.state == NATIVE_ARCADE_MARBLE_SHATTERING &&
              body.active == NATIVE_ARCADE_BODY_STATE_3,
          "state-six shatter retains its active-three transition");

    body = normal_body();
    lifecycle = normal_lifecycle();
    body.state = NATIVE_ARCADE_MARBLE_STATE_6;
    lifecycle.fatal_selector_20 = 240;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 64,
                                               &result) &&
              body.state == NATIVE_ARCADE_MARBLE_RESPAWNING &&
              body.active == NATIVE_ARCADE_BODY_STATE_3,
          "state-six placement retains active three");

    body = normal_body();
    lifecycle = normal_lifecycle();
    lifecycle.fatal_selector_20 = 240;
    lifecycle.animation_tick = 9;
    lifecycle.animation_rate = 11;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 64,
                                               &result) &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_NONE &&
              lifecycle.animation_tick == 9 &&
              lifecycle.animation_rate == 11,
          "ordinary fatal placement clears $5A but preserves $5F/$60");

    body = normal_body();
    lifecycle = normal_lifecycle();
    lifecycle.animation_tick = 9;
    lifecycle.animation_rate = 11;
    CHECK(native_arcade_player_lifecycle_land(&body, &lifecycle, 64,
                                               &result) &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER &&
              lifecycle.animation_tick == 0 &&
              lifecycle.animation_rate == 2 &&
              body.active == NATIVE_ARCADE_BODY_LIVE,
          "ordinary shatter resets $5F/$60 and preserves $18");
}

static void test_gap_and_height_kills(void)
{
    static const NativeArcadePlayerAction special[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_B},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_A},
        {NATIVE_ARCADE_PLAYER_ACTION_PLACE, 4},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESPAWN_SPECIAL},
    };
    static const NativeArcadePlayerAction ordinary[] = {
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_A},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESET_B},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_LAND_A},
        {NATIVE_ARCADE_PLAYER_ACTION_PLACE, 4},
        {NATIVE_ARCADE_PLAYER_ACTION_SOUND,
         NATIVE_ARCADE_PLAYER_SOUND_RESPAWN},
    };
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadePlayerActionResult result;

    body.z = 100;
    CHECK(native_arcade_player_lifecycle_pre_gap(
              &body, &lifecycle, 100 + 0x100000, &result) &&
              result.transition == NATIVE_ARCADE_PLAYER_TRANSITION_NONE &&
              result.action_count == 0,
          "pre-gap threshold is strict");
    CHECK(native_arcade_player_lifecycle_pre_gap(
              &body, &lifecycle, 101 + 0x100000, &result) &&
              result.transition ==
                  NATIVE_ARCADE_PLAYER_TRANSITION_PRE_GAP_KILL &&
              body.counter_57 == 0x65 &&
              body.state == NATIVE_ARCADE_MARBLE_RESPAWNING,
          "pre-gap threshold plus one kills");
    check_actions(&result, special, COUNT(special), "pre-gap kill");

    body = normal_body();
    lifecycle = normal_lifecycle();
    body.support = NATIVE_ARCADE_SUPPORT_AIRBORNE;
    body.z = 0x1000000;
    body.last_ground_z = body.z + 0x800000;
    CHECK(native_arcade_player_lifecycle_height_fall(
              &body, &lifecycle, body.z - 1, &result) &&
              result.transition == NATIVE_ARCADE_PLAYER_TRANSITION_NONE,
          "height-fall threshold is strict");
    body.last_ground_z = body.z + 0x800001;
    CHECK(native_arcade_player_lifecycle_height_fall(
              &body, &lifecycle, body.z, &result) &&
              result.transition == NATIVE_ARCADE_PLAYER_TRANSITION_NONE,
          "height fall requires floor strictly below player");
    CHECK(native_arcade_player_lifecycle_height_fall(
              &body, &lifecycle, body.z - 1, &result) &&
              result.transition ==
                  NATIVE_ARCADE_PLAYER_TRANSITION_HEIGHT_FALL &&
              body.counter_57 == 0x64 &&
              body.state == NATIVE_ARCADE_MARBLE_RESPAWNING,
          "height-fall plus one kills");
    check_actions(&result, ordinary, COUNT(ordinary), "height fall");

    body = normal_body();
    lifecycle = normal_lifecycle();
    body.z = INT32_MAX;
    CHECK(native_arcade_player_lifecycle_pre_gap(
              &body, &lifecycle, INT32_MIN, &result) &&
              result.transition == NATIVE_ARCADE_PLAYER_TRANSITION_NONE,
          "pre-gap subtraction wraps as a 68010 long");
}

static void test_hold_release(void)
{
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadeDispatchResult dispatch;
    NativeArcadePlayerActionResult result;

    memset(&dispatch, 0, sizeof(dispatch));
    dispatch.hold_released = true;
    lifecycle.hold_22 = UINT32_MAX;
    lifecycle.hold_26 = UINT32_C(0x10203040);
    CHECK(native_arcade_player_lifecycle_hold_release(
              &body, &lifecycle, &dispatch, &result),
          "post-dispatch hold release succeeds");
    CHECK(result.transition ==
              NATIVE_ARCADE_PLAYER_TRANSITION_HOLD_RELEASE &&
              result.action_count == 0 && lifecycle.hold_22 == 0 &&
              lifecycle.hold_26 == 0,
          "hold release clears both raw longs without duplicating events");

    body = normal_body();
    lifecycle = normal_lifecycle();
    set_recovery(&body, &lifecycle,
                 NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP);
    body.state = NATIVE_ARCADE_DISPATCH_STATE_HOLD;
    lifecycle.animation_cursor = 3;
    lifecycle.hold_22 = 3;
    lifecycle.hold_26 = 4;
    CHECK(native_arcade_player_lifecycle_valid(&body, &lifecycle),
          "hold accepts a suspended zero-or-nonzero recovery envelope");
    body.state = NATIVE_ARCADE_MARBLE_NORMAL;
    CHECK(native_arcade_player_lifecycle_hold_release(
              &body, &lifecycle, &dispatch, &result) &&
              !lifecycle.recovery_active && lifecycle.hold_22 == 0 &&
              lifecycle.hold_26 == 0 &&
              lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP &&
              lifecycle.animation_cursor == 3 &&
              native_arcade_player_lifecycle_valid(&body, &lifecycle),
          "hold release abandons suspended recovery but preserves stale $5A");
}

static void test_validation_and_atomic_failure(void)
{
    NativeArcadeBody body = normal_body();
    NativeArcadePlayerLifecycle lifecycle = normal_lifecycle();
    NativeArcadePlayerActionResult result;
    NativeArcadeBody before_body;
    NativeArcadePlayerLifecycle before_lifecycle;
    NativeArcadePlayerActionResult before_result;
    NativeArcadeDispatchResult dispatch;
    ArcadeStunState stun;

    memset(&result, 0xA5, sizeof(result));
    before_body = body;
    before_lifecycle = lifecycle;
    before_result = result;
    body.index = NATIVE_ARCADE_PLAYER_SLOTS;
    before_body = body;
    CHECK(!native_arcade_player_lifecycle_land(&body, &lifecycle, 0,
                                                &result),
          "bad player index fails");
    CHECK(memcmp(&body, &before_body, sizeof(body)) == 0 &&
              memcmp(&lifecycle, &before_lifecycle, sizeof(lifecycle)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "bad-index failure is atomic");

    body = normal_body();
    lifecycle = normal_lifecycle();
    lifecycle.animation = NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP;
    lifecycle.animation_cursor = 5;
    CHECK(!native_arcade_player_lifecycle_valid(&body, &lifecycle),
          "past-sentinel semantic cursor is malformed");
    body = normal_body();
    lifecycle = normal_lifecycle();
    body.counter_56 = -1;
    CHECK(!native_arcade_player_lifecycle_valid(&body, &lifecycle),
          "negative player recovery counter is malformed");
    body = normal_body();
    lifecycle = normal_lifecycle();
    lifecycle.recovery_active = true;
    CHECK(!native_arcade_player_lifecycle_valid(&body, &lifecycle),
          "active recovery cannot be inferred onto state zero");
    CHECK(!native_arcade_player_lifecycle_stun_value(
              &body, &lifecycle, &stun),
          "malformed value cannot cross stun boundary");

    body = normal_body();
    lifecycle = normal_lifecycle();
    lifecycle.hold_22 = 1;
    lifecycle.hold_26 = 2;
    memset(&dispatch, 0, sizeof(dispatch));
    dispatch.hold_released = true;
    dispatch.event_count = NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY + 1;
    memset(&result, 0x5A, sizeof(result));
    before_body = body;
    before_lifecycle = lifecycle;
    before_result = result;
    CHECK(!native_arcade_player_lifecycle_hold_release(
              &body, &lifecycle, &dispatch, &result),
          "malformed dispatcher result fails");
    CHECK(memcmp(&body, &before_body, sizeof(body)) == 0 &&
              memcmp(&lifecycle, &before_lifecycle, sizeof(lifecycle)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "malformed dispatcher failure is atomic");

    memset(&result, 0, sizeof(result));
    result.transition = NATIVE_ARCADE_PLAYER_TRANSITION_COUNT;
    CHECK(!native_arcade_player_action_result_valid(&result),
          "unknown transition is malformed");
    memset(&result, 0, sizeof(result));
    result.action_count = 1;
    result.actions[0].type = NATIVE_ARCADE_PLAYER_ACTION_PLACE;
    result.actions[0].value = 3;
    CHECK(!native_arcade_player_action_result_valid(&result),
          "wrong placement mode is malformed");
}

int main(void)
{
    test_zero_severity_recovery();
    test_state_one_relanding_and_tails();
    test_state_five_tail();
    test_tails_exhaustive();
    test_fatal_field_order();
    test_fatal_selector_exhaustive();
    test_state_six_and_animation_fields();
    test_gap_and_height_kills();
    test_hold_release();
    test_validation_and_atomic_failure();

    if (failures != 0) {
        fprintf(stderr, "%d native arcade player lifecycle checks failed\n",
                failures);
        return 1;
    }
    puts("native arcade player lifecycle checks passed");
    return 0;
}
