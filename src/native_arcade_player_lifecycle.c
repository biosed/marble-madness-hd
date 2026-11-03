#include "native_arcade_player_lifecycle.h"

#include <string.h>

enum {
    PRE_GAP_LIMIT = 0x100000,
    HEIGHT_FALL_LIMIT = 0x800000,
    PLACEMENT_MODE = 4,
    PRE_GAP_COUNTER = 0x65,
    OTHER_PLACEMENT_COUNTER = 0x64,
};

_Static_assert(NATIVE_ARCADE_PLAYER_ACTION_CAPACITY >= 6,
               "the largest lifecycle action batch must fit");

static int32_t long_of(uint32_t value)
{
    return value >= UINT32_C(0x80000000)
               ? -(int32_t)(UINT32_C(0xFFFFFFFF) - value) - 1
               : (int32_t)value;
}

static int32_t long_sub(int32_t left, int32_t right)
{
    return long_of((uint32_t)left - (uint32_t)right);
}

static unsigned animation_entries(uint8_t animation)
{
    switch (animation) {
    case NATIVE_ARCADE_PLAYER_ANIMATION_NONE:
        return 1;
    case NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_ENTRY:
        return 2;
    case NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP:
        return 5;
    case NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_RESET:
        return 2;
    case NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER:
        return 32;
    default:
        return 0;
    }
}

static bool recovery_animation(uint8_t animation)
{
    return animation == NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_ENTRY ||
           animation == NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP ||
           animation == NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_RESET;
}

static bool supported_state(uint8_t state)
{
    return state == NATIVE_ARCADE_MARBLE_NORMAL ||
           state == NATIVE_ARCADE_MARBLE_RECOVERING ||
           state == NATIVE_ARCADE_MARBLE_SHATTERING ||
           state == NATIVE_ARCADE_DISPATCH_STATE_HOLD ||
           state == NATIVE_ARCADE_MARBLE_RESPAWNING ||
           state == NATIVE_ARCADE_MARBLE_STUNNED ||
           state == NATIVE_ARCADE_MARBLE_STATE_6;
}

static bool shared_body_state(uint8_t state)
{
    return state == NATIVE_ARCADE_MARBLE_NORMAL ||
           state == NATIVE_ARCADE_MARBLE_RECOVERING ||
           state == NATIVE_ARCADE_MARBLE_STUNNED ||
           state == NATIVE_ARCADE_MARBLE_STATE_6;
}

void native_arcade_player_lifecycle_init(NativeArcadePlayerLifecycle *lifecycle)
{
    if (lifecycle != NULL) {
        memset(lifecycle, 0, sizeof(*lifecycle));
    }
}

static bool lifecycle_base_valid(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle)
{
    unsigned entries;

    if (body == NULL || lifecycle == NULL ||
        body->index >= NATIVE_ARCADE_PLAYER_SLOTS ||
        body->active > NATIVE_ARCADE_BODY_STATE_3 ||
        body->support > NATIVE_ARCADE_SUPPORT_AIRBORNE ||
        !supported_state(body->state) || body->counter_56 < 0 ||
        body->counter_57 < 0) {
        return false;
    }
    entries = animation_entries(lifecycle->animation);
    return entries != 0 && lifecycle->animation_cursor < entries;
}

bool native_arcade_player_lifecycle_valid(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle)
{
    if (!lifecycle_base_valid(body, lifecycle)) {
        return false;
    }
    if (body->state == NATIVE_ARCADE_MARBLE_RECOVERING) {
        return lifecycle->recovery_active &&
               recovery_animation(lifecycle->animation);
    }
    /* A dispatcher hold can suspend state 1 without clearing its raw cursor. */
    if (body->state == NATIVE_ARCADE_DISPATCH_STATE_HOLD) {
        return !lifecycle->recovery_active ||
               recovery_animation(lifecycle->animation);
    }
    if (lifecycle->recovery_active) return false;
    if (body->state == NATIVE_ARCADE_MARBLE_STUNNED) {
        return recovery_animation(lifecycle->animation);
    }
    if (body->state == NATIVE_ARCADE_MARBLE_SHATTERING) {
        return lifecycle->animation ==
               NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER;
    }
    /* Hold release and state replacement do not clear a stale raw $5A cursor. */
    return true;
}

bool native_arcade_player_lifecycle_stun_value(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    ArcadeStunState *stun)
{
    ArcadeStunState local;

    if (stun == NULL ||
        !native_arcade_player_lifecycle_valid(body, lifecycle)) {
        return false;
    }
    local.level = (uint8_t)body->counter_56;
    local.target = (uint8_t)body->counter_57;
    local.active = lifecycle->recovery_active;
    *stun = local;
    return true;
}

