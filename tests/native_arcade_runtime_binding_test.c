#include "levels_arcade_preview.h"
#include "native_arcade_actors.h"
#include "native_arcade_dispatch_tables.h"
#include "native_arcade_runtime.h"
#include "native_course_arcade_dynamic_sidecars.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const NativeLevel *practice_level(void)
{
    return native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
}

static const NativeLevel *beginner_level(void)
{
    return native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
}

static void copy_tables_semantic(NativeArcadeRaceTables *target,
                                 const NativeArcadeRaceTables *source,
                                 int poison)
{
    memset(target, poison, sizeof(*target));
    target->identity = source->identity;
    target->schema_major = source->schema_major;
    target->schema_minor = source->schema_minor;
    target->components = source->components;
    target->race = source->race;
    target->reserved[0] = 0;
    target->reserved[1] = 0;
    target->reserved[2] = 0;
    target->region = source->region;
    target->respawn = source->respawn;
    target->dispatcher = source->dispatcher;
    target->landing = source->landing;
}

static void copy_dispatcher_records_semantic(
    NativeArcadeDispatcherRecord *target,
    const NativeArcadeDispatcherRecord *source,
    uint32_t count,
    int poison)
{
    uint32_t i;
    memset(target, poison,
           (size_t)count * sizeof(NativeArcadeDispatcherRecord));
    for (i = 0; i < count; ++i) {
        target[i].window_min = source[i].window_min;
        target[i].window_max = source[i].window_max;
        target[i].x_word = source[i].x_word;
        target[i].y_word = source[i].y_word;
        target[i].z_word = source[i].z_word;
        target[i].kind = source[i].kind;
        target[i].tag = source[i].tag;
    }
}

static void copy_dispatcher_semantic(
    NativeArcadeDispatcherTable *target,
    const NativeArcadeDispatcherTable *source,
    const NativeArcadeDispatcherRecord *records,
    int poison)
{
    memset(target, poison, sizeof(*target));
    target->identity = source->identity;
    target->schema_major = source->schema_major;
    target->schema_minor = source->schema_minor;
    target->race = source->race;
    target->reserved[0] = 0;
    target->reserved[1] = 0;
    target->reserved[2] = 0;
    target->record_count = source->record_count;
    target->records = records;
}

static void copy_runtime_semantic(NativeArcadeRuntime *target,
                                  const NativeArcadeRuntime *source,
                                  int poison)
{
    memset(target, poison, sizeof(*target));
    target->identity = source->identity;
    target->schema_major = source->schema_major;
    target->schema_minor = source->schema_minor;
    target->components = source->components;
    target->race = source->race;
    target->reserved[0] = 0;
    target->reserved[1] = 0;
    target->reserved[2] = 0;
    target->course_id = source->course_id;
    target->course_version_major = source->course_version_major;
    target->course_version_minor = source->course_version_minor;
    target->course_content_hash = source->course_content_hash;
    target->stream.axis_min = source->stream.axis_min;
    target->stream.axis_span = source->stream.axis_span;
    target->stream.z_origin_high = source->stream.z_origin_high;
    target->stream.selector = source->stream.selector;
    target->setup_previous_sector = source->setup_previous_sector;
    target->setup_sector = source->setup_sector;
    target->setup_reserved = 0;
    target->dynamic = source->dynamic;
    target->dynamic_identity = source->dynamic_identity;
    target->tables = source->tables;
    target->tables_identity = source->tables_identity;
    target->actor_tables_identity = source->actor_tables_identity;
}

static void seal_tables(NativeArcadeRaceTables *tables)
{
    tables->identity = native_arcade_race_tables_identity(tables);
}

static void seal_runtime(NativeArcadeRuntime *runtime)
{
    runtime->identity = native_arcade_runtime_identity(runtime);
}

