#include "native_arcade_runtime.h"

#include "native_arcade_actors.h"
#include "native_arcade_dispatch_tables.h"

static uint64_t hash_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
}

static uint64_t hash_u16(uint64_t hash, uint16_t value)
{
    hash = hash_byte(hash, (uint8_t)value);
    return hash_byte(hash, (uint8_t)(value >> 8));
}

static uint64_t hash_u32(uint64_t hash, uint32_t value)
{
    hash = hash_u16(hash, (uint16_t)value);
    return hash_u16(hash, (uint16_t)(value >> 16));
}

static uint64_t hash_u64(uint64_t hash, uint64_t value)
{
    hash = hash_u32(hash, (uint32_t)value);
    return hash_u32(hash, (uint32_t)(value >> 32));
}

static uint64_t hash_domain(uint64_t hash, const char *domain)
{
    while (*domain != '\0') {
        hash = hash_byte(hash, (uint8_t)*domain);
        ++domain;
    }
    return hash;
}

static bool reserved_zero(const uint8_t reserved[3])
{
    return reserved[0] == 0 && reserved[1] == 0 && reserved[2] == 0;
}

static bool expected_region_for_race(
    uint8_t race, const NativeArcadeRegionTable *region)
{
    if (race == NATIVE_ARCADE_RACE_PRACTICE) {
        return region->byte_count == 66 &&
               region->identity == UINT64_C(0x38eea72d3ce4162e);
    }
    if (race == NATIVE_ARCADE_RACE_BEGINNER) {
        return region->byte_count == 102 &&
               region->identity == UINT64_C(0x96309fa1517ebed9);
    }
    return false;
}

static bool expected_respawn_for_race(
    uint8_t race, const NativeArcadeRespawnTable *respawn)
{
    if (race == NATIVE_ARCADE_RACE_PRACTICE) {
        return respawn->byte_count == 240 &&
               respawn->identity == UINT64_C(0xb6dacde9f0976ec1);
    }
    if (race == NATIVE_ARCADE_RACE_BEGINNER) {
        return respawn->byte_count == 320 &&
               respawn->identity == UINT64_C(0x4d5ba4b21fc36d47);
    }
    return false;
}

static bool expected_dispatcher_for_race(
    uint8_t race, const NativeArcadeDispatcherTable *dispatcher)
{
    if (race == NATIVE_ARCADE_RACE_PRACTICE) {
        return dispatcher->record_count == 13 &&
               dispatcher->identity == UINT64_C(0x83b4e969560f9cc8);
    }
    if (race == NATIVE_ARCADE_RACE_BEGINNER) {
        return dispatcher->record_count == 9 &&
               dispatcher->identity == UINT64_C(0xc82f6fc37f1d3244);
    }
    return false;
}

uint64_t native_arcade_race_tables_identity(
    const NativeArcadeRaceTables *tables)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    uint64_t region_identity = 0;
    uint64_t region_bytes = 0;
    uint64_t respawn_identity = 0;
    uint64_t respawn_bytes = 0;
    uint64_t dispatcher_identity = 0;
    if (tables == NULL) return 0;
    if (tables->region != NULL) {
        region_identity = tables->region->identity;
        region_bytes = (uint64_t)tables->region->byte_count;
    }
    if (tables->respawn != NULL) {
        respawn_identity = tables->respawn->identity;
        respawn_bytes = tables->respawn->byte_count;
    }
    if (tables->dispatcher != NULL) {
        dispatcher_identity = tables->dispatcher->identity;
    }
    hash = hash_domain(hash, "native-arcade-race-tables-v1");
    hash = hash_u16(hash, tables->schema_major);
    hash = hash_u16(hash, tables->schema_minor);
    hash = hash_u32(hash, tables->components);
    hash = hash_byte(hash, tables->race);
    hash = hash_u64(hash, region_identity);
    hash = hash_u64(hash, region_bytes);
    hash = hash_u64(hash, respawn_identity);
    hash = hash_u64(hash, respawn_bytes);
    /* These positions were reserved by v1 for dispatcher and landing. */
    hash = hash_u64(hash, dispatcher_identity);
    hash = hash_u64(hash, 0);
    return hash;
}

