#include "native_arcade_dispatch_tables.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, ...)                                               \
    do {                                                                    \
        if (!(condition)) {                                                 \
            ++failures;                                                     \
            if (failures <= 40) {                                           \
                fprintf(stderr, "FAIL: " __VA_ARGS__);                     \
                fputc('\n', stderr);                                        \
            }                                                               \
        }                                                                   \
    } while (0)

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

#define RECORD(minimum, maximum, x, y, z, record_kind, object_tag)         \
    {(minimum), (maximum), (x), (y), (z), (record_kind), (object_tag)}

static const NativeArcadeDispatcherRecord expected_practice[] = {
    RECORD(0, 13, 128, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_TERRAIN, 0x11),
    RECORD(0, 13, 192, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(0, 13, 128, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 224, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1C),
    RECORD(0, 13, 128, 224, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1D),
    RECORD(0, 13, 224, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 192, 224, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(0, 13, 272, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 192, 272, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(3, 32, 416, 376, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1F),
    RECORD(3, 32, 384, 408, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1E),
    RECORD(13, 32, 576, 512, 0x3FDC,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
    RECORD(13, 32, 576, 544, 0x3FDC,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
};

static const NativeArcadeDispatcherRecord expected_beginner[] = {
    RECORD(13, 40, 488, 448, 0x3F88,
           NATIVE_ARCADE_DISPATCH_RECORD_TERRAIN, 0x03),
    RECORD(20, 47, 512, 624, 0x3F88,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FUNNEL),
    RECORD(20, 47, 536, 624, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FUNNEL_MOUTH),
    RECORD(31, 64, 648, 688, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_A),
    RECORD(31, 64, 696, 688, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_B),
    RECORD(31, 64, 672, 752, 0x3F00,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_MOUTH),
    RECORD(41, 64, 840, 856, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_ZONE),
    RECORD(50, 64, 880, 872, 0x3EF4,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
    RECORD(50, 64, 912, 872, 0x3EF4,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
};

#undef RECORD

static bool record_equal(const NativeArcadeDispatcherRecord *a,
                         const NativeArcadeDispatcherRecord *b)
{
    return a->window_min == b->window_min &&
           a->window_max == b->window_max && a->x_word == b->x_word &&
           a->y_word == b->y_word && a->z_word == b->z_word &&
           a->kind == b->kind && a->tag == b->tag;
}

static bool object_matches_record(const NativeArcadeDispatchObject *object,
                                  const NativeArcadeDispatcherRecord *record)
{
    return object->x_word == record->x_word &&
           object->y_word == record->y_word &&
           object->z_word == record->z_word && object->active == 1 &&
           object->tag == record->tag;
}

static int slot_for_record(const NativeArcadeDispatchSlots *runtime,
                           uint8_t record_index)
{
    size_t i;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        if (runtime->slots[i].object.active != 0 &&
            runtime->slots[i].record_index == record_index) {
            return (int)i;
        }
    }
    return -1;
}

static size_t active_count(const NativeArcadeDispatchSlots *runtime)
{
    size_t count = 0;
    size_t i;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        if (runtime->slots[i].object.active != 0) ++count;
    }
    return count;
}

static void check_table(const NativeArcadeDispatcherTable *table,
                        const NativeArcadeDispatcherRecord *expected,
                        size_t expected_count,
                        uint8_t race,
                        uint64_t identity)
{
    size_t i;
    CHECK(native_arcade_dispatcher_table_valid(table),
          "race %u descriptor validates", (unsigned)race);
    CHECK(native_arcade_dispatcher_table_canonical(table),
          "race %u descriptor passes exact binding gate", (unsigned)race);
    CHECK(table->race == race && table->record_count == expected_count,
          "race %u descriptor count/order envelope", (unsigned)race);
    CHECK(table->identity == identity &&
              native_arcade_dispatcher_table_identity(table) == identity,
          "race %u descriptor identity is pinned", (unsigned)race);
    for (i = 0; i < expected_count; ++i) {
        CHECK(record_equal(&table->records[i], &expected[i]),
              "race %u record %zu exact fields", (unsigned)race, i);
    }
}

static void test_tables(void)
{
    NativeArcadeDispatcherRecord relocated[COUNT(expected_practice)];
    NativeArcadeDispatcherTable copy;
    NativeArcadeDispatcherTable malformed;
    NativeArcadeDispatchSlots runtime;
    NativeArcadeDispatchSlots unchanged;
    uint64_t identity;

    puts("immutable ROM-free dispatcher descriptors");
    check_table(&native_arcade_dispatcher_practice, expected_practice,
                COUNT(expected_practice), NATIVE_ARCADE_RACE_PRACTICE,
                UINT64_C(0x83b4e969560f9cc8));
    check_table(&native_arcade_dispatcher_beginner, expected_beginner,
                COUNT(expected_beginner), NATIVE_ARCADE_RACE_BEGINNER,
                UINT64_C(0xc82f6fc37f1d3244));

    memcpy(relocated, expected_practice, sizeof(relocated));
    copy = native_arcade_dispatcher_practice;
    copy.records = relocated;
    CHECK(native_arcade_dispatcher_table_valid(&copy),
          "record relocation does not change semantic identity");
    identity = native_arcade_dispatcher_table_identity(&copy);
    relocated[0].x_word++;
    CHECK(native_arcade_dispatcher_table_identity(&copy) != identity,
          "identity includes record fields");
    copy.identity = native_arcade_dispatcher_table_identity(&copy);
    CHECK(native_arcade_dispatcher_table_valid(&copy) &&
              !native_arcade_dispatcher_table_canonical(&copy),
          "a re-sealed source table is structural but not canonical");
    memset(&runtime, 0xA5, sizeof(runtime));
    unchanged = runtime;
    CHECK(!native_arcade_dispatch_slots_setup(&runtime, &copy) &&
              memcmp(&runtime, &unchanged, sizeof(runtime)) == 0,
          "setup rejects a re-sealed mutation without touching state");

    copy = native_arcade_dispatcher_practice;
    copy.records = relocated;
    memcpy(relocated, expected_practice, sizeof(relocated));
    copy.race = NATIVE_ARCADE_RACE_BEGINNER;
    copy.identity = native_arcade_dispatcher_table_identity(&copy);
    CHECK(native_arcade_dispatcher_table_valid(&copy) &&
              !native_arcade_dispatcher_table_canonical(&copy),
          "a re-sealed cross-race table cannot pass the binding gate");

    malformed = native_arcade_dispatcher_practice;
    malformed.reserved[1] = 1;
    CHECK(!native_arcade_dispatcher_table_valid(&malformed),
          "reserved descriptor bytes must be zero");
    malformed = native_arcade_dispatcher_practice;
    malformed.identity++;
    CHECK(!native_arcade_dispatcher_table_valid(&malformed),
          "descriptor rejects identity mismatch");
    malformed = native_arcade_dispatcher_practice;
    malformed.record_count = 0;
    CHECK(!native_arcade_dispatcher_table_valid(&malformed) &&
              native_arcade_dispatcher_table_identity(NULL) == 0,
          "empty and null tables reject");
}

static void test_jump_semantics(void)
{
    NativeArcadeDispatchSlots runtime;
    uint64_t generation;

    puts("raw nonadjacent sector comparisons do not sweep boundaries");
    CHECK(native_arcade_dispatch_slots_setup(
              &runtime, &native_arcade_dispatcher_beginner),
          "jump semantics setup");
    generation = runtime.generation;
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 0, 14) &&
              runtime.generation == generation &&
              active_count(&runtime) == 0,
          "jumping across gate minimum without landing on it does not spawn");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 12, 20) &&
              slot_for_record(&runtime, 0) == -1 &&
              slot_for_record(&runtime, 1) == 0 &&
              slot_for_record(&runtime, 2) == 1,
          "a jump landing on funnel minimum spawns only exact boundary rows");
    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime),
          "jump-spawned pair publishes");
    generation = runtime.generation;
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 20, 48) &&
              runtime.generation == generation &&
              slot_for_record(&runtime, 1) == 0,
          "jump from minimum past maximum does not synthesize max departure");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 47, 60) &&
              slot_for_record(&runtime, 1) == -1 &&
              slot_for_record(&runtime, 2) == -1,
          "jump starting on exact maximum removes owners on the high side");
}

