#ifndef MARBLE_NATIVE_ARCADE_BARRIER_H
#define MARBLE_NATIVE_ARCADE_BARRIER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native_course.h"

/*
 * Dormant fixed-point terrain-wall provider for the decoded Practice and
 * Beginner arcade bodies.  X/Y and their velocities are signed Q19 cells;
 * Z and its velocity are signed Q16 raw-height units.  body_start_* is the
 * position saved before this body's integration.
 *
 * The provider performs no float conversion.  It owns no scheduler, course
 * dynamics, rendering, audio or NativeGame state.  The course and overlay are
 * borrowed immutable values owned by the enclosing transaction.
 */
typedef struct NativeArcadeBarrierBody {
    int32_t x;
    int32_t y;
    int32_t z;
    int32_t velocity_x;
    int32_t velocity_y;
    int32_t velocity_z;
    int32_t body_start_x;
    int32_t body_start_y;
    int32_t body_start_z;
} NativeArcadeBarrierBody;

typedef enum NativeArcadeBarrierStatus {
    NATIVE_ARCADE_BARRIER_OK = 0,
    NATIVE_ARCADE_BARRIER_INVALID_ARGUMENT,
    NATIVE_ARCADE_BARRIER_INVALID_COURSE,
    NATIVE_ARCADE_BARRIER_UNSUPPORTED_COURSE,
    NATIVE_ARCADE_BARRIER_UNSUPPORTED_GEOMETRY,
    NATIVE_ARCADE_BARRIER_INVALID_PROVIDER,
    NATIVE_ARCADE_BARRIER_OVERLAY_NOT_CURRENT,
    NATIVE_ARCADE_BARRIER_UNRESOLVED_TERRAIN,
} NativeArcadeBarrierStatus;

/*
 * One-time validation result for a borrowed immutable course.  Callers must
 * not manufacture this value or mutate the course after initialization.
 */
typedef struct NativeArcadeBarrierProvider {
    const NativeCourseAsset *course;
    uint64_t content_hash;
    size_t wall_count;
    uint32_t required_features;
    uint32_t course_id;
    bool proxy_walls;
} NativeArcadeBarrierProvider;

typedef struct NativeArcadeBarrierResult {
    NativeArcadeBarrierBody body;
    /* Axes restored by terrain, physical raw-zero sides, then proxy bars. */
    uint8_t terrain_restore_axes;
    uint8_t raw_zero_restore_axes;
    uint8_t proxy_restore_axes;
    uint8_t restore_axes;
    /* FUN_1BAB2 is due after any restored X or Y axis. */
    bool grid_dirty;
} NativeArcadeBarrierResult;

/*
 * Validate and bind one exact Practice/Beginner course.  Valid but unproved
 * geometry families return a typed unsupported status.  On failure, provider
 * is unchanged.
 */
NativeArcadeBarrierStatus native_arcade_barrier_provider_init(
    const NativeCourseAsset *course, NativeArcadeBarrierProvider *provider);

/*
 * Resolve one post-integration body in decoded order:
 *
 *   1. the exact terrain-step rule, restoring full body-start axes;
 *   2. Practice's retained physical raw-zero confinement sides;
 *   3. Practice's decoded authored-wall proxy boxes and endpoint caps.
 *
 * overlay must validate as the current immutable dynamic snapshot for course.
 * Terrain/proxy detection reads the signed high words seen by the 68010;
 * raw-zero sides use the authoritative full Q19/Q16 contact footprint.
 * Restoration, wrapped velocity negation and every untouched field preserve
 * all fixed-point bits.  On any non-OK status, result is unchanged.
 */
NativeArcadeBarrierStatus native_arcade_barrier_resolve(
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeBarrierBody *body,
    NativeArcadeBarrierResult *result);

#endif
