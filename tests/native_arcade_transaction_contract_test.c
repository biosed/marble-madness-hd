#include "levels_arcade_preview.h"
#include "native_arcade_actors.h"
#include "native_arcade_dispatch.h"
#include "native_arcade_dispatch_tables.h"
#include "native_arcade_occupancy.h"
#include "native_arcade_progress.h"
#include "native_arcade_runtime.h"
#include "native_course.h"
#include "native_course_dynamic.h"
#include "native_game.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

/*
 * These are executable contract fixtures over reviewed pure APIs. They witness
 * required observations and rollback boundaries; no production scheduler calls
 * them, so they are not implementation proof for a future NativeGame hook.
 */

#define CHECK(condition, ...)                                                \
    do {                                                                     \
        if (!(condition)) {                                                  \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);            \
            fprintf(stderr, __VA_ARGS__);                                    \
            fputc('\n', stderr);                                             \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

typedef enum ContractToken {
    TOKEN_P0_CAPTURE = 1,
    TOKEN_P0_PUBLISH,
    TOKEN_P1_CAPTURE,
    TOKEN_P1_PUBLISH,
    TOKEN_B0_CAPTURE,
    TOKEN_B0_PUBLISH,
    TOKEN_B1_CAPTURE,
    TOKEN_B1_PUBLISH,
    TOKEN_SLINKIES_BODY,
    TOKEN_BODY_PUBLISH,
    TOKEN_HOLD_END_CAPTURE,
    TOKEN_FLOOR_QUERY,
    TOKEN_FLOOR_REJECT,
    TOKEN_LAYER_COMMIT,
    TOKEN_PLACEMENT_PUBLISH,
    TOKEN_ACTOR_STREAM,
    TOKEN_EVENT_REJECT,
    TOKEN_PRE_TICK_SNAPSHOT,
    TOKEN_SLOT_TRANSITION,
    TOKEN_SLOT_SNAPSHOT,
    TOKEN_DYNAMIC_TICK_1,
    TOKEN_DYNAMIC_TICK_2,
    TOKEN_DYNAMIC_TICK_3,
    TOKEN_DYNAMIC_TICK_4,
    TOKEN_POST_TICK_SNAPSHOT,
    TOKEN_SLOT_PUBLISH_PENDING,
} ContractToken;

typedef struct ContractTrace {
    ContractToken items[32];
    size_t count;
} ContractTrace;

static void trace_push(ContractTrace *trace, ContractToken token)
{
    CHECK(trace->count < sizeof(trace->items) / sizeof(trace->items[0]),
          "contract trace capacity");
    if (trace->count < sizeof(trace->items) / sizeof(trace->items[0])) {
        trace->items[trace->count++] = token;
    }
}
static void check_trace(const ContractTrace *trace,
                        const ContractToken *expected,
                        size_t expected_count,
                        const char *name)
{
    size_t index;
    CHECK(trace->count == expected_count,
          "%s token count %zu != %zu", name, trace->count, expected_count);
    if (trace->count != expected_count) return;
    for (index = 0; index < expected_count; ++index) {
        CHECK(trace->items[index] == expected[index],
              "%s token %zu is %d, expected %d", name, index,
              (int)trace->items[index], (int)expected[index]);
    }
}

static int32_t long_of_bits(uint32_t bits)
{
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static int32_t position_word(int16_t high)
{
    return long_of_bits((uint32_t)(uint16_t)high << 16);
}

static int32_t fixed_ground(void *context, int32_t x, int32_t y)
{
    (void)context;
    (void)x;
    (void)y;
    return INT32_C(0x3f880000);
}

static const NativeCoursePatch *find_patch(const NativeCourseAsset *course,
                                           uint32_t patch_id)
{
    size_t index;
    for (index = 0; index < course->patch_count; ++index) {
        if (course->patches[index].id == patch_id) {
            return &course->patches[index];
        }
    }
    return NULL;
}

static uint16_t unknown_word(
    const NativeCourseDynamicSidecar *sidecar,
    const NativeCourseDynamicCornerBinding *binding)
{
    uint32_t candidate;
    for (candidate = 0; candidate <= UINT16_MAX; ++candidate) {
        size_t variant;
        bool found = false;
        for (variant = 0; variant < binding->variant_count; ++variant) {
            if (sidecar->variants[binding->variant_offset + variant].raw_word ==
                (uint16_t)candidate) {
                found = true;
                break;
            }
        }
        if (!found) return (uint16_t)candidate;
    }
    CHECK(false, "dynamic binding has no unresolved word");
    return 0;
}

typedef struct ExactFloorFixture {
    const NativeLevel *level;
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicSnapshot current;
    NativeCourseDynamicSnapshot unresolved;
    int16_t x_word;
    int16_t y_word;
} ExactFloorFixture;

static bool exact_floor_fixture(ExactFloorFixture *fixture)
{
    const NativeCourseDynamicSidecar *sidecar;
    const NativeCourseDynamicCornerBinding *binding;
    const NativeCoursePatch *patch;
    NativeCourseDynamicInput input = {0};
    uint32_t cell_x;
    uint32_t cell_y;

    memset(fixture, 0, sizeof(*fixture));
    fixture->level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    sidecar = fixture->level->arcade_runtime->dynamic;
    binding = &sidecar->bindings[0];
    patch = find_patch(fixture->level->course, binding->patch_id);
    if (patch == NULL || patch->columns == 0) return false;
    cell_x = binding->cell_index % patch->columns;
    cell_y = binding->cell_index / patch->columns;
    if (cell_x * UINT32_C(8) + UINT32_C(4) > (uint32_t)INT16_MAX ||
        cell_y * UINT32_C(8) + UINT32_C(4) > (uint32_t)INT16_MAX) {
        return false;
    }
    fixture->x_word = (int16_t)(cell_x * UINT32_C(8) + UINT32_C(4));
    fixture->y_word = (int16_t)(cell_y * UINT32_C(8) + UINT32_C(4));
    input.stream_position_valid = true;
    native_course_dynamic_power_on(&fixture->runtime);
    if (!native_course_dynamic_setup(&fixture->runtime,
                                     fixture->level->course,
                                     sidecar, input) ||
        !native_course_dynamic_snapshot(&fixture->runtime,
                                        &fixture->current)) {
        return false;
    }
    fixture->unresolved = fixture->current;
    fixture->unresolved.words[binding->word_index] =
        unknown_word(sidecar, binding);
    return true;
}

typedef struct SnapshotGroundContext {
    const NativeLevel *level;
    const NativeCourseDynamicSnapshot *snapshot;
    size_t queries;
    bool fault;
} SnapshotGroundContext;

static int16_t signed_high_word(int32_t value)
{
    uint16_t bits = (uint16_t)((uint32_t)value >> 16);
    return bits <= (uint16_t)INT16_MAX
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int32_t snapshot_ground(void *context, int32_t x, int32_t y)
{
    SnapshotGroundContext *ground = context;
    NativeCourseCornerOverlay overlay =
        native_course_dynamic_snapshot_overlay_current(ground->snapshot);
    int32_t floor = 0;
    ++ground->queries;
    if (!native_course_arcade_floor_z(
            ground->level->course, &overlay,
            signed_high_word(x), signed_high_word(y), &floor)) {
        ground->fault = true;
        return 0;
    }
    return floor;
}

static bool dynamic_body(NativeCourseDynamicRuntime *runtime,
                         ContractTrace *trace)
{
    static const ContractToken tokens[] = {
        TOKEN_DYNAMIC_TICK_1, TOKEN_DYNAMIC_TICK_2,
        TOKEN_DYNAMIC_TICK_3, TOKEN_DYNAMIC_TICK_4,
    };
    size_t tick;
    for (tick = 0; tick < NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY; ++tick) {
        bool body = native_course_dynamic_tick_120hz(runtime);
        if (trace != NULL) trace_push(trace, tokens[tick]);
        if (body != (tick + 1 == NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY)) {
            return false;
        }
    }
    return true;
}

static bool prepare_real_slot_reuse(
    NativeArcadeDispatchSlots *slots,
    const NativeArcadeDispatcherTable *table)
{
    /*
     * Drive only landed lifecycle APIs.  At the end, slots zero and one are
     * inactive but retain the removed gate/funnel fields which flags will
     * expose on the observed 49 -> 50 transition below.
     */
    return native_arcade_dispatch_slots_setup(slots, table) &&
           native_arcade_dispatch_slots_transition(slots, 12, 13) &&
           native_arcade_dispatch_slots_publish_pending(slots) &&
           native_arcade_dispatch_slots_transition(slots, 19, 20) &&
           native_arcade_dispatch_slots_publish_pending(slots) &&
           native_arcade_dispatch_slots_transition(slots, 30, 31) &&
           native_arcade_dispatch_slots_publish_pending(slots) &&
           native_arcade_dispatch_slots_transition(slots, 40, 41) &&
           native_arcade_dispatch_slots_publish_pending(slots) &&
           native_arcade_dispatch_slots_transition(slots, 47, 48);
}

static bool binding_position(const NativeLevel *level,
                             const NativeCourseDynamicCornerBinding *binding,
                             int16_t *x_word,
                             int16_t *y_word)
{
    const NativeCoursePatch *patch =
        find_patch(level->course, binding->patch_id);
    uint32_t cell_x;
    uint32_t cell_y;
    if (patch == NULL || patch->columns == 0) return false;
    cell_x = binding->cell_index % patch->columns;
    cell_y = binding->cell_index / patch->columns;
    if (cell_x * UINT32_C(8) + UINT32_C(4) > (uint32_t)INT16_MAX ||
        cell_y * UINT32_C(8) + UINT32_C(4) > (uint32_t)INT16_MAX) {
        return false;
    }
    *x_word = (int16_t)(cell_x * UINT32_C(8) + UINT32_C(4));
    *y_word = (int16_t)(cell_y * UINT32_C(8) + UINT32_C(4));
    return true;
}

static void test_outer_epoch_and_slot_order(void)
{
    const NativeLevel *level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    const NativeCourseDynamicSidecar *sidecar = level->arcade_runtime->dynamic;
    const NativeCourseDynamicCornerBinding *binding = &sidecar->bindings[0];
    const NativeArcadeDispatcherTable *dispatch_table =
        level->arcade_runtime->tables->dispatcher;
    NativeCourseDynamicRuntime dynamic;
    NativeCourseDynamicInput input = {0};
    NativeCourseDynamicSnapshot pre_tick;
    NativeCourseDynamicSnapshot post_tick;
    NativeCourseDynamicSnapshot epoch_pre;
    NativeCourseDynamicSnapshot epoch_post;
    NativeCourseCornerOverlay overlay;
    NativeArcadeActors actors;
    NativeArcadeActorEvents events = {0};
    SnapshotGroundContext ground;
    NativeArcadeDispatchSlots slots = {0};
    NativeArcadeDispatchSlotSnapshot player_visible_slots = {0};
    NativeArcadeDispatchObject retained_gate = {0};
    NativeArcadeDispatchObject retained_funnel = {0};
    ContractTrace trace = {0};
    static const ContractToken expected[] = {
        TOKEN_PRE_TICK_SNAPSHOT, TOKEN_ACTOR_STREAM,
        TOKEN_SLOT_TRANSITION, TOKEN_SLOT_SNAPSHOT,
        TOKEN_DYNAMIC_TICK_1, TOKEN_DYNAMIC_TICK_2,
        TOKEN_DYNAMIC_TICK_3, TOKEN_DYNAMIC_TICK_4,
        TOKEN_POST_TICK_SNAPSHOT,
        TOKEN_P0_CAPTURE, TOKEN_P0_PUBLISH,
        TOKEN_P1_CAPTURE, TOKEN_P1_PUBLISH,
        TOKEN_B0_CAPTURE, TOKEN_B0_PUBLISH,
        TOKEN_B1_CAPTURE, TOKEN_B1_PUBLISH,
        TOKEN_SLINKIES_BODY, TOKEN_SLOT_PUBLISH_PENDING,
        TOKEN_BODY_PUBLISH,
    };
    int16_t x_word = 0;
    int16_t y_word = 0;
    int32_t pre_floor = INT32_C(0x12345678);
    int32_t post_floor = INT32_C(0x12345678);
    bool pre_floor_ok;

    /* Build the retained-slot precondition before the observed body begins. */
    if (!native_arcade_dispatcher_table_canonical(dispatch_table) ||
        !prepare_real_slot_reuse(&slots, dispatch_table)) {
        CHECK(false, "landed Beginner descriptor and slot-reuse precondition");
        return;
    }
    retained_gate = slots.slots[0].object;
    retained_funnel = slots.slots[1].object;
    CHECK(retained_gate.active == 0 && retained_funnel.active == 0 &&
              retained_gate.tag == dispatch_table->records[0].tag &&
              retained_funnel.tag == dispatch_table->records[1].tag,
          "removed physical slots retain gate and funnel fields");

    input.stream_position = 0;
    input.stream_position_valid = true;
    native_course_dynamic_power_on(&dynamic);
    CHECK(native_course_dynamic_setup(&dynamic, level->course, sidecar, input),
          "Beginner dynamic epoch setup");
    CHECK(native_course_dynamic_snapshot(&dynamic, &pre_tick),
          "pre-tick current snapshot");
    trace_push(&trace, TOKEN_PRE_TICK_SNAPSHOT);

    ground = (SnapshotGroundContext){level, &pre_tick, 0, false};
    CHECK(native_arcade_actors_init(&actors, NATIVE_ARCADE_RACE_BEGINNER,
                                    snapshot_ground, &ground),
          "actor pre-tick ground binding");
    CHECK(native_arcade_actors_stream(&actors, -2, 0, &events),
          "actor stream on pre-tick snapshot");
    trace_push(&trace, TOKEN_ACTOR_STREAM);
    CHECK(ground.queries != 0 && !ground.fault,
          "actor spawn synchronously resolves pre-tick exact floor");

    CHECK(native_arcade_dispatch_slots_transition(&slots, 49, 50),
          "real flag allocation transition");
    trace_push(&trace, TOKEN_SLOT_TRANSITION);
    CHECK(native_arcade_dispatch_slots_snapshot(
              &slots, &player_visible_slots),
          "real player-visible dispatcher snapshot");
    trace_push(&trace, TOKEN_SLOT_SNAPSHOT);
    CHECK(slots.slots[0].pending_spawn && slots.slots[1].pending_spawn &&
              player_visible_slots.objects[0].active == 1 &&
              player_visible_slots.objects[0].x_word ==
                  retained_gate.x_word &&
              player_visible_slots.objects[0].tag == retained_gate.tag &&
              player_visible_slots.objects[1].x_word ==
                  retained_funnel.x_word &&
              player_visible_slots.objects[1].tag == retained_funnel.tag,
          "real pending allocation exposes retained gate/funnel fields");

    CHECK(dynamic_body(&dynamic, &trace), "four dynamic sub-ticks");
    CHECK(native_course_dynamic_snapshot(&dynamic, &post_tick),
          "post-tick mover snapshot");
    trace_push(&trace, TOKEN_POST_TICK_SNAPSHOT);
    CHECK(ground.snapshot == &pre_tick,
          "actor ground remains bound to pre-tick value snapshot");

    /* Manual mover tokens below are scheduler-order witnesses only. */
    trace_push(&trace, TOKEN_P0_CAPTURE);
    trace_push(&trace, TOKEN_P0_PUBLISH);
    trace_push(&trace, TOKEN_P1_CAPTURE);
    trace_push(&trace, TOKEN_P1_PUBLISH);
    trace_push(&trace, TOKEN_B0_CAPTURE);
    trace_push(&trace, TOKEN_B0_PUBLISH);
    trace_push(&trace, TOKEN_B1_CAPTURE);
    trace_push(&trace, TOKEN_B1_PUBLISH);
    trace_push(&trace, TOKEN_SLINKIES_BODY);
    CHECK(native_arcade_dispatch_slots_publish_pending(&slots),
          "real later script-slot publication");
    trace_push(&trace, TOKEN_SLOT_PUBLISH_PENDING);
    CHECK(!slots.slots[0].pending_spawn &&
              slots.slots[0].object.x_word ==
                  dispatch_table->records[7].x_word &&
              slots.slots[0].object.y_word ==
                  dispatch_table->records[7].y_word &&
              slots.slots[0].object.z_word ==
                  dispatch_table->records[7].z_word &&
              slots.slots[0].object.tag == NATIVE_ARCADE_DISPATCH_TAG_FLAG &&
              !slots.slots[1].pending_spawn &&
              slots.slots[1].object.x_word ==
                  dispatch_table->records[8].x_word &&
              slots.slots[1].object.y_word ==
                  dispatch_table->records[8].y_word &&
              slots.slots[1].object.z_word ==
                  dispatch_table->records[8].z_word &&
              slots.slots[1].object.tag == NATIVE_ARCADE_DISPATCH_TAG_FLAG &&
              player_visible_slots.objects[0].x_word ==
                  retained_gate.x_word &&
              player_visible_slots.objects[0].tag == retained_gate.tag &&
              player_visible_slots.generation < slots.generation,
          "real publication cannot change this body's value snapshot");
    trace_push(&trace, TOKEN_BODY_PUBLISH);
    check_trace(&trace, expected, sizeof(expected) / sizeof(expected[0]),
                "outer epoch and stale-slot order");

    /* A real owner activation proves the two snapshots can differ in one body. */
    input.stream_position = 13;
    native_course_dynamic_set_input(&dynamic, input);
    CHECK(dynamic_body(&dynamic, NULL), "queue Beginner dynamic state zero");
    CHECK(native_course_dynamic_snapshot(&dynamic, &epoch_pre),
          "snapshot before pending dynamic drain");
    CHECK(dynamic_body(&dynamic, NULL), "drain Beginner dynamic state zero");
    CHECK(native_course_dynamic_snapshot(&dynamic, &epoch_post),
          "snapshot after pending dynamic drain");
    CHECK(binding_position(level, binding, &x_word, &y_word),
          "dynamic binding position");
    overlay = native_course_dynamic_snapshot_overlay_current(&epoch_pre);
    pre_floor_ok = native_course_arcade_floor_z(
        level->course, &overlay, x_word, y_word, &pre_floor);
    overlay = native_course_dynamic_snapshot_overlay_current(&epoch_post);
    CHECK(native_course_arcade_floor_z(
              level->course, &overlay, x_word, y_word, &post_floor) &&
              epoch_post.geometry_epoch != epoch_pre.geometry_epoch &&
              (!pre_floor_ok || pre_floor != post_floor),
          "post-drain mover epoch resolves independently of pre-tick floor");
}

typedef struct ActorFloorProbe {
    uint32_t rejected_working_hash;
} ActorFloorProbe;

static bool actor_stream_floor_contract(NativeArcadeActors *owner,
                                        SnapshotGroundContext *ground,
                                        ActorFloorProbe *probe,
                                        ContractTrace *trace)
{
    NativeArcadeActors working = *owner;
    NativeArcadeActorEvents events = {0};
    trace_push(trace, TOKEN_ACTOR_STREAM);
    if (!native_arcade_actors_stream(&working, -2, 0, &events)) return false;
    probe->rejected_working_hash = native_arcade_actors_state_hash(&working);
    if (ground->fault || events.overflowed) {
        trace_push(trace, TOKEN_FLOOR_REJECT);
        return false;
    }
    *owner = working;
    return true;
}

static void test_actor_stream_floor_failure_rolls_back(void)
{
    const NativeLevel *beginner =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    const NativeLevel *practice =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    NativeCourseDynamicRuntime dynamic;
    NativeCourseDynamicInput input = {0};
    NativeCourseDynamicSnapshot snapshot;
    SnapshotGroundContext ground;
    NativeArcadeActors actors;
    ActorFloorProbe probe = {0};
    ContractTrace trace = {0};
    static const ContractToken expected[] = {
        TOKEN_ACTOR_STREAM, TOKEN_FLOOR_REJECT,
    };
    uint32_t source_hash;

    input.stream_position_valid = true;
    native_course_dynamic_power_on(&dynamic);
    CHECK(native_course_dynamic_setup(
              &dynamic, beginner->course,
              beginner->arcade_runtime->dynamic, input) &&
              native_course_dynamic_snapshot(&dynamic, &snapshot),
          "actor floor-failure snapshot");
    /* Cross-course binding forces the real exact-floor validator to reject. */
    ground = (SnapshotGroundContext){practice, &snapshot, 0, false};
    CHECK(native_arcade_actors_init(&actors, NATIVE_ARCADE_RACE_BEGINNER,
                                    snapshot_ground, &ground),
          "actor floor rollback source");
    source_hash = native_arcade_actors_state_hash(&actors);
    CHECK(!actor_stream_floor_contract(
              &actors, &ground, &probe, &trace) &&
              ground.queries != 0 && ground.fault &&
              probe.rejected_working_hash != source_hash &&
              native_arcade_actors_state_hash(&actors) == source_hash,
          "sticky exact-floor failure discards actor-stream mutations");
    check_trace(&trace, expected, sizeof(expected) / sizeof(expected[0]),
                "actor floor-failure rollback");
}

static void initialize_sources(NativeArcadeBody players[2],
                               NativeArcadeActors *actors)
{
    memset(players, 0, sizeof(NativeArcadeBody) * 2u);
    memset(actors, 0, sizeof(*actors));
    players[0].index = 0;
    players[1].index = 1;
    players[0].active = 1;
    players[1].active = 1;
    players[0].x = position_word(10);
    players[1].x = position_word(20);
    actors->steelies[0].body.active = 1;
    actors->steelies[0].body.x = position_word(30);
    actors->steelies[1].body.active = 1;
    actors->steelies[1].body.x = position_word(40);
    actors->slinkies[0].active = 1;
    actors->slinkies[0].x = position_word(50);
}

static void test_fresh_per_mover_publication(void)
{
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot snapshot;
    NativeArcadeDispatchOccupant dense[7];
    ContractTrace trace = {0};
    static const ContractToken expected[] = {
        TOKEN_P0_CAPTURE, TOKEN_P0_PUBLISH,
        TOKEN_P1_CAPTURE, TOKEN_P1_PUBLISH,
        TOKEN_B0_CAPTURE, TOKEN_B0_PUBLISH,
        TOKEN_B1_CAPTURE, TOKEN_B1_PUBLISH,
        TOKEN_SLINKIES_BODY, TOKEN_BODY_PUBLISH,
    };
    size_t count = 0;

    initialize_sources(players, &actors);

    trace_push(&trace, TOKEN_P0_CAPTURE);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot),
          "P0 capture");
    CHECK(snapshot.players[0].word_x == 10 &&
              snapshot.players[1].word_x == 20 &&
              snapshot.steelies[0].word_x == 30,
          "P0 sees the body-start pools");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0,
              dense, 7, &count) && count == 4 && dense[0].x_word == 20 &&
              dense[1].x_word == 30 && dense[2].x_word == 40 &&
              dense[3].x_word == 50,
          "P0 dense order and self exclusion");

    /* P0 publishes before the fresh P1 capture. */
    players[0].x = position_word(11);
    trace_push(&trace, TOKEN_P0_PUBLISH);
    trace_push(&trace, TOKEN_P1_CAPTURE);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot) &&
              snapshot.players[0].word_x == 11 &&
              snapshot.steelies[0].word_x == 30,
          "P1 sees P0 commit and pre-Steelie coordinates");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 1,
              dense, 7, &count) && count == 4 && dense[0].x_word == 11 &&
              dense[1].x_word == 30,
          "P1 dense view");

    /* Both players publish before B0; B1 then sees B0's publication. */
    players[1].x = position_word(21);
    trace_push(&trace, TOKEN_P1_PUBLISH);
    trace_push(&trace, TOKEN_B0_CAPTURE);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot) &&
              snapshot.players[0].word_x == 11 &&
              snapshot.players[1].word_x == 21 &&
              snapshot.steelies[0].word_x == 30 &&
              snapshot.steelies[1].word_x == 40,
          "B0 sees committed players and pre-B0/B1 bodies");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 0,
              dense, 7, &count) && count == 4 && dense[0].x_word == 11 &&
              dense[1].x_word == 21 && dense[2].x_word == 40 &&
              dense[3].x_word == 50,
          "B0 appears exactly once through mover ownership");

    actors.steelies[0].body.x = position_word(31);
    trace_push(&trace, TOKEN_B0_PUBLISH);
    trace_push(&trace, TOKEN_B1_CAPTURE);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot) &&
              snapshot.steelies[0].word_x == 31 &&
              snapshot.steelies[1].word_x == 40,
          "B1 sees B0 commit and its own pre-body coordinate");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 1,
              dense, 7, &count) && count == 4 && dense[0].x_word == 11 &&
              dense[1].x_word == 21 && dense[2].x_word == 31 &&
              dense[3].x_word == 50,
          "B1 appears exactly once through mover ownership");

    actors.steelies[1].body.x = position_word(41);
    trace_push(&trace, TOKEN_B1_PUBLISH);
    trace_push(&trace, TOKEN_SLINKIES_BODY);
    /* Test-only token fixture for a post-body Slinky write. */
    players[0].y = position_word(12);
    trace_push(&trace, TOKEN_BODY_PUBLISH);
    check_trace(&trace, expected, sizeof(expected) / sizeof(expected[0]),
                "P0/P1/B0/B1/Slinkies publication order");
}