static void test_exact_mappings(void)
{
    const NativeLevel *practice = practice_level();
    const NativeLevel *beginner = beginner_level();
    const NativeArcadeRuntime *p = practice->arcade_runtime;
    const NativeArcadeRuntime *b = beginner->arcade_runtime;

    assert(p != NULL && b != NULL);
    assert(p->components == NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS);
    assert(b->components == NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS);
    assert(p->tables->components ==
           (NATIVE_ARCADE_RUNTIME_REGION | NATIVE_ARCADE_RUNTIME_RESPAWN |
            NATIVE_ARCADE_RUNTIME_DISPATCHER));
    assert(b->tables->components == p->tables->components);
    assert(p->identity == UINT64_C(0xd4b496dc0d5a0a74));
    assert(b->identity == UINT64_C(0xb71cd5aef995c316));
    assert(p->tables->identity == UINT64_C(0x946ae2b238a97b40));
    assert(b->tables->identity == UINT64_C(0xae8012fe85e99871));
    assert(p->tables->region->identity == UINT64_C(0x38eea72d3ce4162e));
    assert(b->tables->region->identity == UINT64_C(0x96309fa1517ebed9));
    assert(p->tables->respawn->identity ==
           UINT64_C(0xb6dacde9f0976ec1));
    assert(b->tables->respawn->identity ==
           UINT64_C(0x4d5ba4b21fc36d47));
    assert(p->tables->dispatcher->record_count == 13);
    assert(p->tables->dispatcher->identity ==
           UINT64_C(0x83b4e969560f9cc8));
    assert(b->tables->dispatcher->record_count == 9);
    assert(b->tables->dispatcher->identity ==
           UINT64_C(0xc82f6fc37f1d3244));
    assert(p->actor_tables_identity == UINT64_C(0xf5ac6be2b2edc7f3));
    assert(b->actor_tables_identity == UINT64_C(0xc1b6a55ebf2554ad));
    assert(native_arcade_runtime_validate(
        p, practice->course, NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));
    assert(native_arcade_runtime_validate(
        b, beginner->course, NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));
    assert(native_arcade_runtime_validate(
        p, practice->course, NATIVE_ARCADE_RUNTIME_DISPATCHER));
    assert(!native_arcade_runtime_validate(
        b, beginner->course, NATIVE_ARCADE_RUNTIME_LANDING));
    assert(p->tables->dispatcher == &native_arcade_dispatcher_practice);
    assert(b->tables->dispatcher == &native_arcade_dispatcher_beginner);
    assert(p->tables->landing == NULL && b->tables->landing == NULL);
}