static void test_full_pool_atomicity(void)
{
    NativeArcadeDispatcherRecord records[26];
    NativeArcadeDispatcherTable table;
    NativeArcadeDispatchSlots runtime;
    NativeArcadeDispatchSlots before;
    size_t i;

    puts("structural full-pool allocation failure is atomic");
    memset(records, 0, sizeof(records));
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        records[i].window_min = 0;
        records[i].window_max = 10;
        records[i].x_word = (int16_t)i;
        records[i].kind = NATIVE_ARCADE_DISPATCH_RECORD_OBJECT;
        records[i].tag = (uint8_t)i;
    }
    records[25].window_min = 20;
    records[25].window_max = 30;
    records[25].x_word = 25;
    records[25].kind = NATIVE_ARCADE_DISPATCH_RECORD_OBJECT;
    records[25].tag = 25;
    table = native_arcade_dispatcher_practice;
    table.record_count = 26;
    table.records = records;
    table.identity = native_arcade_dispatcher_table_identity(&table);
    CHECK(native_arcade_dispatcher_table_valid(&table) &&
              !native_arcade_dispatcher_table_canonical(&table),
          "26-row structural fixture is valid but never bindable");

    memset(&runtime, 0, sizeof(runtime));
    runtime.table = &table;
    runtime.table_identity = table.identity;
    runtime.generation = 1;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        runtime.slots[i].object.x_word = records[i].x_word;
        runtime.slots[i].object.y_word = records[i].y_word;
        runtime.slots[i].object.z_word = records[i].z_word;
        runtime.slots[i].object.active = 1;
        runtime.slots[i].object.tag = records[i].tag;
        runtime.slots[i].record_index = (uint8_t)i;
    }
    CHECK(native_arcade_dispatch_slots_valid(&runtime),
          "all 25 physical slots can be structurally occupied");
    before = runtime;
    CHECK(!native_arcade_dispatch_slots_transition(&runtime, 19, 20) &&
              memcmp(&runtime, &before, sizeof(runtime)) == 0,
          "26th boundary allocation fails with no partial mutation");
}