static void test_state_three_is_an_exclusive_hold(void)
{
    NativeArcadeBody body = {0};
    NativeArcadeBody refused;
    NativeArcadeDispatchResult result;
    NativeArcadeDispatchWorld world = {0};
    uint8_t timer = NATIVE_ARCADE_DISPATCH_HOLD_BODIES;
    uint8_t refused_timer;
    int body_index;

    body.active = NATIVE_ARCADE_BODY_LIVE;
    body.state = NATIVE_ARCADE_DISPATCH_STATE_HOLD;
    body.surface_tag = NATIVE_ARCADE_DISPATCH_TAG_FUNNEL;
    body.x = INT32_C(0x12340000);
    body.y = -INT32_C(0x12340000);
    body.z = INT32_C(0x3f800000);
    body.velocity_x = INT32_C(0x11111);
    body.velocity_y = -INT32_C(0x22222);
    world.ground = fixed_ground;

    refused = body;
    refused_timer = timer;
    memset(&result, 0, sizeof(result));
    result.event_count = 77;
    result.end_body = true;
    CHECK(!native_arcade_dispatch_body(&refused, &refused_timer, true,
                                       &world, &result) &&
              refused.state == body.state && refused.x == body.x &&
              refused.velocity_x == body.velocity_x &&
              refused_timer == timer && result.event_count == 77 &&
              result.end_body,
          "normal dispatcher refuses state 3 without writes");

    for (body_index = 0;
         body_index < NATIVE_ARCADE_DISPATCH_HOLD_BODIES - 1;
         ++body_index) {
        CHECK(native_arcade_dispatch_hold_body(&body, &timer, &result) &&
                  !result.hold_released &&
                  body.state == NATIVE_ARCADE_DISPATCH_STATE_HOLD &&
                  body.x == INT32_C(0x12340000) &&
                  body.y == -INT32_C(0x12340000) &&
                  body.z == INT32_C(0x3f800000) &&
                  body.velocity_x == INT32_C(0x11111) &&
                  body.velocity_y == -INT32_C(0x22222),
              "hold body %d remains frozen", body_index);
    }
    CHECK(timer == 1 &&
              native_arcade_dispatch_hold_body(&body, &timer, &result) &&
              timer == 0 && result.hold_released && body.state == 0 &&
              body.surface_tag == 0 && result.event_count == 1 &&
              result.events[0].type ==
                  NATIVE_ARCADE_DISPATCH_EVENT_AWARD,
          "the eighteenth hold body releases and awards");

    body.state = NATIVE_ARCADE_DISPATCH_STATE_HOLD;
    body.surface_tag = 0;
    timer = 9;
    CHECK(native_arcade_dispatch_hold_body(&body, &timer, &result) &&
              body.state == NATIVE_ARCADE_DISPATCH_STATE_HOLD &&
              body.surface_tag == 0 && timer == 9 &&
              !result.hold_released && result.event_count == 0,
          "a tagless state-3 body never releases or consumes its timer");
}