static void test_relocation_and_padding(void)
{
    const NativeLevel *level = practice_level();
    const NativeArcadeRuntime *original = level->arcade_runtime;
    uint8_t region_bytes[66];
    uint8_t respawn_bytes[240];
    NativeArcadeDispatcherRecord dispatcher_records_a[13];
    NativeArcadeDispatcherRecord dispatcher_records_b[13];
    NativeArcadeRegionTable region;
    NativeArcadeRespawnTable respawn;
    NativeArcadeDispatcherTable dispatcher_a;
    NativeArcadeDispatcherTable dispatcher_b;
    NativeCourseDynamicSidecar dynamic = *original->dynamic;
    NativeArcadeRaceTables tables_a;
    NativeArcadeRaceTables tables_b;
    NativeArcadeRuntime runtime_a;
    NativeArcadeRuntime runtime_b;

    memcpy(region_bytes, original->tables->region->bytes,
           sizeof(region_bytes));
    memcpy(respawn_bytes, original->tables->respawn->bytes,
           sizeof(respawn_bytes));
    memset(&region, 0x1a, sizeof(region));
    region.bytes = region_bytes;
    region.byte_count = original->tables->region->byte_count;
    region.identity = original->tables->region->identity;
    memset(&respawn, 0xa1, sizeof(respawn));
    respawn.bytes = respawn_bytes;
    respawn.byte_count = original->tables->respawn->byte_count;
    respawn.identity = original->tables->respawn->identity;
    copy_dispatcher_records_semantic(
        dispatcher_records_a, original->tables->dispatcher->records,
        original->tables->dispatcher->record_count, 0x1a);
    copy_dispatcher_records_semantic(
        dispatcher_records_b, original->tables->dispatcher->records,
        original->tables->dispatcher->record_count, 0xa1);
    copy_dispatcher_semantic(
        &dispatcher_a, original->tables->dispatcher,
        dispatcher_records_a, 0x1a);
    copy_dispatcher_semantic(
        &dispatcher_b, original->tables->dispatcher,
        dispatcher_records_b, 0xa1);
    assert(native_arcade_dispatcher_table_canonical(&dispatcher_a));
    assert(native_arcade_dispatcher_table_canonical(&dispatcher_b));

    copy_tables_semantic(&tables_a, original->tables, 0x35);
    copy_tables_semantic(&tables_b, original->tables, 0x53);
    tables_a.region = &region;
    tables_a.respawn = &respawn;
    tables_a.dispatcher = &dispatcher_a;
    tables_b.region = &region;
    tables_b.respawn = &respawn;
    tables_b.dispatcher = &dispatcher_b;
    seal_tables(&tables_a);
    seal_tables(&tables_b);
    assert(tables_a.identity == original->tables->identity);
    assert(tables_b.identity == original->tables->identity);
    assert(native_arcade_race_tables_valid(&tables_a));
    assert(native_arcade_race_tables_valid(&tables_b));

    copy_runtime_semantic(&runtime_a, original, 0x35);
    copy_runtime_semantic(&runtime_b, original, 0x53);
    runtime_a.dynamic = &dynamic;
    runtime_b.dynamic = &dynamic;
    runtime_a.tables = &tables_a;
    runtime_b.tables = &tables_b;
    seal_runtime(&runtime_a);
    seal_runtime(&runtime_b);
    assert(runtime_a.identity == original->identity);
    assert(runtime_b.identity == original->identity);
    assert(native_arcade_runtime_validate(
        &runtime_a, level->course,
        NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));
    assert(native_arcade_runtime_validate(
        &runtime_b, level->course,
        NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));
}

static void test_table_mutation_and_canonicality(void)
{
    const NativeArcadeRuntime *p = practice_level()->arcade_runtime;
    uint8_t region_bytes[66];
    uint8_t respawn_bytes[240];
    NativeArcadeDispatcherRecord dispatcher_records[13];
    NativeArcadeRegionTable region = *p->tables->region;
    NativeArcadeRespawnTable respawn = *p->tables->respawn;
    NativeArcadeDispatcherTable dispatcher;
    NativeArcadeRaceTables tables;

    memcpy(region_bytes, region.bytes, sizeof(region_bytes));
    region_bytes[0] = UINT8_C(0xd4);
    region.bytes = region_bytes;
    region.identity = native_arcade_region_table_identity(
        region.bytes, region.byte_count);
    assert(native_arcade_region_descriptor_valid(&region));
    copy_tables_semantic(&tables, p->tables, 0);
    tables.region = &region;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));

    memcpy(respawn_bytes, respawn.bytes, sizeof(respawn_bytes));
    respawn_bytes[0] = UINT8_C(0x0b);
    respawn.bytes = respawn_bytes;
    respawn.identity = native_arcade_respawn_table_identity(
        respawn.bytes, respawn.byte_count);
    assert(native_arcade_respawn_descriptor_valid(&respawn));
    copy_tables_semantic(&tables, p->tables, 0);
    tables.respawn = &respawn;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));

    copy_tables_semantic(&tables, p->tables, 0);
    tables.components &= ~(uint32_t)NATIVE_ARCADE_RUNTIME_RESPAWN;
    tables.respawn = NULL;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));
    copy_tables_semantic(&tables, p->tables, 0);
    tables.respawn = NULL;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));

    copy_tables_semantic(&tables, p->tables, 0);
    tables.components &= ~(uint32_t)NATIVE_ARCADE_RUNTIME_DISPATCHER;
    tables.dispatcher = NULL;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));
    copy_tables_semantic(&tables, p->tables, 0);
    tables.dispatcher = NULL;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));

    copy_dispatcher_records_semantic(
        dispatcher_records, p->tables->dispatcher->records,
        p->tables->dispatcher->record_count, 0);
    ++dispatcher_records[0].x_word;
    copy_dispatcher_semantic(
        &dispatcher, p->tables->dispatcher, dispatcher_records, 0);
    dispatcher.identity = native_arcade_dispatcher_table_identity(&dispatcher);
    assert(native_arcade_dispatcher_table_valid(&dispatcher));
    assert(!native_arcade_dispatcher_table_canonical(&dispatcher));
    copy_tables_semantic(&tables, p->tables, 0);
    tables.dispatcher = &dispatcher;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));

    copy_dispatcher_semantic(
        &dispatcher, p->tables->dispatcher,
        p->tables->dispatcher->records, 0);
    --dispatcher.record_count;
    dispatcher.identity = native_arcade_dispatcher_table_identity(&dispatcher);
    assert(native_arcade_dispatcher_table_valid(&dispatcher));
    assert(!native_arcade_dispatcher_table_canonical(&dispatcher));
    copy_tables_semantic(&tables, p->tables, 0);
    tables.dispatcher = &dispatcher;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));

    copy_tables_semantic(&tables, p->tables, 0);
    tables.components |= NATIVE_ARCADE_RUNTIME_LANDING;
    tables.landing = (const struct NativeArcadeLandingTable *)(uintptr_t)1;
    seal_tables(&tables);
    assert(!native_arcade_race_tables_valid(&tables));
}