bool native_arcade_player_action_result_valid(
    const NativeArcadePlayerActionResult *result)
{
    if (result == NULL ||
        result->transition >= NATIVE_ARCADE_PLAYER_TRANSITION_COUNT ||
        result->action_count > NATIVE_ARCADE_PLAYER_ACTION_CAPACITY) {
        return false;
    }

#define ACTION_AT(index, action_type, action_value)                         \
    (result->actions[(index)].type == (action_type) &&                      \
     result->actions[(index)].value == (action_value))
#define SOUND_AT(index, sound)                                               \
    ACTION_AT((index), NATIVE_ARCADE_PLAYER_ACTION_SOUND, (sound))
#define RESET_AT(index)                                                      \
    (SOUND_AT((index), NATIVE_ARCADE_PLAYER_SOUND_RESET_A) &&               \
     SOUND_AT((index) + 1, NATIVE_ARCADE_PLAYER_SOUND_RESET_B))
#define LAND_AT(index)                                                       \
    (SOUND_AT((index), NATIVE_ARCADE_PLAYER_SOUND_LAND_A) &&                \
     SOUND_AT((index) + 1, NATIVE_ARCADE_PLAYER_SOUND_LAND_B))

    switch (result->transition) {
    case NATIVE_ARCADE_PLAYER_TRANSITION_NONE:
    case NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_STEP:
    case NATIVE_ARCADE_PLAYER_TRANSITION_STUN_STEP:
    case NATIVE_ARCADE_PLAYER_TRANSITION_HOLD_RELEASE:
        return result->action_count == 0;
    case NATIVE_ARCADE_PLAYER_TRANSITION_PRE_GAP_KILL:
        return result->action_count == 5 && RESET_AT(0) &&
               SOUND_AT(2, NATIVE_ARCADE_PLAYER_SOUND_LAND_A) &&
               ACTION_AT(3, NATIVE_ARCADE_PLAYER_ACTION_PLACE,
                         PLACEMENT_MODE) &&
               SOUND_AT(4, NATIVE_ARCADE_PLAYER_SOUND_RESPAWN_SPECIAL);
    case NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERABLE_LANDING:
        return (result->action_count == 2 && LAND_AT(0)) ||
               (result->action_count == 3 &&
                SOUND_AT(0, NATIVE_ARCADE_PLAYER_SOUND_RECOVER) &&
                LAND_AT(1));
    case NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_SHATTER:
        return (result->action_count == 3 &&
                SOUND_AT(0, NATIVE_ARCADE_PLAYER_SOUND_SHATTER) &&
                LAND_AT(1)) ||
               (result->action_count == 5 && RESET_AT(0) &&
                SOUND_AT(2, NATIVE_ARCADE_PLAYER_SOUND_SHATTER) &&
                LAND_AT(3));
    case NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_PLACEMENT:
        return (result->action_count == 4 &&
                ACTION_AT(0, NATIVE_ARCADE_PLAYER_ACTION_PLACE,
                          PLACEMENT_MODE) &&
                SOUND_AT(1, NATIVE_ARCADE_PLAYER_SOUND_RESPAWN) &&
                LAND_AT(2)) ||
               (result->action_count == 6 && RESET_AT(0) &&
                ACTION_AT(2, NATIVE_ARCADE_PLAYER_ACTION_PLACE,
                          PLACEMENT_MODE) &&
                SOUND_AT(3, NATIVE_ARCADE_PLAYER_SOUND_RESPAWN) &&
                LAND_AT(4));
    case NATIVE_ARCADE_PLAYER_TRANSITION_HEIGHT_FALL:
        return result->action_count == 5 && RESET_AT(0) &&
               SOUND_AT(2, NATIVE_ARCADE_PLAYER_SOUND_LAND_A) &&
               ACTION_AT(3, NATIVE_ARCADE_PLAYER_ACTION_PLACE,
                         PLACEMENT_MODE) &&
               SOUND_AT(4, NATIVE_ARCADE_PLAYER_SOUND_RESPAWN);
    case NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_COMPLETE:
    case NATIVE_ARCADE_PLAYER_TRANSITION_STUN_COMPLETE:
        return result->action_count == 3 && RESET_AT(0) &&
               ACTION_AT(2,
                         NATIVE_ARCADE_PLAYER_ACTION_ORIENTATION_BODY, 0);
    default:
        return false;
    }

#undef LAND_AT
#undef RESET_AT
#undef SOUND_AT
#undef ACTION_AT
}