typedef struct PlacementState {
    NativeArcadeProgress progress;
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    int32_t placed_z;
    uint32_t publication;
} PlacementState;

typedef struct PlacementProbe {
    const NativeLevel *level;
    const NativeCourseDynamicSnapshot *floor_snapshot;
    int16_t floor_x_word;
    int16_t floor_y_word;
    int32_t floor_output;
    uint8_t layer_seen_by_floor;
    NativeArcadeRespawnOccupancy hold_end_occupancy;
} PlacementProbe;

/* Test-only scheduler fixture: this is not a dormant production transaction. */
static bool placement_contract(PlacementState *owner,
                               uint8_t target_layer,
                               PlacementProbe *probe,
                               ContractTrace *trace)
{
    PlacementState working = *owner;
    NativeArcadeOccupancySnapshot snapshot;
    NativeArcadeRespawnOccupancy occupancy;
    NativeCourseCornerOverlay overlay;

    if (!native_arcade_occupancy_capture(
            working.players, 2, &working.actors, &snapshot) ||
        !native_arcade_occupancy_respawn_view(&snapshot, 0, &occupancy)) {
        return false;
    }
    trace_push(trace, TOKEN_HOLD_END_CAPTURE);
    probe->hold_end_occupancy = occupancy;

    trace_push(trace, TOKEN_FLOOR_QUERY);
    probe->layer_seen_by_floor = working.progress.live_layer;
    probe->floor_output = INT32_C(0x12345678);
    overlay = native_course_dynamic_snapshot_overlay_current(
        probe->floor_snapshot);
    if (!native_course_arcade_floor_z(
            probe->level->course, &overlay,
            probe->floor_x_word, probe->floor_y_word,
            &probe->floor_output)) {
        trace_push(trace, TOKEN_FLOOR_REJECT);
        return false;
    }
    working.placed_z = probe->floor_output;
    native_arcade_progress_place(&working.progress, target_layer);
    trace_push(trace, TOKEN_LAYER_COMMIT);

    ++working.publication;
    *owner = working;
    trace_push(trace, TOKEN_PLACEMENT_PUBLISH);
    return true;
}