static void test_every_cross_wire(void)
{
    const NativeLevel *levels[2] = {practice_level(), beginner_level()};
    size_t i;
    for (i = 0; i < 2; ++i) {
        const NativeLevel *own = levels[i];
        const NativeLevel *other = levels[1 - i];
        const NativeArcadeRuntime *source = own->arcade_runtime;
        NativeArcadeRaceTables tables;
        NativeArcadeRuntime runtime;

        assert(!native_arcade_runtime_validate(
            source, other->course,
            NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));

        copy_tables_semantic(&tables, source->tables, 0);
        tables.region = other->arcade_runtime->tables->region;
        seal_tables(&tables);
        assert(!native_arcade_race_tables_valid(&tables));

        copy_tables_semantic(&tables, source->tables, 0);
        tables.respawn = other->arcade_runtime->tables->respawn;
        seal_tables(&tables);
        assert(!native_arcade_race_tables_valid(&tables));

        copy_tables_semantic(&tables, source->tables, 0);
        tables.dispatcher = other->arcade_runtime->tables->dispatcher;
        seal_tables(&tables);
        assert(!native_arcade_race_tables_valid(&tables));

        copy_runtime_semantic(&runtime, source, 0);
        runtime.dynamic = other->arcade_runtime->dynamic;
        runtime.dynamic_identity = other->arcade_runtime->dynamic_identity;
        seal_runtime(&runtime);
        assert(!native_arcade_runtime_validate(
            &runtime, own->course,
            NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));

        copy_runtime_semantic(&runtime, source, 0);
        runtime.tables = other->arcade_runtime->tables;
        runtime.tables_identity = other->arcade_runtime->tables_identity;
        seal_runtime(&runtime);
        assert(!native_arcade_runtime_validate(
            &runtime, own->course,
            NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));

        copy_runtime_semantic(&runtime, source, 0);
        runtime.actor_tables_identity =
            other->arcade_runtime->actor_tables_identity;
        seal_runtime(&runtime);
        assert(!native_arcade_runtime_validate(
            &runtime, own->course,
            NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));

        copy_runtime_semantic(&runtime, source, 0);
        runtime.stream = other->arcade_runtime->stream;
        seal_runtime(&runtime);
        assert(!native_arcade_runtime_validate(
            &runtime, own->course,
            NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));
    }
}