static void result_init(NativeArcadePlayerActionResult *result,
                        NativeArcadePlayerTransition transition)
{
    memset(result, 0, sizeof(*result));
    result->transition = (uint8_t)transition;
}

static bool push_action(NativeArcadePlayerActionResult *result,
                        NativeArcadePlayerActionType type,
                        uint8_t value)
{
    if (result->action_count >= NATIVE_ARCADE_PLAYER_ACTION_CAPACITY) {
        return false;
    }
    result->actions[result->action_count].type = (uint8_t)type;
    result->actions[result->action_count].value = value;
    ++result->action_count;
    return true;
}

static bool push_sound(NativeArcadePlayerActionResult *result, uint8_t sound)
{
    return push_action(result, NATIVE_ARCADE_PLAYER_ACTION_SOUND, sound);
}

static bool push_reset_sounds(NativeArcadePlayerActionResult *result)
{
    return push_sound(result, NATIVE_ARCADE_PLAYER_SOUND_RESET_A) &&
           push_sound(result, NATIVE_ARCADE_PLAYER_SOUND_RESET_B);
}

static bool push_landing_sounds(NativeArcadePlayerActionResult *result)
{
    return push_sound(result, NATIVE_ARCADE_PLAYER_SOUND_LAND_A) &&
           push_sound(result, NATIVE_ARCADE_PLAYER_SOUND_LAND_B);
}

static void set_animation(NativeArcadePlayerLifecycle *lifecycle,
                          NativeArcadePlayerAnimation animation)
{
    lifecycle->animation = (uint8_t)animation;
    lifecycle->animation_cursor = 0;
}

static void begin_recovery_animation(
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadePlayerAnimation animation)
{
    set_animation(lifecycle, animation);
    lifecycle->animation_tick = 0;
    lifecycle->animation_rate = 2;
}

static bool commit(NativeArcadeBody *body,
                   NativeArcadePlayerLifecycle *lifecycle,
                   NativeArcadePlayerActionResult *result,
                   const NativeArcadeBody *next_body,
                   const NativeArcadePlayerLifecycle *next_lifecycle,
                   const NativeArcadePlayerActionResult *next_result)
{
    if (!native_arcade_player_lifecycle_valid(next_body, next_lifecycle) ||
        !native_arcade_player_action_result_valid(next_result)) {
        return false;
    }
    *body = *next_body;
    *lifecycle = *next_lifecycle;
    *result = *next_result;
    return true;
}

static bool begin_placement(NativeArcadeBody *body,
                            NativeArcadePlayerLifecycle *lifecycle,
                            NativeArcadePlayerActionResult *result)
{
    body->velocity_x = 0;
    body->velocity_y = 0;
    if (body->state == NATIVE_ARCADE_MARBLE_STATE_6) {
        body->active = NATIVE_ARCADE_BODY_STATE_3;
    }
    if (!push_action(result, NATIVE_ARCADE_PLAYER_ACTION_PLACE,
                     PLACEMENT_MODE)) {
        return false;
    }
    /* Fields set by the synchronous placement body which this sidecar owns. */
    body->velocity_z = 0;
    body->counter_56 = 0;
    body->support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    body->surface_tag = 0;
    lifecycle->hold_22 = 0;
    lifecycle->hold_26 = 0;
    set_animation(lifecycle, NATIVE_ARCADE_PLAYER_ANIMATION_NONE);
    lifecycle->recovery_active = false;
    body->state = NATIVE_ARCADE_MARBLE_RESPAWNING;
    return push_sound(
        result,
        body->counter_57 == PRE_GAP_COUNTER
            ? NATIVE_ARCADE_PLAYER_SOUND_RESPAWN_SPECIAL
            : NATIVE_ARCADE_PLAYER_SOUND_RESPAWN);
}

static bool begin_shatter(NativeArcadeBody *body,
                          NativeArcadePlayerLifecycle *lifecycle,
                          NativeArcadePlayerActionResult *result)
{
    body->velocity_x = 0;
    body->velocity_y = 0;
    if (body->state == NATIVE_ARCADE_MARBLE_STATE_6) {
        body->active = NATIVE_ARCADE_BODY_STATE_3;
    }
    if (!push_sound(result, NATIVE_ARCADE_PLAYER_SOUND_SHATTER)) {
        return false;
    }
    body->active = NATIVE_ARCADE_BODY_DYING;
    set_animation(lifecycle, NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER);
    lifecycle->animation_tick = 0;
    lifecycle->recovery_active = false;
    body->counter_56 = 2;
    body->state = NATIVE_ARCADE_MARBLE_SHATTERING;
    return true;
}

