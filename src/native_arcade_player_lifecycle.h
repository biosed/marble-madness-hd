#ifndef MARBLE_NATIVE_ARCADE_PLAYER_LIFECYCLE_H
#define MARBLE_NATIVE_ARCADE_PLAYER_LIFECYCLE_H

#include "arcade_physics.h"
#include "native_arcade_actors.h"
#include "native_arcade_dispatch.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Dormant value owner for the player-only fields which are not in
 * NativeArcadeBody. It reads no ROM and calls no game, renderer or audio code.
 * Every mutator works on local copies and publishes body, sidecar and result
 * together only after the complete transition validates.
 */
enum {
    NATIVE_ARCADE_PLAYER_ACTION_CAPACITY = 6,
    NATIVE_ARCADE_PLAYER_SOUND_SHATTER = 0x38,
    NATIVE_ARCADE_PLAYER_SOUND_RECOVER = 0x39,
    NATIVE_ARCADE_PLAYER_SOUND_RESET_A = 0x3A,
    NATIVE_ARCADE_PLAYER_SOUND_RESET_B = 0x3B,
    NATIVE_ARCADE_PLAYER_SOUND_RESPAWN_SPECIAL = 0x3C,
    NATIVE_ARCADE_PLAYER_SOUND_RESPAWN = 0x3D,
    NATIVE_ARCADE_PLAYER_SOUND_LAND_A = 0x46,
    NATIVE_ARCADE_PLAYER_SOUND_LAND_B = 0x5D,
};

/* Semantic, relocatable representation of the raw long cursor at player +$5A. */
typedef enum NativeArcadePlayerAnimation {
    NATIVE_ARCADE_PLAYER_ANIMATION_NONE = 0,
    NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_ENTRY,
    NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP,
    NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_RESET,
    NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER,
    NATIVE_ARCADE_PLAYER_ANIMATION_COUNT,
} NativeArcadePlayerAnimation;

typedef struct NativeArcadePlayerLifecycle {
    int16_t fatal_selector_20; /* signed word +$20 */
    uint32_t hold_22;          /* opaque long +$22 */
    uint32_t hold_26;          /* opaque long +$26 */
    uint8_t animation;         /* semantic sequence containing +$5A */
    uint8_t animation_cursor;  /* entry index within that sequence */
    uint8_t animation_tick;    /* +$5F */
    uint8_t animation_rate;    /* +$60 */
    /* State 1 remains active even when both raw counters are zero. */
    bool recovery_active;
} NativeArcadePlayerLifecycle;

typedef enum NativeArcadePlayerActionType {
    /* value is the raw sound-CPU command. */
    NATIVE_ARCADE_PLAYER_ACTION_SOUND = 0,
    /* Exact synchronous placement call, mode 4. value is 4. */
    NATIVE_ARCADE_PLAYER_ACTION_PLACE,
    /* Exact orientation/projection body which follows a completed tail. */
    NATIVE_ARCADE_PLAYER_ACTION_ORIENTATION_BODY,
    NATIVE_ARCADE_PLAYER_ACTION_TYPE_COUNT,
} NativeArcadePlayerActionType;

typedef struct NativeArcadePlayerAction {
    uint8_t type;
    uint8_t value;
} NativeArcadePlayerAction;

typedef enum NativeArcadePlayerTransition {
    NATIVE_ARCADE_PLAYER_TRANSITION_NONE = 0,
    NATIVE_ARCADE_PLAYER_TRANSITION_PRE_GAP_KILL,
    NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERABLE_LANDING,
    NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_SHATTER,
    NATIVE_ARCADE_PLAYER_TRANSITION_FATAL_PLACEMENT,
    NATIVE_ARCADE_PLAYER_TRANSITION_HEIGHT_FALL,
    NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_STEP,
    NATIVE_ARCADE_PLAYER_TRANSITION_RECOVERY_COMPLETE,
    NATIVE_ARCADE_PLAYER_TRANSITION_STUN_STEP,
    NATIVE_ARCADE_PLAYER_TRANSITION_STUN_COMPLETE,
    NATIVE_ARCADE_PLAYER_TRANSITION_HOLD_RELEASE,
    NATIVE_ARCADE_PLAYER_TRANSITION_COUNT,
} NativeArcadePlayerTransition;

/* Exact external calls in execution order; field mutations are in body/sidecar. */
typedef struct NativeArcadePlayerActionResult {
    NativeArcadePlayerAction actions[NATIVE_ARCADE_PLAYER_ACTION_CAPACITY];
    size_t action_count;
    uint8_t transition;
} NativeArcadePlayerActionResult;

void native_arcade_player_lifecycle_init(NativeArcadePlayerLifecycle *lifecycle);

/* The checked value boundary shared by every operation. */
bool native_arcade_player_lifecycle_valid(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle);

/* Explicit projection to the existing physics value; no persistent duplicate. */
bool native_arcade_player_lifecycle_stun_value(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    ArcadeStunState *stun);

bool native_arcade_player_action_result_valid(
    const NativeArcadePlayerActionResult *result);

/* Pre-integration floor-minus-player gap, strict and 32-bit wrapped. */
bool native_arcade_player_lifecycle_pre_gap(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    int32_t floor_z,
    NativeArcadePlayerActionResult *result);

/* Player landing after support has made the body grounded and stopped Z. */
bool native_arcade_player_lifecycle_land(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    uint8_t severity,
    NativeArcadePlayerActionResult *result);

/* Post-resolution airborne height-fall gate, including floor-below-player. */
bool native_arcade_player_lifecycle_height_fall(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    int32_t floor_z,
    NativeArcadePlayerActionResult *result);

/* State-1 and state-5 top-level tails. */
bool native_arcade_player_lifecycle_recovery_tail(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadePlayerActionResult *result);
bool native_arcade_player_lifecycle_stun_tail(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadePlayerActionResult *result);

/* Consume only the release flag; dispatcher events remain dispatcher-owned. */
bool native_arcade_player_lifecycle_hold_release(
    NativeArcadeBody *post_hold_body,
    NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeDispatchResult *dispatch,
    NativeArcadePlayerActionResult *result);

#endif