static void test_scalar_and_mask_rejection(void)
{
    const NativeLevel *level = practice_level();
    const NativeArcadeRuntime *source = level->arcade_runtime;
    NativeArcadeRuntime runtime;

#define MUTATE_AND_REJECT(statement_)                                      \
    do {                                                                    \
        copy_runtime_semantic(&runtime, source, 0);                          \
        statement_;                                                         \
        seal_runtime(&runtime);                                             \
        assert(!native_arcade_runtime_validate(                              \
            &runtime, level->course,                                         \
            NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));                      \
    } while (0)

    MUTATE_AND_REJECT(++runtime.schema_major);
    MUTATE_AND_REJECT(++runtime.schema_minor);
    MUTATE_AND_REJECT(runtime.race = NATIVE_ARCADE_RACE_BEGINNER);
    MUTATE_AND_REJECT(runtime.course_id = NATIVE_COURSE_ID_BEGINNER);
    MUTATE_AND_REJECT(++runtime.course_version_major);
    MUTATE_AND_REJECT(++runtime.course_version_minor);
    MUTATE_AND_REJECT(runtime.course_content_hash ^= UINT64_C(1));
    MUTATE_AND_REJECT(++runtime.stream.axis_min);
    MUTATE_AND_REJECT(++runtime.stream.axis_span);
    MUTATE_AND_REJECT(--runtime.stream.z_origin_high);
    MUTATE_AND_REJECT(runtime.stream.selector = NATIVE_ARCADE_STREAM_SELECT_MAX);
    MUTATE_AND_REJECT(++runtime.setup_previous_sector);
    MUTATE_AND_REJECT(++runtime.setup_sector);
    MUTATE_AND_REJECT(runtime.setup_reserved = 1);
    MUTATE_AND_REJECT(runtime.dynamic_identity ^= UINT64_C(1));
    MUTATE_AND_REJECT(runtime.tables_identity ^= UINT64_C(1));
    MUTATE_AND_REJECT(runtime.actor_tables_identity ^= UINT64_C(1));
    MUTATE_AND_REJECT(runtime.components &=
                      ~(uint32_t)NATIVE_ARCADE_RUNTIME_RESPAWN);
    MUTATE_AND_REJECT(runtime.components &=
                      ~(uint32_t)NATIVE_ARCADE_RUNTIME_DISPATCHER);
    MUTATE_AND_REJECT(runtime.components |= UINT32_C(1) << 31);
    MUTATE_AND_REJECT(runtime.reserved[1] = 1);

#undef MUTATE_AND_REJECT

    copy_runtime_semantic(&runtime, source, 0);
    runtime.dynamic = NULL;
    assert(!native_arcade_runtime_validate(&runtime, level->course, 0));
    copy_runtime_semantic(&runtime, source, 0);
    runtime.tables = NULL;
    assert(!native_arcade_runtime_validate(&runtime, level->course, 0));
    copy_runtime_semantic(&runtime, source, 0);
    runtime.identity ^= UINT64_C(1);
    assert(!native_arcade_runtime_validate(&runtime, level->course, 0));
}