uint64_t native_arcade_runtime_identity(
    const NativeArcadeRuntime *runtime)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    if (runtime == NULL) return 0;
    hash = hash_domain(hash, "native-arcade-runtime-v1");
    hash = hash_u16(hash, runtime->schema_major);
    hash = hash_u16(hash, runtime->schema_minor);
    hash = hash_u32(hash, runtime->components);
    hash = hash_byte(hash, runtime->race);
    hash = hash_u32(hash, runtime->course_id);
    hash = hash_u16(hash, runtime->course_version_major);
    hash = hash_u16(hash, runtime->course_version_minor);
    hash = hash_u64(hash, runtime->course_content_hash);
    hash = hash_u16(hash, (uint16_t)runtime->stream.axis_min);
    hash = hash_u16(hash, runtime->stream.axis_span);
    hash = hash_u16(hash, (uint16_t)runtime->stream.z_origin_high);
    hash = hash_byte(hash, runtime->stream.selector);
    hash = hash_byte(hash, (uint8_t)runtime->setup_previous_sector);
    hash = hash_byte(hash, (uint8_t)runtime->setup_sector);
    hash = hash_u64(hash, runtime->dynamic_identity);
    hash = hash_u64(hash, runtime->tables_identity);
    hash = hash_u64(hash, runtime->actor_tables_identity);
    return hash;
}

bool native_arcade_race_tables_valid(
    const NativeArcadeRaceTables *tables)
{
    bool has_region;
    bool has_respawn;
    bool has_dispatcher;
    if (tables == NULL || tables->identity == 0 ||
        tables->schema_major != NATIVE_ARCADE_RUNTIME_SCHEMA_MAJOR ||
        tables->schema_minor != NATIVE_ARCADE_RUNTIME_SCHEMA_MINOR ||
        tables->race > NATIVE_ARCADE_RACE_BEGINNER ||
        !reserved_zero(tables->reserved) ||
        (tables->components &
         ~(uint32_t)NATIVE_ARCADE_RUNTIME_TABLE_COMPONENTS) != 0) {
        return false;
    }
    has_region = (tables->components & NATIVE_ARCADE_RUNTIME_REGION) != 0;
    has_respawn = (tables->components & NATIVE_ARCADE_RUNTIME_RESPAWN) != 0;
    has_dispatcher =
        (tables->components & NATIVE_ARCADE_RUNTIME_DISPATCHER) != 0;
    if (!has_region || !has_respawn || !has_dispatcher ||
        (tables->region != NULL) != has_region ||
        (tables->respawn != NULL) != has_respawn ||
        (tables->dispatcher != NULL) != has_dispatcher ||
        (tables->components & NATIVE_ARCADE_RUNTIME_LANDING) != 0 ||
        tables->landing != NULL) {
        return false;
    }
    if (has_region &&
        (!native_arcade_region_descriptor_valid(tables->region) ||
         !expected_region_for_race(tables->race, tables->region))) {
        return false;
    }
    if (has_respawn &&
        (!native_arcade_respawn_descriptor_valid(tables->respawn) ||
         !expected_respawn_for_race(tables->race, tables->respawn))) {
        return false;
    }
    if (has_dispatcher &&
        (!native_arcade_dispatcher_table_canonical(tables->dispatcher) ||
         !expected_dispatcher_for_race(tables->race,
                                       tables->dispatcher))) {
        return false;
    }
    return native_arcade_race_tables_identity(tables) == tables->identity;
}

static bool expected_course_for_race(uint8_t race, uint32_t course_id)
{
    if (race == NATIVE_ARCADE_RACE_PRACTICE) {
        return course_id == NATIVE_COURSE_ID_PRACTICE;
    }
    if (race == NATIVE_ARCADE_RACE_BEGINNER) {
        return course_id == NATIVE_COURSE_ID_BEGINNER;
    }
    return false;
}