static void test_practice_lifecycle(void)
{
    NativeArcadeDispatchSlots runtime;
    NativeArcadeDispatchSlots before;
    NativeArcadeDispatchSlots overflow;
    uint64_t generation;
    size_t i;

    puts("Practice setup, boundaries, allocation order and reverse travel");
    memset(&runtime, 0xA5, sizeof(runtime));
    CHECK(native_arcade_dispatch_slots_setup(
              &runtime, &native_arcade_dispatcher_practice),
          "Practice setup succeeds");
    CHECK(native_arcade_dispatch_slots_valid(&runtime) &&
              active_count(&runtime) == 9 && runtime.generation == 3,
          "setup clears, applies -2 to 0, and publishes nine records");
    for (i = 0; i < 9; ++i) {
        CHECK(slot_for_record(&runtime, (uint8_t)i) == (int)i &&
                  object_matches_record(&runtime.slots[i].object,
                                        &expected_practice[i]) &&
                  !runtime.slots[i].pending_spawn,
              "Practice setup record %zu owns physical slot %zu", i, i);
    }
    for (i = 9; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        CHECK(runtime.slots[i].object.active == 0 &&
                  runtime.slots[i].record_index ==
                      NATIVE_ARCADE_DISPATCH_RECORD_NONE,
              "Practice unused slot %zu is canonical", i);
    }

    generation = runtime.generation;
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 1, 2) &&
              runtime.generation == generation,
          "non-boundary transition is an exact no-op");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 2, 3) &&
              runtime.generation == generation + 1 &&
              slot_for_record(&runtime, 9) == 9 &&
              slot_for_record(&runtime, 10) == 10 &&
              runtime.slots[9].pending_spawn &&
              runtime.slots[9].object.x_word == 0 &&
              runtime.slots[9].object.tag == 0,
          "sector three allocates two pending first-free slots");
    overflow = runtime;
    overflow.generation = UINT64_MAX;
    before = overflow;
    CHECK(!native_arcade_dispatch_slots_publish_pending(&overflow) &&
              memcmp(&overflow, &before, sizeof(overflow)) == 0 &&
              overflow.slots[9].pending_spawn &&
              overflow.slots[9].object.x_word == 0 &&
              overflow.slots[9].object.tag == 0,
          "publish generation overflow preserves pending retained fields atomically");
    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime) &&
              object_matches_record(&runtime.slots[9].object,
                                    &expected_practice[9]) &&
              object_matches_record(&runtime.slots[10].object,
                                    &expected_practice[10]),
          "later slot stage publishes the two bar proxies");

    CHECK(native_arcade_dispatch_slots_transition(&runtime, 12, 13) &&
              slot_for_record(&runtime, 11) == 11 &&
              slot_for_record(&runtime, 12) == 12 &&
              active_count(&runtime) == 13,
          "sector thirteen allocates flags after all existing owners");
    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime),
          "Practice flags publish");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 13, 14) &&
              active_count(&runtime) == 4,
          "leaving maximum thirteen removes hatch and first eight bars");
    for (i = 0; i < 9; ++i) {
        CHECK(runtime.slots[i].object.active == 0 &&
                  runtime.slots[i].object.tag == expected_practice[i].tag,
              "removal retains physical slot %zu fields", i);
    }
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 14, 13) &&
              active_count(&runtime) == 13,
          "reverse re-entry allocates all nine records again");
    for (i = 0; i < 9; ++i) {
        CHECK(slot_for_record(&runtime, (uint8_t)i) == (int)i &&
                  runtime.slots[i].pending_spawn,
              "reverse re-entry uses first-free physical slot %zu", i);
    }
    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime) &&
              native_arcade_dispatch_slots_transition(&runtime, 13, 12) &&
              slot_for_record(&runtime, 11) == -1 &&
              slot_for_record(&runtime, 12) == -1,
          "reverse departure below minimum removes both flags");

    before = runtime;
    runtime.generation = UINT64_MAX;
    before = runtime;
    CHECK(!native_arcade_dispatch_slots_transition(&runtime, 13, 14) &&
              memcmp(&runtime, &before, sizeof(runtime)) == 0,
          "generation overflow fails atomically");
}