static void test_hold_end_placement_transaction(void)
{
    PlacementState state = {0};
    PlacementState before_failure;
    ExactFloorFixture floor_fixture;
    PlacementProbe probe = {0};
    NativeArcadeOccupancySnapshot hold_start;
    ContractTrace trace = {0};
    static const ContractToken success[] = {
        TOKEN_HOLD_END_CAPTURE, TOKEN_FLOOR_QUERY,
        TOKEN_LAYER_COMMIT, TOKEN_PLACEMENT_PUBLISH,
    };
    static const ContractToken floor_failure[] = {
        TOKEN_HOLD_END_CAPTURE, TOKEN_FLOOR_QUERY, TOKEN_FLOOR_REJECT,
    };
    uint32_t actor_hash_before;

    CHECK(exact_floor_fixture(&floor_fixture),
          "real exact-floor placement fixture");
    probe.level = floor_fixture.level;
    probe.floor_snapshot = &floor_fixture.current;
    probe.floor_x_word = floor_fixture.x_word;
    probe.floor_y_word = floor_fixture.y_word;
    initialize_sources(state.players, &state.actors);
    state.progress.live_layer = 5;
    state.progress.saved_layer = 4;
    state.progress.saved_cell_x = 61;
    state.progress.saved_cell_y = 70;
    state.progress.saved_z_q16 = INT32_C(0x3f900000);
    state.placed_z = INT32_C(0x11223344);

    CHECK(native_arcade_occupancy_capture(
              state.players, 2, &state.actors, &hold_start),
          "hold-start occupancy capture");
    state.players[1].x = position_word(22);
    state.actors.steelies[0].body.x = position_word(33);

    CHECK(placement_contract(&state, 7, &probe, &trace),
          "hold-end placement success");
    CHECK(hold_start.players[1].word_x == 20 &&
              hold_start.steelies[0].word_x == 30 &&
              probe.hold_end_occupancy.players[1].word_x == 22 &&
              probe.hold_end_occupancy.steelies[0].word_x == 33,
          "placement rescans occupancy at hold end");
    CHECK(probe.layer_seen_by_floor == 5 &&
              state.progress.live_layer == 7 &&
              state.placed_z == probe.floor_output && state.publication == 1,
          "floor query precedes target-layer commit and publication");
    CHECK(state.progress.saved_layer == 4 &&
              state.progress.saved_cell_x == 61 &&
              state.progress.saved_cell_y == 70 &&
              state.progress.saved_z_q16 == INT32_C(0x3f900000),
          "hold-end rescan does not replace the saved progress query");
    check_trace(&trace, success, sizeof(success) / sizeof(success[0]),
                "successful placement");

    before_failure = state;
    actor_hash_before = native_arcade_actors_state_hash(&state.actors);
    probe.floor_snapshot = &floor_fixture.unresolved;
    probe.layer_seen_by_floor = 0;
    memset(&trace, 0, sizeof(trace));
    CHECK(!placement_contract(&state, 9, &probe, &trace),
          "unresolved placement floor fails closed");
    CHECK(state.progress.live_layer == before_failure.progress.live_layer &&
              state.progress.saved_layer == before_failure.progress.saved_layer &&
              state.progress.saved_cell_x ==
                  before_failure.progress.saved_cell_x &&
              state.progress.saved_cell_y ==
                  before_failure.progress.saved_cell_y &&
              state.progress.saved_z_q16 ==
                  before_failure.progress.saved_z_q16 &&
              state.placed_z == before_failure.placed_z &&
              state.publication == before_failure.publication &&
              state.players[0].x == before_failure.players[0].x &&
              state.players[1].x == before_failure.players[1].x &&
              native_arcade_actors_state_hash(&state.actors) ==
                  actor_hash_before &&
              probe.floor_output == INT32_C(0x12345678),
          "floor failure publishes no gameplay prefix");
    check_trace(&trace, floor_failure,
                sizeof(floor_failure) / sizeof(floor_failure[0]),
                "failed placement");
}