static bool expected_stream_for_race(
    uint8_t race, const NativeArcadeStreamSpec *stream)
{
    NativeArcadeStreamSpec expected;
    if (race == NATIVE_ARCADE_RACE_PRACTICE) {
        expected = native_arcade_stream_practice_spec();
    } else if (race == NATIVE_ARCADE_RACE_BEGINNER) {
        expected = native_arcade_stream_beginner_spec();
    } else {
        return false;
    }
    return stream->axis_min == expected.axis_min &&
           stream->axis_span == expected.axis_span &&
           stream->z_origin_high == expected.z_origin_high &&
           stream->selector == expected.selector;
}

bool native_arcade_runtime_validate(
    const NativeArcadeRuntime *runtime,
    const NativeCourseAsset *course,
    uint32_t required_components)
{
    uint32_t table_components;
    bool has_dynamic;
    bool has_actors;
    bool has_tables;
    uint64_t actor_identity;
    if (runtime == NULL || runtime->identity == 0 ||
        runtime->schema_major != NATIVE_ARCADE_RUNTIME_SCHEMA_MAJOR ||
        runtime->schema_minor != NATIVE_ARCADE_RUNTIME_SCHEMA_MINOR ||
        runtime->race > NATIVE_ARCADE_RACE_BEGINNER ||
        !reserved_zero(runtime->reserved) || runtime->setup_reserved != 0 ||
        (runtime->components &
         ~(uint32_t)NATIVE_ARCADE_RUNTIME_KNOWN_COMPONENTS) != 0 ||
        (required_components &
         ~(uint32_t)NATIVE_ARCADE_RUNTIME_KNOWN_COMPONENTS) != 0 ||
        (runtime->components & required_components) != required_components ||
        (runtime->components & NATIVE_ARCADE_RUNTIME_STREAM) == 0 ||
        !native_arcade_stream_spec_valid(&runtime->stream) ||
        !expected_stream_for_race(runtime->race, &runtime->stream) ||
        runtime->setup_previous_sector !=
            NATIVE_ARCADE_SETUP_PREVIOUS_SECTOR ||
        runtime->setup_sector != NATIVE_ARCADE_SETUP_SECTOR ||
        !native_course_validate(course, NULL)) {
        return false;
    }

    if (!expected_course_for_race(runtime->race, runtime->course_id) ||
        course->course_id != runtime->course_id ||
        course->version_major != runtime->course_version_major ||
        course->version_minor != runtime->course_version_minor ||
        course->content_hash != runtime->course_content_hash) {
        return false;
    }

    has_dynamic =
        (runtime->components & NATIVE_ARCADE_RUNTIME_DYNAMIC) != 0;
    if ((runtime->dynamic != NULL) != has_dynamic ||
        (runtime->dynamic_identity != 0) != has_dynamic) {
        return false;
    }
    if (has_dynamic &&
        (runtime->dynamic->identity != runtime->dynamic_identity ||
         native_course_dynamic_sidecar_hash(runtime->dynamic) !=
             runtime->dynamic_identity ||
         !native_course_dynamic_sidecar_targets_course(runtime->dynamic,
                                                       course))) {
        return false;
    }

    has_actors = (runtime->components & NATIVE_ARCADE_RUNTIME_ACTORS) != 0;
    actor_identity = native_arcade_actors_table_identity(runtime->race);
    if ((runtime->actor_tables_identity != 0) != has_actors ||
        (has_actors && (actor_identity == 0 ||
                        runtime->actor_tables_identity != actor_identity))) {
        return false;
    }

    table_components = runtime->components &
                       NATIVE_ARCADE_RUNTIME_TABLE_COMPONENTS;
    has_tables = table_components != 0;
    if ((runtime->tables != NULL) != has_tables ||
        (runtime->tables_identity != 0) != has_tables) {
        return false;
    }
    if (has_tables &&
        (!native_arcade_race_tables_valid(runtime->tables) ||
         runtime->tables->race != runtime->race ||
         runtime->tables->components != table_components ||
         runtime->tables->identity != runtime->tables_identity)) {
        return false;
    }

    return native_arcade_runtime_identity(runtime) == runtime->identity;
}
