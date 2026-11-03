#ifndef MARBLE_NATIVE_ARCADE_BARRIER_PRIVATE_H
#define MARBLE_NATIVE_ARCADE_BARRIER_PRIVATE_H

#include "native_arcade_barrier.h"

enum NativeArcadeRawZeroSide {
    NATIVE_ARCADE_RAW_ZERO_SOUTH = 0,
    NATIVE_ARCADE_RAW_ZERO_EAST = 1,
    NATIVE_ARCADE_RAW_ZERO_NORTH = 2,
    NATIVE_ARCADE_RAW_ZERO_WEST = 3,
    NATIVE_ARCADE_RAW_ZERO_SIDE_COUNT = 4,
    /* A one-cell-diameter footprint contributes at most four exact faces. */
    NATIVE_ARCADE_RAW_ZERO_SUPPRESSION_MAX = 8,
};

typedef struct NativeArcadeRawZeroFace {
    uint32_t patch_id;
    uint32_t cell_index;
    uint8_t side;
} NativeArcadeRawZeroFace;

typedef struct NativeArcadeRawZeroSuppression {
    uint8_t count;
    NativeArcadeRawZeroFace
        face[NATIVE_ARCADE_RAW_ZERO_SUPPRESSION_MAX];
} NativeArcadeRawZeroSuppression;

/*
 * Private continuation used only after an independently retained terrain
 * classification.  suppression contains trusted exact transaction-owned face
 * identities, never caller policy.  The public all-in-one barrier resolver
 * deliberately supplies zero and retains its original behavior.
 */
NativeArcadeBarrierStatus
native_arcade_barrier_resolve_physical_after_terrain(
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeBarrierBody *body,
    const NativeArcadeRawZeroSuppression *suppression,
    NativeArcadeBarrierResult *result);

#endif