static void test_beginner_lifecycle(void)
{
    NativeArcadeDispatchSlots runtime;
    NativeArcadeDispatchSlotSnapshot snapshot;
    NativeArcadeDispatchSlotSnapshot retained_snapshot;
    NativeArcadeDispatchSlots malformed;
    size_t i;

    puts("Beginner spawn-before-remove transaction and retained fields");
    CHECK(native_arcade_dispatch_slots_setup(
              &runtime, &native_arcade_dispatcher_beginner) &&
              active_count(&runtime) == 0 && runtime.generation == 1,
          "Beginner setup has no sector-zero records");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 12, 13) &&
              slot_for_record(&runtime, 0) == 0 &&
              runtime.slots[0].pending_spawn,
          "gate reserves slot zero at sector thirteen");
    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime),
          "gate spawn publishes");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 19, 20) &&
              slot_for_record(&runtime, 1) == 1 &&
              slot_for_record(&runtime, 2) == 2 &&
              native_arcade_dispatch_slots_publish_pending(&runtime),
          "funnel pair owns slots one and two");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 30, 31) &&
              slot_for_record(&runtime, 3) == 3 &&
              slot_for_record(&runtime, 4) == 4 &&
              slot_for_record(&runtime, 5) == 5 &&
              native_arcade_dispatch_slots_publish_pending(&runtime),
          "three throat records own slots three through five");

    CHECK(native_arcade_dispatch_slots_transition(&runtime, 40, 41) &&
              slot_for_record(&runtime, 6) == 6 &&
              slot_for_record(&runtime, 0) == -1 &&
              runtime.slots[6].pending_spawn &&
              runtime.slots[0].object.active == 0 &&
              runtime.slots[0].object.tag == 0x03,
          "zone allocates before gate removal in the second pass");
    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime),
          "zone publishes");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, 47, 48) &&
              slot_for_record(&runtime, 1) == -1 &&
              slot_for_record(&runtime, 2) == -1,
          "leaving sector forty-seven removes funnel pair");

    CHECK(native_arcade_dispatch_slots_transition(&runtime, 49, 50) &&
              slot_for_record(&runtime, 7) == 0 &&
              slot_for_record(&runtime, 8) == 1,
          "flags reuse first free physical slots zero and one");
    CHECK(runtime.slots[0].pending_spawn &&
              runtime.slots[0].object.active == 1 &&
              runtime.slots[0].object.x_word == expected_beginner[0].x_word &&
              runtime.slots[0].object.tag == expected_beginner[0].tag,
          "new flag is active while retaining the removed gate fields");
    CHECK(runtime.slots[1].pending_spawn &&
              runtime.slots[1].object.x_word == expected_beginner[1].x_word &&
              runtime.slots[1].object.tag == expected_beginner[1].tag,
          "second flag retains the removed funnel fields");
    CHECK(native_arcade_dispatch_slots_snapshot(&runtime, &snapshot) &&
              native_arcade_dispatch_slot_snapshot_valid(&snapshot) &&
              snapshot.objects[0].tag == 0x03 &&
              snapshot.objects[1].tag == NATIVE_ARCADE_DISPATCH_TAG_FUNNEL,
          "pre-player snapshot exposes exact pending retained tags");
    retained_snapshot = snapshot;
    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime) &&
              object_matches_record(&runtime.slots[0].object,
                                    &expected_beginner[7]) &&
              object_matches_record(&runtime.slots[1].object,
                                    &expected_beginner[8]),
          "later slot stage replaces retained fields with flag constants");
    CHECK(retained_snapshot.objects[0].tag == 0x03 &&
              retained_snapshot.generation < runtime.generation,
          "value snapshot is immutable across later publication");

    malformed = runtime;
    malformed.slots[0].object.x_word++;
    CHECK(!native_arcade_dispatch_slots_valid(&malformed),
          "published slot must equal its immutable record");
    malformed = runtime;
    malformed.slots[2].record_index = 0;
    CHECK(!native_arcade_dispatch_slots_valid(&malformed),
          "inactive slot cannot own a record index");
    malformed = runtime;
    malformed.slots[1].record_index = malformed.slots[0].record_index;
    CHECK(!native_arcade_dispatch_slots_valid(&malformed),
          "two physical slots cannot own one source record");
    snapshot = retained_snapshot;
    snapshot.objects[24].active = 2;
    CHECK(!native_arcade_dispatch_slot_snapshot_valid(&snapshot),
          "snapshot rejects noncanonical active bytes");

    /* Every unused physical slot participates in the fixed 25-object view. */
    CHECK(native_arcade_dispatch_slots_snapshot(&runtime, &snapshot),
          "final snapshot succeeds");
    for (i = 9; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        CHECK(snapshot.objects[i].active == 0,
              "snapshot includes inactive physical slot %zu", i);
    }
}