static bool kill_to_placement(NativeArcadeBody *body,
                              NativeArcadePlayerLifecycle *lifecycle,
                              NativeArcadePlayerActionResult *result,
                              uint8_t counter)
{
    if (!push_reset_sounds(result) ||
        !push_sound(result, NATIVE_ARCADE_PLAYER_SOUND_LAND_A)) {
        return false;
    }
    body->counter_57 = (int8_t)counter;
    return begin_placement(body, lifecycle, result);
}

bool native_arcade_player_lifecycle_pre_gap(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    int32_t floor_z,
    NativeArcadePlayerActionResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadePlayerActionResult next_result;

    if (body == NULL || lifecycle == NULL || result == NULL ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        !shared_body_state(body->state)) {
        return false;
    }
    next_body = *body;
    next_lifecycle = *lifecycle;
    result_init(&next_result, NATIVE_ARCADE_PLAYER_TRANSITION_NONE);
    if (long_sub(floor_z, body->z) > PRE_GAP_LIMIT) {
        next_result.transition =
            NATIVE_ARCADE_PLAYER_TRANSITION_PRE_GAP_KILL;
        if (!kill_to_placement(&next_body, &next_lifecycle, &next_result,
                               PRE_GAP_COUNTER)) {
            return false;
        }
    }
    return commit(body, lifecycle, result, &next_body, &next_lifecycle,
                  &next_result);
}

bool native_arcade_player_lifecycle_land(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    uint8_t severity,
    NativeArcadePlayerActionResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadePlayerActionResult next_result;
    ArcadeStunState stun;
    uint8_t old_state;
    bool recoverable;

    if (body == NULL || lifecycle == NULL || result == NULL ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        !shared_body_state(body->state) ||
        body->support != NATIVE_ARCADE_SUPPORT_GROUNDED ||
        body->velocity_z != 0) {
        return false;
    }
    next_body = *body;
    next_lifecycle = *lifecycle;
    result_init(&next_result,
                NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERABLE_LANDING);
    old_state = next_body.state;
    if (old_state == NATIVE_ARCADE_MARBLE_STATE_6) {
        next_body.active = NATIVE_ARCADE_BODY_STATE_3;
    }
    next_body.state = NATIVE_ARCADE_MARBLE_RECOVERING;
    next_lifecycle.recovery_active = true;
    stun.level = (uint8_t)next_body.counter_56;
    stun.target = (uint8_t)next_body.counter_57;
    stun.active = true;
    recoverable = arcade_physics_add_stun(&stun, severity);
    next_body.counter_56 = (int8_t)stun.level;
    next_body.counter_57 = (int8_t)stun.target;

    if (recoverable) {
        if (old_state != NATIVE_ARCADE_MARBLE_RECOVERING) {
            begin_recovery_animation(
                &next_lifecycle,
                NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_ENTRY);
            if (!push_sound(&next_result,
                            NATIVE_ARCADE_PLAYER_SOUND_RECOVER)) {
                return false;
            }
        }
    } else {
        bool safe_selector = next_lifecycle.fatal_selector_20 >= -15 &&
                             next_lifecycle.fatal_selector_20 <= 239;
        if (old_state == NATIVE_ARCADE_MARBLE_RECOVERING ||
            old_state == NATIVE_ARCADE_MARBLE_STUNNED) {
            if (!push_reset_sounds(&next_result)) return false;
            next_body.counter_56 = 1;
            begin_recovery_animation(
                &next_lifecycle,
                NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_RESET);
        }
        if (safe_selector) {
            next_result.transition =
                NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_SHATTER;
            if (!begin_shatter(&next_body, &next_lifecycle, &next_result)) {
                return false;
            }
        } else {
            next_result.transition =
                NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_PLACEMENT;
            next_body.counter_57 = OTHER_PLACEMENT_COUNTER;
            if (!begin_placement(&next_body, &next_lifecycle,
                                 &next_result)) {
                return false;
            }
        }
    }
    if (!push_landing_sounds(&next_result)) return false;
    return commit(body, lifecycle, result, &next_body, &next_lifecycle,
                  &next_result);
}

