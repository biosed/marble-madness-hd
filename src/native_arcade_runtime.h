#ifndef MARBLE_NATIVE_ARCADE_RUNTIME_H
#define MARBLE_NATIVE_ARCADE_RUNTIME_H

#include <stdbool.h>
#include <stdint.h>

#include "native_arcade_progress.h"
#include "native_arcade_respawn.h"
#include "native_arcade_stream.h"
#include "native_course.h"
#include "native_course_dynamic.h"

/*
 * Immutable, ROM-free binding evidence. NativeGame still has no reader: these
 * descriptors only prove that independently audited tables belong to one race
 * and one compiled course revision.
 */
enum {
    NATIVE_ARCADE_RUNTIME_SCHEMA_MAJOR = 1,
    NATIVE_ARCADE_RUNTIME_SCHEMA_MINOR = 0,
    NATIVE_ARCADE_SETUP_PREVIOUS_SECTOR = -2,
    NATIVE_ARCADE_SETUP_SECTOR = 0,
};

typedef enum NativeArcadeRuntimeComponent {
    NATIVE_ARCADE_RUNTIME_STREAM = UINT32_C(1) << 0,
    NATIVE_ARCADE_RUNTIME_DYNAMIC = UINT32_C(1) << 1,
    NATIVE_ARCADE_RUNTIME_ACTORS = UINT32_C(1) << 2,
    NATIVE_ARCADE_RUNTIME_REGION = UINT32_C(1) << 3,
    NATIVE_ARCADE_RUNTIME_RESPAWN = UINT32_C(1) << 4,
    NATIVE_ARCADE_RUNTIME_DISPATCHER = UINT32_C(1) << 5,
    NATIVE_ARCADE_RUNTIME_LANDING = UINT32_C(1) << 6,
} NativeArcadeRuntimeComponent;

#define NATIVE_ARCADE_RUNTIME_KNOWN_COMPONENTS                            \
    (NATIVE_ARCADE_RUNTIME_STREAM | NATIVE_ARCADE_RUNTIME_DYNAMIC |       \
     NATIVE_ARCADE_RUNTIME_ACTORS | NATIVE_ARCADE_RUNTIME_REGION |        \
     NATIVE_ARCADE_RUNTIME_RESPAWN | NATIVE_ARCADE_RUNTIME_DISPATCHER |   \
     NATIVE_ARCADE_RUNTIME_LANDING)

#define NATIVE_ARCADE_RUNTIME_TABLE_COMPONENTS                            \
    (NATIVE_ARCADE_RUNTIME_REGION | NATIVE_ARCADE_RUNTIME_RESPAWN |       \
     NATIVE_ARCADE_RUNTIME_DISPATCHER | NATIVE_ARCADE_RUNTIME_LANDING)

/* The only complete, validated subset available at this dormant stage. */
#define NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS                          \
    (NATIVE_ARCADE_RUNTIME_STREAM | NATIVE_ARCADE_RUNTIME_DYNAMIC |       \
     NATIVE_ARCADE_RUNTIME_ACTORS | NATIVE_ARCADE_RUNTIME_REGION |        \
     NATIVE_ARCADE_RUNTIME_RESPAWN | NATIVE_ARCADE_RUNTIME_DISPATCHER)

struct NativeArcadeDispatcherTable;
struct NativeArcadeLandingTable;

/*
 * Region, respawn and the immutable dispatcher descriptor are bound as one
 * per-race unit. Landing remains canonically absent. This is binding evidence
 * only: it neither creates nor advances dispatcher slots or timers.
 */
typedef struct NativeArcadeRaceTables {
    uint64_t identity;
    uint16_t schema_major;
    uint16_t schema_minor;
    uint32_t components;
    uint8_t race;
    uint8_t reserved[3];
    const NativeArcadeRegionTable *region;
    const NativeArcadeRespawnTable *respawn;
    const struct NativeArcadeDispatcherTable *dispatcher;
    const struct NativeArcadeLandingTable *landing;
} NativeArcadeRaceTables;

typedef struct NativeArcadeRuntime {
    uint64_t identity;
    uint16_t schema_major;
    uint16_t schema_minor;
    uint32_t components;
    uint8_t race;
    uint8_t reserved[3];

    uint32_t course_id;
    uint16_t course_version_major;
    uint16_t course_version_minor;
    uint64_t course_content_hash;

    NativeArcadeStreamSpec stream;
    int8_t setup_previous_sector;
    int8_t setup_sector;
    uint16_t setup_reserved;

    const NativeCourseDynamicSidecar *dynamic;
    uint64_t dynamic_identity;
    const NativeArcadeRaceTables *tables;
    uint64_t tables_identity;
    uint64_t actor_tables_identity;
} NativeArcadeRuntime;

/* Domain-separated, fixed-width, field-wise FNV-1a-64. */
uint64_t native_arcade_race_tables_identity(
    const NativeArcadeRaceTables *tables);
uint64_t native_arcade_runtime_identity(
    const NativeArcadeRuntime *runtime);

bool native_arcade_race_tables_valid(
    const NativeArcadeRaceTables *tables);

/*
 * Full read-only validation. required_components selects the caller's gate;
 * failure changes no descriptor, course or runtime state.
 */
bool native_arcade_runtime_validate(
    const NativeArcadeRuntime *runtime,
    const NativeCourseAsset *course,
    uint32_t required_components);

#endif