static void test_external_delete_and_atomicity(void)
{
    NativeArcadeDispatchSlots runtime;
    NativeArcadeDispatchSlots before;
    NativeArcadeDispatchSlotSnapshot output;
    NativeArcadeDispatchSlotSnapshot unchanged;
    NativeArcadeDispatcherTable relocated;
    NativeArcadeDispatcherRecord records[COUNT(expected_practice)];
    uint64_t canonical_hash;

    puts("external script deletion, value identity and failure atomicity");
    CHECK(native_arcade_dispatch_slots_setup(
              &runtime, &native_arcade_dispatcher_practice),
          "setup for delete");
    CHECK(native_arcade_dispatch_slots_delete_record(&runtime, 0) &&
              slot_for_record(&runtime, 0) == -1 &&
              runtime.slots[0].object.tag == 0x11,
          "external hatch delete releases owner but retains fields");
    before = runtime;
    CHECK(!native_arcade_dispatch_slots_delete_record(&runtime, 0) &&
              memcmp(&runtime, &before, sizeof(runtime)) == 0,
          "deleting an inactive record fails without mutation");
    CHECK(native_arcade_dispatch_slots_transition(&runtime, -2, 0) &&
              slot_for_record(&runtime, 0) == 0 &&
              runtime.slots[0].pending_spawn &&
              runtime.slots[0].object.tag == 0x11,
          "boundary re-entry reacquires first-free hatch slot");

    CHECK(native_arcade_dispatch_slots_publish_pending(&runtime),
          "republished hatch");
    canonical_hash = native_arcade_dispatch_slots_hash(&runtime);
    memcpy(records, expected_practice, sizeof(records));
    relocated = native_arcade_dispatcher_practice;
    relocated.records = records;
    before = runtime;
    before.table = &relocated;
    CHECK(native_arcade_dispatch_slots_valid(&before) &&
              native_arcade_dispatch_slots_hash(&before) == canonical_hash,
          "runtime hash excludes descriptor pointer and padding");
    before.table_identity++;
    CHECK(!native_arcade_dispatch_slots_valid(&before),
          "runtime pins the table semantic identity");

    memset(&output, 0x5A, sizeof(output));
    unchanged = output;
    before = runtime;
    before.slots[0].object.active = 2;
    CHECK(!native_arcade_dispatch_slots_snapshot(&before, &output) &&
              memcmp(&output, &unchanged, sizeof(output)) == 0,
          "snapshot failure leaves output untouched");
    before = runtime;
    before.generation = UINT64_MAX;
    CHECK(!native_arcade_dispatch_slots_delete_record(&before, 0),
          "delete rejects generation overflow");
}