static void test_optional_masks_and_null_canonicality(void)
{
    const NativeLevel *level = practice_level();
    const NativeArcadeRuntime *source = level->arcade_runtime;
    NativeArcadeRuntime runtime;

    copy_runtime_semantic(&runtime, source, 0);
    runtime.components &= ~(uint32_t)NATIVE_ARCADE_RUNTIME_DYNAMIC;
    runtime.dynamic = NULL;
    runtime.dynamic_identity = 0;
    seal_runtime(&runtime);
    assert(native_arcade_runtime_validate(
        &runtime, level->course, runtime.components));

    copy_runtime_semantic(&runtime, source, 0);
    runtime.components &= ~(uint32_t)NATIVE_ARCADE_RUNTIME_ACTORS;
    runtime.actor_tables_identity = 0;
    seal_runtime(&runtime);
    assert(native_arcade_runtime_validate(
        &runtime, level->course, runtime.components));

    copy_runtime_semantic(&runtime, source, 0);
    runtime.components &=
        ~(uint32_t)NATIVE_ARCADE_RUNTIME_TABLE_COMPONENTS;
    runtime.tables = NULL;
    runtime.tables_identity = 0;
    seal_runtime(&runtime);
    assert(native_arcade_runtime_validate(
        &runtime, level->course, runtime.components));

    copy_runtime_semantic(&runtime, source, 0);
    runtime.components = NATIVE_ARCADE_RUNTIME_STREAM;
    runtime.dynamic = NULL;
    runtime.dynamic_identity = 0;
    runtime.tables = NULL;
    runtime.tables_identity = 0;
    runtime.actor_tables_identity = 0;
    seal_runtime(&runtime);
    assert(native_arcade_runtime_validate(
        &runtime, level->course, NATIVE_ARCADE_RUNTIME_STREAM));

    copy_runtime_semantic(&runtime, source, 0);
    runtime.components &= ~(uint32_t)NATIVE_ARCADE_RUNTIME_DYNAMIC;
    seal_runtime(&runtime);
    assert(!native_arcade_runtime_validate(&runtime, level->course, 0));
    copy_runtime_semantic(&runtime, source, 0);
    runtime.components &= ~(uint32_t)NATIVE_ARCADE_RUNTIME_ACTORS;
    seal_runtime(&runtime);
    assert(!native_arcade_runtime_validate(&runtime, level->course, 0));
    copy_runtime_semantic(&runtime, source, 0);
    runtime.components &=
        ~(uint32_t)NATIVE_ARCADE_RUNTIME_TABLE_COMPONENTS;
    seal_runtime(&runtime);
    assert(!native_arcade_runtime_validate(&runtime, level->course, 0));
    assert(!native_arcade_runtime_validate(
        source, level->course, UINT32_C(1) << 31));
}

static void test_course_dynamic_and_actor_binding(void)
{
    const NativeLevel *practice = practice_level();
    const NativeLevel *beginner = beginner_level();
    NativeArcadeRuntime runtime;
    NativeCourseDynamicSidecar sidecar = *practice->arcade_runtime->dynamic;

    assert(native_course_dynamic_sidecar_targets_course(
        practice->arcade_runtime->dynamic, practice->course));
    assert(!native_course_dynamic_sidecar_targets_course(
        practice->arcade_runtime->dynamic, beginner->course));
    sidecar.identity ^= UINT64_C(1);
    assert(!native_course_dynamic_sidecar_targets_course(
        &sidecar, practice->course));

    assert(native_arcade_actors_tables_valid());
    assert(native_arcade_actors_table_identity(NATIVE_ARCADE_RACE_PRACTICE) ==
           practice->arcade_runtime->actor_tables_identity);
    assert(native_arcade_actors_table_identity(NATIVE_ARCADE_RACE_BEGINNER) ==
           beginner->arcade_runtime->actor_tables_identity);
    assert(native_arcade_actors_table_identity(2) == 0);

    copy_runtime_semantic(&runtime, practice->arcade_runtime, 0);
    runtime.dynamic = &sidecar;
    runtime.dynamic_identity = sidecar.identity;
    seal_runtime(&runtime);
    assert(!native_arcade_runtime_validate(
        &runtime, practice->course,
        NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));
}

static uint16_t unknown_word(
    const NativeCourseDynamicSidecar *sidecar,
    const NativeCourseDynamicCornerBinding *binding)
{
    uint32_t candidate;
    for (candidate = 0; candidate <= UINT16_MAX; ++candidate) {
        size_t i;
        bool found = false;
        for (i = 0; i < binding->variant_count; ++i) {
            if (sidecar->variants[binding->variant_offset + i].raw_word ==
                candidate) {
                found = true;
                break;
            }
        }
        if (!found) return (uint16_t)candidate;
    }
    assert(false);
    return 0;
}

static const NativeCoursePatch *find_patch(const NativeCourseAsset *course,
                                           uint32_t patch_id)
{
    size_t i;
    for (i = 0; i < course->patch_count; ++i) {
        if (course->patches[i].id == patch_id) return &course->patches[i];
    }
    return NULL;
}

