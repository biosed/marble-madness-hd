#ifndef MARBLE_NATIVE_ARCADE_PLAYER_BODY_TRANSACTION_PRIVATE_H
#define MARBLE_NATIVE_ARCADE_PLAYER_BODY_TRANSACTION_PRIVATE_H

#include "native_arcade_player_body_transaction.h"
#include "native_arcade_dispatch_tables.h"

enum {
    NATIVE_ARCADE_PLAYER_BODY_AUTHORITY_RANGES = 128,
};

typedef struct NativeArcadePlayerBodyAuthorityRange {
    const unsigned char *start;
    size_t size;
} NativeArcadePlayerBodyAuthorityRange;

typedef struct NativeArcadePlayerBodyBarrierSeal {
    const NativeCourseAsset *course;
    uint64_t content_hash;
    size_t wall_count;
    uint32_t required_features;
    uint32_t course_id;
    uint8_t proxy_walls;
} NativeArcadePlayerBodyBarrierSeal;

typedef struct NativeArcadePlayerBodyBindingPrivate {
    const NativeArcadePlayerBodyBinding *self;
    const NativeArcadePlayerBodyBinding *sealed_self;
    uint64_t magic;
    uint64_t sealed_magic;
    uint64_t semantic_seal;
    uint64_t sealed_semantic_seal;

    const NativeCourseAsset *course;
    const NativeCourseAsset *sealed_course;
    const NativeArcadeRuntime *runtime;
    const NativeArcadeRuntime *sealed_runtime;
    const NativeCourseDynamicRuntime *dynamic_runtime;
    const NativeCourseDynamicRuntime *sealed_dynamic_runtime;
    const NativeArcadeRegionTable *region;
    const NativeArcadeRegionTable *sealed_region;
    const NativeCourseDynamicSidecar *sidecar;
    const NativeCourseDynamicSidecar *sealed_sidecar;
    NativeArcadePlayerBodyBarrierSeal barrier;
    NativeArcadePlayerBodyBarrierSeal sealed_barrier;

    const NativeArcadePlayerBodyState *input_slot;
    const NativeArcadePlayerBodyState *sealed_input_slot;
    NativeArcadePlayerBodyResult *result_slot;
    NativeArcadePlayerBodyResult *sealed_result_slot;
    void *context_slot;
    void *sealed_context_slot;
    size_t context_size;
    size_t sealed_context_size;

    NativeCourseAsset course_descriptor;
    NativeArcadeRuntime runtime_descriptor;
    NativeArcadeRaceTables tables_descriptor;
    NativeArcadeRegionTable region_descriptor;
    NativeArcadeRespawnTable respawn_descriptor;
    NativeArcadeDispatcherTable dispatcher_descriptor;
    NativeCourseDynamicSidecar sidecar_descriptor;
    NativeCourseExtension extension_descriptor;
    size_t dynamic_owner_count;
    size_t sealed_dynamic_owner_count;

    size_t authority_count;
    size_t sealed_authority_count;
    NativeArcadePlayerBodyAuthorityRange
        authority[NATIVE_ARCADE_PLAYER_BODY_AUTHORITY_RANGES];
    NativeArcadePlayerBodyAuthorityRange
        sealed_authority[NATIVE_ARCADE_PLAYER_BODY_AUTHORITY_RANGES];
} NativeArcadePlayerBodyBindingPrivate;

struct NativeArcadePlayerBodySampler {
    const struct NativeArcadePlayerBodySampler *self;
    const NativeArcadePlayerBodyBinding *binding;
    const NativeCourseAsset *course;
    const NativeCourseDynamicSnapshot *snapshot;
    uint32_t course_id;
    uint16_t course_version_major;
    uint16_t course_version_minor;
    uint64_t course_content_hash;
    uint64_t dynamic_identity;
};

_Static_assert(sizeof(NativeArcadePlayerBodyBindingPrivate) <=
                   sizeof(NativeArcadePlayerBodyBinding),
               "opaque player-body binding storage is too small");
_Static_assert(sizeof(NativeArcadePlayerBodyBinding) ==
                   NATIVE_ARCADE_PLAYER_BODY_BINDING_BYTES,
               "opaque player-body binding size changed");
_Static_assert(_Alignof(NativeArcadePlayerBodyBindingPrivate) <=
                   _Alignof(NativeArcadePlayerBodyBinding),
               "opaque player-body binding storage is under-aligned");

#endif