static void test_timers(void)
{
    NativeArcadeDispatchTimers timers;
    uint8_t value = 0xA5;
    uint64_t empty_hash;

    puts("four independent raw tag timers");
    memset(&timers, 0xFF, sizeof(timers));
    native_arcade_dispatch_timers_power_on(&timers);
    empty_hash = native_arcade_dispatch_timers_hash(&timers);
    CHECK(timers.players[0] == 0 && timers.players[1] == 0 &&
              timers.steelies[0] == 0 && timers.steelies[1] == 0,
          "power-on clears P0/P1/B0/B1");
    CHECK(native_arcade_dispatch_timer_write(
              &timers, NATIVE_ARCADE_DISPATCH_TIMER_PLAYER, 0, 0x11) &&
              native_arcade_dispatch_timer_write(
                  &timers, NATIVE_ARCADE_DISPATCH_TIMER_PLAYER, 1, 0x22) &&
              native_arcade_dispatch_timer_write(
                  &timers, NATIVE_ARCADE_DISPATCH_TIMER_STEELIE, 0, 0x33) &&
              native_arcade_dispatch_timer_write(
                  &timers, NATIVE_ARCADE_DISPATCH_TIMER_STEELIE, 1, 0x44),
          "all four timers write independently");
    CHECK(native_arcade_dispatch_timer_read(
              &timers, NATIVE_ARCADE_DISPATCH_TIMER_PLAYER, 0, &value) &&
              value == 0x11 &&
              native_arcade_dispatch_timer_read(
                  &timers, NATIVE_ARCADE_DISPATCH_TIMER_STEELIE, 1, &value) &&
              value == 0x44,
          "player and Steelie timer reads select exact owner");
    CHECK(native_arcade_dispatch_timers_hash(&timers) != empty_hash,
          "timer hash includes raw values");
    value = 0xA5;
    CHECK(!native_arcade_dispatch_timer_read(
              &timers, NATIVE_ARCADE_DISPATCH_TIMER_PLAYER, 2, &value) &&
              value == 0xA5 &&
              !native_arcade_dispatch_timer_write(
                  &timers, (NativeArcadeDispatchTimerKind)9, 0, 1),
          "invalid timer access is atomic");
    CHECK(native_arcade_dispatch_timers_hash(NULL) == 0,
          "null timer hash is zero");
    native_arcade_dispatch_timers_power_on(NULL);
}

int main(void)
{
    test_tables();
    test_jump_semantics();
    test_full_pool_atomicity();
    test_practice_lifecycle();
    test_beginner_lifecycle();
    test_external_delete_and_atomicity();
    test_timers();

    if (failures != 0) {
        fprintf(stderr, "%d dispatcher-table checks failed\n", failures);
        return 1;
    }
    puts("native arcade dispatcher table/lifecycle tests passed");
    return 0;
}
