#ifndef MARBLE_NATIVE_ARCADE_RUNTIME_H
#define MARBLE_NATIVE_ARCADE_RUNTIME_H

#include <stdint.h>

#include "native_arcade_stream.h"
#include "native_course_dynamic.h"

/*
 * Immutable per-level evidence that is safe to expose before the production
 * arcade body dispatcher exists.  A NativeLevel with no descriptor keeps the
 * legacy path.  NULL dispatcher/landing pointers explicitly mark the two
 * remaining transaction tables as unavailable; callers must not infer them.
 */
struct NativeArcadeDispatcherTable;
struct NativeArcadeLandingTable;

typedef struct NativeArcadeRuntime {
    uint8_t race;
    NativeArcadeStreamSpec stream;
    const NativeCourseDynamicSidecar *dynamic;
    const struct NativeArcadeDispatcherTable *dispatcher;
    const struct NativeArcadeLandingTable *landing;
} NativeArcadeRuntime;

#endif
