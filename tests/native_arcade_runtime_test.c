#include "levels_arcade_preview.h"
#include "native_arcade_actors.h"
#include "native_arcade_dispatch_tables.h"
#include "native_arcade_runtime.h"
#include "native_course_arcade_dynamic_sidecars.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct RuntimeHarness {
    const NativeLevel *level;
    NativeArcadeStreamController stream;
    NativeCourseDynamicRuntime dynamic;
    NativeArcadeActors actors;
    int16_t actor_sector;
} RuntimeHarness;

static int32_t fixed_ground(void *context, int32_t x, int32_t y)
{
    (void)context;
    (void)x;
    (void)y;
    return INT32_C(0x3f880000);
}

static NativeCourseDynamicInput setup_input(void)
{
    NativeCourseDynamicInput input = {0};
    input.stream_position = 0;
    input.stream_position_valid = true;
    return input;
}

static void harness_power_on(RuntimeHarness *harness)
{
    memset(harness, 0, sizeof(*harness));
    native_arcade_stream_power_on(&harness->stream);
    native_course_dynamic_power_on(&harness->dynamic);
}

static void harness_full_setup(RuntimeHarness *harness,
                               const NativeLevel *level,
                               NativeArcadeStreamSetupCounter counter_mode,
                               NativeArcadeActorEvents *events)
{
    const NativeArcadeRuntime *descriptor = level->arcade_runtime;
    assert(descriptor != NULL);
    assert(descriptor->tables != NULL);
    assert(descriptor->tables->dispatcher != NULL);
    assert(descriptor->tables->dispatcher->race == descriptor->race);
    assert(descriptor->tables->landing == NULL);
    assert(native_arcade_stream_setup(&harness->stream, &descriptor->stream,
                                      descriptor->stream.axis_min,
                                      counter_mode));
    assert(native_course_dynamic_setup(&harness->dynamic, level->course,
                                       descriptor->dynamic, setup_input()));
    assert(native_arcade_actors_init(&harness->actors, descriptor->race,
                                     fixed_ground, NULL));
    /* Proved full-setup synthetic stream edge for Practice and Beginner. */
    harness->actor_sector = -2;
    assert(native_arcade_actors_stream(&harness->actors, -2, 0, events));
    harness->actor_sector = 0;
    harness->level = level;
}

static void harness_inject_counter(RuntimeHarness *harness, uint32_t counter)
{
    /* The source is intentionally external: NativeGame has no proved counter. */
    native_arcade_stream_inject_submitted_frame_counter(&harness->stream,
                                                        counter);
}

static NativeCourseDynamicInput dynamic_input(
    const NativeArcadeStreamOutput *output)
{
    NativeCourseDynamicInput input = {0};
    size_t player;
    for (player = 0; player < NATIVE_ARCADE_STREAM_PLAYER_COUNT; ++player) {
        input.player_x[player] = output->player_cell_x[player];
        input.player_y[player] = output->player_cell_y[player];
        input.player_position_valid[player] =
            output->player_position_valid[player];
    }
    input.stream_position = output->stream_position;
    input.stream_position_valid = output->stream_position_valid;
    return input;
}

static NativeArcadeStreamPlan harness_body(
    RuntimeHarness *harness,
    const NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT],
    NativeArcadeActorEvents *events)
{
    NativeArcadeStreamPlan plan;
    unsigned tick;
    assert(native_arcade_stream_prepare(&harness->stream,
                                        &harness->level->arcade_runtime->stream,
                                        players, &plan));
    assert(native_arcade_actors_stream(
        &harness->actors, (int8_t)harness->actor_sector,
        (int8_t)plan.output.stream_position, events));
    harness->actor_sector = plan.output.stream_position;
    native_course_dynamic_set_input(&harness->dynamic,
                                    dynamic_input(&plan.output));
    for (tick = 0; tick < NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY; ++tick) {
        bool body = native_course_dynamic_tick_120hz(&harness->dynamic);
        assert(body == (tick + 1 == NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY));
    }
    assert(native_arcade_stream_commit(&harness->stream, &plan));
    /* Arcade controller input is the stored projection from the prior body. */
    native_arcade_stream_refresh_projections(&harness->stream, players);
    return plan;
}

/* Player respawn is deliberately not a full-stage setup. */
static void harness_player_respawn(RuntimeHarness *harness)
{
    (void)harness;
}

static uint64_t hash_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
}

static uint64_t hash_u64(uint64_t hash, uint64_t value)
{
    unsigned byte;
    for (byte = 0; byte < 8; ++byte) {
        hash = hash_byte(hash, (uint8_t)(value >> (byte * 8)));
    }
    return hash;
}