static void test_dynamic_snapshot(void)
{
    const NativeLevel *level = practice_level();
    const NativeLevel *other_level = beginner_level();
    const NativeCourseDynamicSidecar *sidecar =
        level->arcade_runtime->dynamic;
    const NativeCourseDynamicCornerBinding *binding = &sidecar->bindings[0];
    const NativeCoursePatch *patch = find_patch(level->course,
                                                binding->patch_id);
    const NativeCourseDynamicCornerVariant *variant0 =
        &sidecar->variants[binding->variant_offset];
    const NativeCourseDynamicCornerVariant *variant1;
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicInput input = {0};
    NativeCourseDynamicSnapshot snapshot;
    NativeCourseDynamicSnapshot refused;
    NativeCourseDynamicSnapshot refused_before;
    NativeCourseCornerOverlay current;
    NativeCourseCornerOverlay previous;
    NativeCourseCornerOverlay live_current;
    NativeCourseCornerOverlay stale;
    uint32_t cell_x;
    uint32_t cell_y;
    int16_t x_word;
    int16_t y_word;
    int32_t live_floor = INT32_C(0x12345678);
    int32_t snapshot_floor = INT32_C(0x12345678);
    int32_t delta = 0;

    input.stream_position_valid = true;
    assert(patch != NULL && patch->columns != 0);
    assert(binding->variant_count >= 2);
    cell_x = binding->cell_index % patch->columns;
    cell_y = binding->cell_index / patch->columns;
    assert(cell_x * UINT32_C(8) + UINT32_C(4) <= INT16_MAX);
    assert(cell_y * UINT32_C(8) + UINT32_C(4) <= INT16_MAX);
    x_word = (int16_t)(cell_x * UINT32_C(8) + UINT32_C(4));
    y_word = (int16_t)(cell_y * UINT32_C(8) + UINT32_C(4));
    variant1 = &sidecar->variants[binding->variant_offset + 1];
    native_course_dynamic_power_on(&runtime);
    assert(native_course_dynamic_setup(&runtime, level->course, sidecar, input));
    runtime.words[binding->word_index] = variant0->raw_word;
    runtime.previous_words[binding->word_index] = variant1->raw_word;
    runtime.geometry_epoch = 12;
    runtime.previous_geometry_epoch = 11;
    assert(native_course_dynamic_snapshot(&runtime, &snapshot));
    assert(native_course_dynamic_snapshot_valid(&snapshot));
    current = native_course_dynamic_snapshot_overlay_current(&snapshot);
    previous = native_course_dynamic_snapshot_overlay_previous(&snapshot);
    assert(current.context == &snapshot && previous.context == &snapshot);
    assert(current.validate_current != NULL);
    assert(previous.validate_current == NULL);
    assert(current.generation == 12 && previous.generation == 11);
    live_current = native_course_dynamic_overlay_current(&runtime);
    assert(native_course_arcade_floor_z(
        level->course, &live_current, x_word, y_word, &live_floor));
    assert(native_course_arcade_floor_z(
        level->course, &current, x_word, y_word, &snapshot_floor));
    assert(snapshot_floor == live_floor);
    snapshot_floor = INT32_C(0x12345678);
    assert(!native_course_arcade_floor_z(
        level->course, &previous, x_word, y_word, &snapshot_floor));
    assert(snapshot_floor == INT32_C(0x12345678));
    stale = current;
    ++stale.generation;
    assert(!native_course_arcade_floor_z(
        level->course, &stale, x_word, y_word, &snapshot_floor));
    assert(snapshot_floor == INT32_C(0x12345678));
    assert(!native_course_arcade_floor_z(
        other_level->course, &current, x_word, y_word, &snapshot_floor));
    assert(snapshot_floor == INT32_C(0x12345678));
    assert(current.lookup(current.context, binding->patch_id,
                          binding->cell_index, binding->corner_index,
                          &delta) == NATIVE_COURSE_CORNER_VALUE);
    assert(delta == variant0->delta_q);
    assert(previous.lookup(previous.context, binding->patch_id,
                           binding->cell_index, binding->corner_index,
                           &delta) == NATIVE_COURSE_CORNER_VALUE);
    assert(delta == variant1->delta_q);

    runtime.words[binding->word_index] = variant1->raw_word;
    assert(current.lookup(current.context, binding->patch_id,
                          binding->cell_index, binding->corner_index,
                          &delta) == NATIVE_COURSE_CORNER_VALUE);
    assert(delta == variant0->delta_q);

    snapshot.words[binding->word_index] = unknown_word(sidecar, binding);
    current = native_course_dynamic_snapshot_overlay_current(&snapshot);
    assert(current.lookup(current.context, binding->patch_id,
                          binding->cell_index, binding->corner_index,
                          &delta) == NATIVE_COURSE_CORNER_UNRESOLVED);
    assert(!native_course_arcade_floor_z(
        level->course, &current, x_word, y_word, &snapshot_floor));
    assert(snapshot_floor == INT32_C(0x12345678));

    memset(&refused, 0xa5, sizeof(refused));
    memcpy(&refused_before, &refused, sizeof(refused));
    runtime.sidecar_identity ^= UINT64_C(1);
    assert(!native_course_dynamic_snapshot(&runtime, &refused));
    assert(memcmp(&refused, &refused_before, sizeof(refused)) == 0);
}