bool native_arcade_player_lifecycle_height_fall(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    int32_t floor_z,
    NativeArcadePlayerActionResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadePlayerActionResult next_result;

    if (body == NULL || lifecycle == NULL || result == NULL ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        !shared_body_state(body->state)) {
        return false;
    }
    next_body = *body;
    next_lifecycle = *lifecycle;
    result_init(&next_result, NATIVE_ARCADE_PLAYER_TRANSITION_NONE);
    if (body->support == NATIVE_ARCADE_SUPPORT_AIRBORNE &&
        floor_z < body->z &&
        long_sub(body->last_ground_z, body->z) > HEIGHT_FALL_LIMIT) {
        next_result.transition = NATIVE_ARCADE_PLAYER_TRANSITION_HEIGHT_FALL;
        if (!kill_to_placement(&next_body, &next_lifecycle, &next_result,
                               OTHER_PLACEMENT_COUNTER)) {
            return false;
        }
    }
    return commit(body, lifecycle, result, &next_body, &next_lifecycle,
                  &next_result);
}

static bool finish_tail(NativeArcadeBody *body,
                        NativeArcadePlayerLifecycle *lifecycle,
                        NativeArcadePlayerActionResult *result)
{
    if (!push_reset_sounds(result)) return false;
    body->state = NATIVE_ARCADE_MARBLE_NORMAL;
    set_animation(lifecycle, NATIVE_ARCADE_PLAYER_ANIMATION_NONE);
    lifecycle->recovery_active = false;
    return push_action(result,
                       NATIVE_ARCADE_PLAYER_ACTION_ORIENTATION_BODY, 0);
}

bool native_arcade_player_lifecycle_recovery_tail(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadePlayerActionResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadePlayerActionResult next_result;
    ArcadeStunState stun;

    if (body == NULL || lifecycle == NULL || result == NULL ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        body->state != NATIVE_ARCADE_MARBLE_RECOVERING) {
        return false;
    }
    next_body = *body;
    next_lifecycle = *lifecycle;
    result_init(&next_result,
                NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_STEP);
    stun.level = (uint8_t)next_body.counter_56;
    stun.target = (uint8_t)next_body.counter_57;
    stun.active = next_lifecycle.recovery_active;
    arcade_physics_step_stun(&stun);
    next_body.counter_56 = (int8_t)stun.level;
    next_body.counter_57 = (int8_t)stun.target;
    next_lifecycle.recovery_active = stun.active;
    if (!stun.active) {
        next_result.transition =
            NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_COMPLETE;
        if (!finish_tail(&next_body, &next_lifecycle, &next_result)) {
            return false;
        }
    }
    return commit(body, lifecycle, result, &next_body, &next_lifecycle,
                  &next_result);
}

bool native_arcade_player_lifecycle_stun_tail(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadePlayerActionResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadePlayerActionResult next_result;

    if (body == NULL || lifecycle == NULL || result == NULL ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        body->state != NATIVE_ARCADE_MARBLE_STUNNED) {
        return false;
    }
    next_body = *body;
    next_lifecycle = *lifecycle;
    result_init(&next_result, NATIVE_ARCADE_PLAYER_TRANSITION_STUN_STEP);
    if (next_body.counter_56 != 0) --next_body.counter_56;
    if (next_body.counter_56 == 0) {
        next_result.transition =
            NATIVE_ARCADE_PLAYER_TRANSITION_STUN_COMPLETE;
        if (!finish_tail(&next_body, &next_lifecycle, &next_result)) {
            return false;
        }
    }
    return commit(body, lifecycle, result, &next_body, &next_lifecycle,
                  &next_result);
}

bool native_arcade_player_lifecycle_hold_release(
    NativeArcadeBody *post_hold_body,
    NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeDispatchResult *dispatch,
    NativeArcadePlayerActionResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadePlayerActionResult next_result;

    if (post_hold_body == NULL || lifecycle == NULL || dispatch == NULL ||
        result == NULL || dispatch->event_count >
                              NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY ||
        !dispatch->hold_released ||
        !lifecycle_base_valid(post_hold_body, lifecycle) ||
        (lifecycle->recovery_active &&
         !recovery_animation(lifecycle->animation)) ||
        post_hold_body->active == NATIVE_ARCADE_BODY_ABSENT ||
        post_hold_body->state != NATIVE_ARCADE_MARBLE_NORMAL ||
        post_hold_body->surface_tag != 0) {
        return false;
    }
    next_body = *post_hold_body;
    next_lifecycle = *lifecycle;
    result_init(&next_result,
                NATIVE_ARCADE_PLAYER_TRANSITION_HOLD_RELEASE);
    next_lifecycle.hold_22 = 0;
    next_lifecycle.hold_26 = 0;
    next_lifecycle.recovery_active = false;
    return commit(post_hold_body, lifecycle, result, &next_body,
                  &next_lifecycle, &next_result);
}