static uint64_t harness_hash(const RuntimeHarness *harness)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = hash_u64(hash, native_arcade_stream_state_hash(&harness->stream));
    hash = hash_u64(hash, native_course_dynamic_state_hash(&harness->dynamic));
    hash = hash_u64(hash,
                    native_arcade_actors_state_hash(&harness->actors));
    return hash;
}

static void test_descriptors_and_sidecars(void)
{
    const NativeLevel *practice =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    const NativeLevel *beginner =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    assert(practice->arcade_runtime != NULL);
    assert(beginner->arcade_runtime != NULL);
    assert(practice->arcade_runtime->dynamic->binding_count ==
           NATIVE_ARCADE_PRACTICE_DYNAMIC_BINDING_COUNT);
    assert(practice->arcade_runtime->dynamic->variant_count ==
           NATIVE_ARCADE_PRACTICE_DYNAMIC_VARIANT_COUNT);
    assert(beginner->arcade_runtime->dynamic->binding_count ==
           NATIVE_ARCADE_BEGINNER_DYNAMIC_BINDING_COUNT);
    assert(beginner->arcade_runtime->dynamic->variant_count ==
           NATIVE_ARCADE_BEGINNER_DYNAMIC_VARIANT_COUNT);
    assert(native_course_dynamic_validate_sidecar(
        practice->arcade_runtime->dynamic));
    assert(native_course_dynamic_validate_sidecar(
        beginner->arcade_runtime->dynamic));
    assert(native_course_dynamic_sidecar_hash(
               practice->arcade_runtime->dynamic) ==
           NATIVE_ARCADE_PRACTICE_DYNAMIC_IDENTITY);
    assert(native_course_dynamic_sidecar_hash(
               beginner->arcade_runtime->dynamic) ==
           NATIVE_ARCADE_BEGINNER_DYNAMIC_IDENTITY);
}

static void test_setup_restart_advance_and_respawn(void)
{
    RuntimeHarness harness;
    NativeArcadeActorEvents events = {0};
    const NativeLevel *practice =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    const NativeLevel *beginner =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    uint16_t practice_words[9];
    uint64_t stream_before;
    uint64_t dynamic_before;
    uint32_t actors_before;
    size_t word;

    harness_power_on(&harness);
    harness_full_setup(&harness, practice, NATIVE_ARCADE_STREAM_CLEAR_COUNTER,
                       &events);
    assert(native_arcade_stream_state_hash(&harness.stream) ==
           UINT64_C(0x51bd6a0596001175));
    assert(native_arcade_actors_state_hash(&harness.actors) ==
           UINT32_C(0xfd10df55));
    for (word = 0; word < 9; ++word) {
        assert(harness.dynamic.words[word] == UINT16_C(0xf040));
        practice_words[word] = harness.dynamic.words[word];
    }

    harness_inject_counter(&harness, 99);
    memset(&events, 0, sizeof(events));
    harness_full_setup(&harness, practice, NATIVE_ARCADE_STREAM_CLEAR_COUNTER,
                       &events);
    assert(harness.stream.submitted_frame_counter == 0);
    for (word = 0; word < 9; ++word) {
        assert(harness.dynamic.words[word] == practice_words[word]);
    }

    harness_inject_counter(&harness, 77);
    memset(&events, 0, sizeof(events));
    harness_full_setup(&harness, beginner, NATIVE_ARCADE_STREAM_CARRY_COUNTER,
                       &events);
    assert(native_arcade_stream_state_hash(&harness.stream) ==
           UINT64_C(0x9137577d2fce8f68));
    assert(harness.stream.submitted_frame_counter == 77);
    /* Beginner owner [13,40] is absent at setup sector zero: P0 carries. */
    for (word = 0; word < 9; ++word) {
        assert(harness.dynamic.words[word] == practice_words[word]);
    }
    for (word = 9; word < NATIVE_COURSE_DYNAMIC_WORD_COUNT; ++word) {
        assert(harness.dynamic.words[word] == 0);
    }
    assert(!harness.dynamic.owners[0].active);
    assert(native_arcade_actors_state_hash(&harness.actors) ==
           UINT32_C(0x4c321d32));

    stream_before = native_arcade_stream_state_hash(&harness.stream);
    dynamic_before = native_course_dynamic_state_hash(&harness.dynamic);
    actors_before = native_arcade_actors_state_hash(&harness.actors);
    harness_player_respawn(&harness);
    assert(native_arcade_stream_state_hash(&harness.stream) == stream_before);
    assert(native_course_dynamic_state_hash(&harness.dynamic) == dynamic_before);
    assert(native_arcade_actors_state_hash(&harness.actors) == actors_before);
}

static NativeArcadeStreamPlayer normal_player(int16_t x, int16_t y,
                                               int16_t z)
{
    NativeArcadeStreamPlayer player = {0};
    player.x_high = x;
    player.y_high = y;
    player.z_high = z;
    player.active_byte = 1;
    player.state_byte = 0;
    player.present = true;
    return player;
}

