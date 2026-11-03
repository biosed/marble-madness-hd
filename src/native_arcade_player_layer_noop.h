#ifndef MARBLE_NATIVE_ARCADE_PLAYER_LAYER_NOOP_H
#define MARBLE_NATIVE_ARCADE_PLAYER_LAYER_NOOP_H

#include "native_arcade_player_placement.h"

#include <stddef.h>

/*
 * Dormant exact FUN_13966 owner for the only currently bound arcade races.
 * Practice (race 0) and Beginner (race 1) return before the routine touches
 * player, shared, event or sound state.  Later races are deliberately rejected.
 */
enum {
    NATIVE_ARCADE_PLAYER_LAYER_NOOP_BINDING_BYTES = 128,
};

/* Address-bound opaque storage.  A byte copy is not a valid binding. */
typedef union NativeArcadePlayerLayerNoopBinding {
    max_align_t alignment;
    unsigned char opaque[NATIVE_ARCADE_PLAYER_LAYER_NOOP_BINDING_BYTES];
} NativeArcadePlayerLayerNoopBinding;

/*
 * Validates one canonical Practice/Beginner course/runtime/table authority.
 * Failure leaves binding and every authority byte unchanged.
 */
bool native_arcade_player_layer_noop_bind(
    NativeArcadePlayerLayerNoopBinding *binding,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime);

/* NativeArcadePlayerPlacementLayerSideEffect-compatible exact no-op. */
bool native_arcade_player_layer_noop(
    void *context,
    const NativeArcadePlayerPlacementPreparedView *prepared);

#endif