static void test_progress_order_is_value_owned(void)
{
    NativeArcadeProgress progress = {5, 2, -1, -2, INT32_C(3)};
    NativeArcadeRegionResult region;
    int32_t x = INT32_C(66) << 19;
    int32_t y = INT32_C(67) << 19;
    int32_t z = INT32_C(0x3fe00000);

    CHECK(native_arcade_progress_save_if_safe(&progress, 0, 0, x, y, z),
          "safe quartet saved before physics");
    x += INT32_C(1) << 19;
    y -= INT32_C(2) << 19;
    z -= INT32_C(0x10000);
    CHECK(progress.saved_cell_x == 66 && progress.saved_cell_y == 67 &&
              progress.saved_z_q16 == INT32_C(0x3fe00000) &&
              progress.saved_layer == 5,
          "post-save body mutation cannot rewrite the saved quartet");

    CHECK(native_arcade_region_departure(
              &native_arcade_region_practice, progress.live_layer,
              72, 68, 72, 69, &region) && region.record_index == 8 &&
              region.old_layer == 5 && region.new_layer == 4 &&
              progress.live_layer == 5 && progress.saved_layer == 5,
          "airborne-capable region evaluation is pure and pre-support");
    native_arcade_progress_place(&progress, region.new_layer);
    CHECK(progress.live_layer == 4 && progress.saved_layer == 5 &&
              progress.saved_cell_x == 66 && progress.saved_cell_y == 67,
          "region commit changes only live progress");

    native_arcade_progress_setup(&progress);
    CHECK(progress.live_layer == 0 && progress.saved_layer == 5 &&
              progress.saved_cell_x == 66 && progress.saved_cell_y == 67 &&
              progress.saved_z_q16 == INT32_C(0x3fe00000),
          "race setup resets live progress and preserves the saved quartet");
}