static void test_projection_and_patch_lag(void)
{
    RuntimeHarness harness;
    NativeArcadeActorEvents events = {0};
    NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT] = {0};
    NativeArcadeStreamPlan first;
    NativeArcadeStreamPlan second;
    uint16_t words_before[12];
    size_t word;

    harness_power_on(&harness);
    harness_full_setup(
        &harness, native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE),
        NATIVE_ARCADE_STREAM_CLEAR_COUNTER, &events);
    harness_inject_counter(&harness, 0);
    players[0] = normal_player(140, 140, 16384); /* reviewed progress 184 */
    first = harness_body(&harness, players, &events);
    assert(first.polled && first.selected_player == -1 &&
           !first.movement_attempted);
    players[0] = normal_player(220, 108, 16378);
    second = harness_body(&harness, players, &events);
    assert(second.selected_player == 0 && second.selected_progress == 184);
    assert(native_arcade_stream_project_player(&players[0],
                                                second.source.axis).progress !=
           second.selected_progress);

    harness_inject_counter(&harness, 77);
    memset(&events, 0, sizeof(events));
    harness_full_setup(
        &harness, native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER),
        NATIVE_ARCADE_STREAM_CARRY_COUNTER, &events);
    memcpy(words_before, harness.dynamic.words, sizeof(words_before));
    /* Test-only placement at the proved lower owner bound; no source is inferred. */
    harness.stream.axis = (int16_t)(harness.level->arcade_runtime->stream.axis_min +
                                    13 * 16);
    harness.actor_sector = 13;
    memset(players, 0, sizeof(players));
    harness_inject_counter(&harness, 1); /* inactive cadence: output only */
    (void)harness_body(&harness, players, &events);
    assert(harness.dynamic.owners[0].active);
    assert(harness.dynamic.owners[0].pending_valid);
    assert(memcmp(words_before, harness.dynamic.words,
                  sizeof(words_before)) == 0);
    (void)harness_body(&harness, players, &events);
    assert(!harness.dynamic.owners[0].pending_valid);
    for (word = 0; word < 12; ++word) {
        assert(harness.dynamic.words[word] ==
               harness.level->arcade_runtime->dynamic->programs[0]
                   .states[0].spans[0].words[word]);
    }
}

static void test_event_overflow(void)
{
    NativeArcadeActors actors;
    NativeArcadeActorEvents events;
    NativeArcadeActorEvent last;
    memset(&events, 0xa5, sizeof(events));
    events.count = NATIVE_ARCADE_ACTOR_EVENT_CAPACITY;
    events.overflowed = false;
    last = events.items[NATIVE_ARCADE_ACTOR_EVENT_CAPACITY - 1];
    assert(native_arcade_actors_init(&actors, NATIVE_ARCADE_RACE_BEGINNER,
                                     fixed_ground, NULL));
    assert(native_arcade_actors_stream(&actors, -2, 0, &events));
    assert(events.count == NATIVE_ARCADE_ACTOR_EVENT_CAPACITY);
    assert(events.overflowed);
    assert(memcmp(&last,
                  &events.items[NATIVE_ARCADE_ACTOR_EVENT_CAPACITY - 1],
                  sizeof(last)) == 0);
    assert(native_arcade_actors_state_hash(&actors) ==
           UINT32_C(0x4c321d32));
}

static void test_twin_hash(void)
{
    RuntimeHarness left;
    RuntimeHarness right;
    NativeArcadeActorEvents left_events = {0};
    NativeArcadeActorEvents right_events = {0};
    const NativeLevel *practice =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    const NativeLevel *beginner =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);

    harness_power_on(&left);
    harness_power_on(&right);
    harness_full_setup(&left, practice, NATIVE_ARCADE_STREAM_CLEAR_COUNTER,
                       &left_events);
    harness_full_setup(&right, practice, NATIVE_ARCADE_STREAM_CLEAR_COUNTER,
                       &right_events);
    harness_inject_counter(&left, 77);
    harness_inject_counter(&right, 77);
    harness_full_setup(&left, beginner, NATIVE_ARCADE_STREAM_CARRY_COUNTER,
                       &left_events);
    harness_full_setup(&right, beginner, NATIVE_ARCADE_STREAM_CARRY_COUNTER,
                       &right_events);
    assert(harness_hash(&left) == harness_hash(&right));
    harness_inject_counter(&right, 78);
    assert(harness_hash(&left) != harness_hash(&right));
}

int main(void)
{
    test_descriptors_and_sidecars();
    test_setup_restart_advance_and_respawn();
    test_projection_and_patch_lag();
    test_event_overflow();
    test_twin_hash();
    puts("native_arcade_runtime_test: ok");
    return 0;
}