static void test_lifecycle_preservation_and_read_only_validation(void)
{
    const NativeLevel *level = practice_level();
    const NativeArcadeRuntime *descriptor = level->arcade_runtime;
    unsigned char descriptor_before[sizeof(*descriptor)];
    NativeArcadeProgress progress = {7, 5, -31, 44, INT32_C(-1234567)};
    NativeArcadeStreamController stream;
    uint64_t saved_identity;

    native_arcade_progress_setup(&progress);
    assert(progress.live_layer == 0 && progress.saved_layer == 5);
    assert(progress.saved_cell_x == -31 && progress.saved_cell_y == 44);
    assert(progress.saved_z_q16 == INT32_C(-1234567));
    native_arcade_progress_place(&progress, 9);
    assert(progress.live_layer == 9 && progress.saved_layer == 5);
    assert(native_arcade_progress_save_if_safe(
        &progress, 0, 0, INT32_C(10) * (INT32_C(1) << 19),
        INT32_C(-3) * (INT32_C(1) << 19),
        INT32_C(7654321)));
    assert(progress.saved_cell_x == 10 && progress.saved_cell_y == -3);
    assert(progress.saved_z_q16 == INT32_C(7654321));
    native_arcade_progress_setup(&progress);
    assert(progress.live_layer == 0 && progress.saved_layer == 9);
    assert(progress.saved_cell_x == 10 && progress.saved_cell_y == -3);
    assert(progress.saved_z_q16 == INT32_C(7654321));

    native_arcade_stream_power_on(&stream);
    native_arcade_stream_inject_submitted_frame_counter(&stream, 77);
    assert(native_arcade_stream_setup(
        &stream, &descriptor->stream, descriptor->stream.axis_min,
        NATIVE_ARCADE_STREAM_CARRY_COUNTER));
    assert(stream.submitted_frame_counter == 77);
    assert(native_arcade_stream_setup(
        &stream, &descriptor->stream, descriptor->stream.axis_min,
        NATIVE_ARCADE_STREAM_CLEAR_COUNTER));
    assert(stream.submitted_frame_counter == 0);

    memcpy(descriptor_before, descriptor, sizeof(*descriptor));
    saved_identity = descriptor->identity;
    assert(native_arcade_runtime_validate(
        descriptor, level->course,
        NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS));
    assert(descriptor->identity == saved_identity);
    assert(memcmp(descriptor_before, descriptor, sizeof(*descriptor)) == 0);
}

int main(void)
{
    test_exact_mappings();
    test_relocation_and_padding();
    test_table_mutation_and_canonicality();
    test_every_cross_wire();
    test_scalar_and_mask_rejection();
    test_optional_masks_and_null_canonicality();
    test_course_dynamic_and_actor_binding();
    test_dynamic_snapshot();
    test_lifecycle_preservation_and_read_only_validation();
    puts("native arcade runtime binding tests passed");
    return 0;
}