typedef struct EventProbe {
    uint32_t rejected_working_hash;
} EventProbe;

static bool actor_stream_contract(NativeArcadeActors *owner,
                                  EventProbe *probe,
                                  ContractTrace *trace)
{
    NativeArcadeActors working = *owner;
    NativeArcadeActorEvents events = {0};

    events.count = NATIVE_ARCADE_ACTOR_EVENT_CAPACITY;
    trace_push(trace, TOKEN_ACTOR_STREAM);
    if (!native_arcade_actors_stream(&working, -1, 0, &events)) return false;
    probe->rejected_working_hash = native_arcade_actors_state_hash(&working);
    if (events.overflowed) {
        trace_push(trace, TOKEN_EVENT_REJECT);
        return false;
    }
    *owner = working;
    return true;
}

static void test_overflow_requires_copy_on_write(void)
{
    NativeArcadeActors source;
    EventProbe probe = {0};
    ContractTrace trace = {0};
    static const ContractToken rejected[] = {
        TOKEN_ACTOR_STREAM, TOKEN_EVENT_REJECT,
    };
    uint32_t source_hash;

    CHECK((size_t)NATIVE_GAME_MAX_EVENTS <
              (size_t)NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY,
          "current NativeGame sink must remain documented as insufficient");
    CHECK(native_arcade_actors_init(&source, NATIVE_ARCADE_RACE_BEGINNER,
                                    fixed_ground, NULL),
          "actor source init");
    source_hash = native_arcade_actors_state_hash(&source);
    CHECK(!actor_stream_contract(&source, &probe, &trace) &&
              probe.rejected_working_hash != source_hash &&
              native_arcade_actors_state_hash(&source) == source_hash,
          "overflow follows mutation, so only a discarded working copy rolls back");
    check_trace(&trace, rejected, sizeof(rejected) / sizeof(rejected[0]),
                "event-overflow rollback");
}

int main(void)
{
    test_outer_epoch_and_slot_order();
    test_actor_stream_floor_failure_rolls_back();
    test_fresh_per_mover_publication();
    test_state_three_is_an_exclusive_hold();
    test_hold_end_placement_transaction();
    test_progress_order_is_value_owned();
    test_overflow_requires_copy_on_write();
    if (failures != 0) {
        fprintf(stderr, "%d transaction contract check(s) failed\n", failures);
        return 1;
    }
    puts("native arcade transaction contract tests passed");
    return 0;
}
