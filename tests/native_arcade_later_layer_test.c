#include "native_arcade_later_layer.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, message)                                      \
    do {                                                               \
        if (!(condition)) {                                            \
            fprintf(stderr, "FAIL: %s\n", (message));                 \
            ++failures;                                                \
        }                                                              \
    } while (0)

static const uint8_t object_tags[6] = {
    0x0b, 0x0b, 0x0d, 0x0b, 0x0b, 0x0d,
};

static const uint8_t object_commands[6] = {
    0x47, 0x49, 0x4b, 0x4d, 0x4f, 0x51,
};

static void setup_aerial(NativeArcadeLaterLayerState *state)
{
    size_t index;
    native_arcade_later_layer_state_init(state);
    for (index = 0; index < 6; ++index) {
        NativeArcadeLaterLayerScriptSlot *slot = &state->scripts[index * 3];
        slot->active = 1;
        slot->state = 4;
        slot->layer = (uint8_t)(30 + index);
        slot->tag = object_tags[index];
        slot->script_pc = UINT32_C(0x55550000) + (uint32_t)index;
        slot->animation_pc_a = UINT32_C(0x66660000) + (uint32_t)index;
        slot->animation_pc_b = UINT32_C(0x77770000) + (uint32_t)index;
        slot->pose = UINT32_C(0x88880000) + (uint32_t)index;
        memset(slot->retained, (int)(0xa0 + index), sizeof(slot->retained));
    }
    CHECK(native_arcade_later_layer_state_reseal(state),
          "canonical Aerial state reseals");
}

static NativeArcadeLaterLayerInput input_for(uint8_t race, uint8_t layer)
{
    NativeArcadeLaterLayerInput input;
    memset(&input, 0, sizeof(input));
    input.race = race;
    input.target_layer = layer;
    input.player_count = 2;
    return input;
}

static bool transact(NativeArcadeLaterLayerState *state,
                     NativeArcadeLaterLayerEventBuffer *events,
                     const NativeArcadeLaterLayerInput *input,
                     NativeArcadeLaterLayerResult *result)
{
    NativeArcadeLaterLayerPlan plan;
    native_arcade_later_layer_plan_init(&plan);
    return native_arcade_later_layer_prepare(
               &plan, state, events, input, result) &&
           native_arcade_later_layer_commit(&plan, state, events, result);
}

static uint16_t expected_rng_step(uint16_t seed)
{
    uint8_t mixed = (uint8_t)((seed >> 8) ^ (seed & UINT16_C(0xff)));
    uint16_t bit;
    if (mixed == 0) mixed = UINT8_C(0x40);
    bit = (mixed & UINT8_C(0x40)) != 0 ? UINT16_C(1) : UINT16_C(0);
    return (uint16_t)((uint16_t)(seed << 1) | bit);
}

static uint16_t expected_rng_three(uint16_t seed)
{
    return expected_rng_step(expected_rng_step(expected_rng_step(seed)));
}

static void test_no_effect_races(void)
{
    const uint8_t races[] = {
        NATIVE_ARCADE_LATER_RACE_INTERMEDIATE,
        NATIVE_ARCADE_LATER_RACE_ULTIMATE,
    };
    size_t index;
    for (index = 0; index < sizeof(races); ++index) {
        NativeArcadeLaterLayerState state;
        NativeArcadeLaterLayerState before;
        NativeArcadeLaterLayerEventBuffer events;
        NativeArcadeLaterLayerEventBuffer events_before;
        NativeArcadeLaterLayerInput input = input_for(races[index], 0xff);
        NativeArcadeLaterLayerResult result = {0};
        native_arcade_later_layer_state_init(&state);
        state.cue_latch = UINT8_C(0xa4);
        state.layer_timer = UINT16_C(0x1234);
        state.rng = UINT16_C(0xbeef);
        CHECK(native_arcade_later_layer_state_reseal(&state),
              "no-effect source reseals");
        before = state;
        native_arcade_later_layer_event_buffer_init(&events, 0, 9);
        events_before = events;
        input.source_player_state = index == 0 ? 4 : 7;
        CHECK(transact(&state, &events, &input, &result),
              "Intermediate/Ultimate no-effect transaction succeeds");
        CHECK(memcmp(&state, &before, sizeof(state)) == 0,
              "no-effect race leaves shared state byte-identical");
        CHECK(memcmp(&events, &events_before, sizeof(events)) == 0,
              "no-effect race leaves event sink byte-identical");
        CHECK(result.emitted == 0 && result.race == races[index] &&
                  result.target_layer == UINT8_MAX,
              "no-effect race publishes only deterministic result metadata");
    }
}

static void test_silly_latches_and_event_failures(void)
{
    NativeArcadeLaterLayerState state;
    NativeArcadeLaterLayerEventBuffer events;
    NativeArcadeLaterLayerInput input =
        input_for(NATIVE_ARCADE_LATER_RACE_SILLY, 5);
    NativeArcadeLaterLayerResult result = {0};
    NativeArcadeLaterLayerPlan plan;
    NativeArcadeLaterLayerState state_before;
    NativeArcadeLaterLayerEventBuffer events_before;
    NativeArcadeLaterLayerResult result_before;

    native_arcade_later_layer_state_init(&state);
    state.cue_latch = UINT8_C(0x80);
    CHECK(native_arcade_later_layer_state_reseal(&state),
          "Silly source reseals");
    native_arcade_later_layer_event_buffer_init(&events, 1, 7);
    CHECK(transact(&state, &events, &input, &result),
          "Silly layer 5 first entry succeeds");
    CHECK(state.cue_latch == UINT8_C(0x81) && state.layer_timer == 0,
          "Silly layer 5 sets only latch bit zero and no timer");
    CHECK(events.count == 1 && events.last_sequence == 8 &&
              events.event.sequence == 8 && events.event.command == 0x15 &&
              result.emitted == 1 && result.raw_command == 0x15,
          "Silly layer 5 emits exact raw command once");

    native_arcade_later_layer_event_buffer_init(&events, 0, 8);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "Silly layer 5 repeat succeeds with zero capacity");
    CHECK(events.count == 0 && result.emitted == 0,
          "Silly layer 5 repeat consumes no event");

    input.target_layer = 6;
    input.muted = 1;
    native_arcade_later_layer_event_buffer_init(&events, 1, 8);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "muted Silly layer 6 succeeds");
    CHECK(state.cue_latch == UINT8_C(0x83) && events.event.command == 0 &&
              result.emitted == 1 && result.raw_command == 0,
          "mute substitutes raw command zero without suppressing latch/event");

    native_arcade_later_layer_state_init(&state);
    native_arcade_later_layer_event_buffer_init(&events, 0, 44);
    input.target_layer = 5;
    input.muted = 0;
    memset(&result, 0x5a, sizeof(result));
    state_before = state;
    events_before = events;
    result_before = result;
    native_arcade_later_layer_plan_init(&plan);
    CHECK(!native_arcade_later_layer_prepare(
              &plan, &state, &events, &input, &result),
          "cue rejects zero event capacity");
    CHECK(memcmp(&state, &state_before, sizeof(state)) == 0 &&
              memcmp(&events, &events_before, sizeof(events)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0,
          "capacity failure rolls back state, event and result");

    native_arcade_later_layer_event_buffer_init(&events, 1, UINT64_MAX);
    events_before = events;
    CHECK(!native_arcade_later_layer_prepare(
              &plan, &state, &events, &input, &result),
          "cue rejects sequence exhaustion");
    CHECK(memcmp(&events, &events_before, sizeof(events)) == 0,
          "sequence exhaustion leaves sink byte-identical");

    native_arcade_later_layer_event_buffer_init(&events, 1, 44);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "capacity retry succeeds");
    CHECK(state.cue_latch == 1 && events.event.command == 0x15 &&
              events.last_sequence == 45,
          "capacity retry consumes latch/event exactly once");
}

static void test_aerial_latches_timer_and_total_failure(void)
{
    NativeArcadeLaterLayerState state;
    NativeArcadeLaterLayerEventBuffer events;
    NativeArcadeLaterLayerInput input =
        input_for(NATIVE_ARCADE_LATER_RACE_AERIAL, 20);
    NativeArcadeLaterLayerResult result = {0};

    setup_aerial(&state);
    state.cue_latch = UINT8_C(0x80);
    CHECK(native_arcade_later_layer_state_reseal(&state),
          "Aerial latch source reseals");
    native_arcade_later_layer_event_buffer_init(&events, 1, 2);
    CHECK(transact(&state, &events, &input, &result),
          "Aerial layer 20 succeeds");
    CHECK(state.cue_latch == UINT8_C(0x81) &&
              events.event.command == 0x0f && state.layer_timer == 0,
          "Aerial layer 20 sets exact latch/cue without timer");

    input.target_layer = 7;
    native_arcade_later_layer_event_buffer_init(&events, 1, 3);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "Aerial layer 7 succeeds");
    CHECK(state.cue_latch == UINT8_C(0x83) &&
              state.layer_timer == 60 && events.event.command == 0x12,
          "Aerial layer 7 writes latch then exact timer/cue");

    input.target_layer = 6;
    native_arcade_later_layer_event_buffer_init(&events, 0, 4);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "Aerial layer 6 repeat succeeds without event capacity");
    CHECK(state.layer_timer == 60 && result.emitted == 0,
          "Aerial layer 6 repeat does not rewrite timer or emit");

    input.target_layer = UINT8_MAX;
    input.source_player_state = 7;
    native_arcade_later_layer_event_buffer_init(&events, 0, 4);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "Aerial TOTAL_FAILURE/state-7 entry succeeds");
    CHECK(result.emitted == 0 && result.script_transitioned == 0 &&
              result.aerial_activated == 0,
          "TOTAL_FAILURE has no direct layer effect");
}

static void test_all_rng_seeds_and_activation_tables(void)
{
    static const int16_t base_timers[24] = {
        0, 40, 80, 120, 160, 200, 40, 80, 0, 160, 120, 200,
        20, 60, 100, 140, 180, 220, 60, 100, 20, 180, 140, 220,
    };
    static const int16_t variant_timers[4][12] = {
        {60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60},
        {60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60},
        {20, 20, 100, 100, 40, 40, 60, 60, 100, 100, 80, 80},
        {20, 40, 60, 40, 60, 80, 60, 80, 20, 80, 20, 40},
    };
    NativeArcadeLaterLayerState base;
    NativeArcadeLaterLayerState state;
    NativeArcadeLaterLayerEventBuffer events;
    NativeArcadeLaterLayerInput input =
        input_for(NATIVE_ARCADE_LATER_RACE_AERIAL, UINT8_MAX);
    NativeArcadeLaterLayerResult result;
    NativeArcadeLaterLayerPlan plan;
    uint32_t seed;
    size_t index;

    setup_aerial(&base);
    base.grid.retained_height = INT16_C(0x1234);
    base.grid.retained_corner_cache[0] = UINT32_C(0xdeadbeef);
    CHECK(native_arcade_later_layer_state_reseal(&base),
          "RNG base reseals");
    input.players[0].active = 1;
    input.players[0].live_layer = 4;

    for (seed = 0; seed <= UINT16_MAX; ++seed) {
        uint16_t expected = expected_rng_three((uint16_t)seed);
        state = base;
        state.rng = (uint16_t)seed;
        CHECK(native_arcade_later_layer_state_reseal(&state),
              "RNG seed state reseals");
        native_arcade_later_layer_event_buffer_init(&events, 0, 0);
        memset(&result, 0, sizeof(result));
        native_arcade_later_layer_plan_init(&plan);
        if (!native_arcade_later_layer_prepare(
                &plan, &state, &events, &input, &result) ||
            !native_arcade_later_layer_commit(
                &plan, &state, &events, &result) ||
            state.rng != expected || state.aerial_variant != (expected & 3) ||
            state.aerial_active != 1 || result.rng_advanced != 1 ||
            result.aerial_activated != 1) {
            fprintf(stderr, "FAIL: exhaustive RNG seed %u\n", seed);
            ++failures;
            break;
        }
    }
    CHECK(seed == UINT32_C(65536),
          "all 65,536 RNG seeds match exact three-step recurrence");

    state = base;
    state.rng = UINT16_C(0x1234);
    CHECK(native_arcade_later_layer_state_reseal(&state),
          "activation-table source reseals");
    native_arcade_later_layer_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "activation-table transaction succeeds");
    for (index = 0; index < 36; ++index) {
        int16_t timer = index < 24
                            ? base_timers[index]
                            : variant_timers[state.aerial_variant][index - 24];
        CHECK(state.records[index].index == index &&
                  state.records[index].timer == timer,
              "activation writes exact record index/timer table");
        CHECK(state.records[index].height ==
                  (index < 12 ? INT16_C(0x3fac) : INT16_C(0x3f98)),
              "activation writes exact height table");
    }
    CHECK(state.records[0].cell_x == 0x45 &&
              state.records[23].cell_x == 0x47 &&
              state.records[24].cell_x == 0x4c &&
              state.records[35].cell_x == 0x4e &&
              state.records[0].cell_y == 0x37 &&
              state.records[35].cell_y == 0x4d,
          "activation writes exact canonical cell tables");
    CHECK(state.grid.x_q3 == 0x270 && state.grid.y_q3 == 0x268 &&
              state.grid.cell_x == 0x4e && state.grid.cell_y == 0x4d &&
              state.grid.remainder_x == 0 &&
              state.grid.remainder_y == 0 && state.grid.x_before_y == 1 &&
              state.grid.retained_height == INT16_C(0x1234) &&
              state.grid.retained_corner_cache[0] == UINT32_C(0xdeadbeef),
          "activation leaves exact final grid scratch and retained fields");

    {
        NativeArcadeLaterLayerState before = state;
        uint16_t rng_before = state.rng;
        native_arcade_later_layer_event_buffer_init(&events, 0, 0);
        memset(&result, 0, sizeof(result));
        CHECK(transact(&state, &events, &input, &result),
              "matching active Aerial Boolean succeeds");
        CHECK(state.rng == rng_before &&
                  memcmp(&state, &before, sizeof(state)) == 0 &&
                  result.rng_advanced == 0,
              "matching active Boolean is exact no-op without RNG advance");
    }

    {
        NativeArcadeLaterLayerState state4 = base;
        NativeArcadeLaterLayerState state7 = base;
        NativeArcadeLaterLayerEventBuffer events4;
        NativeArcadeLaterLayerEventBuffer events7;
        NativeArcadeLaterLayerResult result4 = {0};
        NativeArcadeLaterLayerResult result7 = {0};
        state4.rng = UINT16_C(0x55aa);
        state7.rng = UINT16_C(0x55aa);
        CHECK(native_arcade_later_layer_state_reseal(&state4) &&
                  native_arcade_later_layer_state_reseal(&state7),
              "state-4/state-7 witnesses reseal");
        native_arcade_later_layer_event_buffer_init(&events4, 0, 0);
        native_arcade_later_layer_event_buffer_init(&events7, 0, 0);
        input.source_player_state = 4;
        CHECK(transact(&state4, &events4, &input, &result4),
              "state-4 activation succeeds");
        input.source_player_state = 7;
        CHECK(transact(&state7, &events7, &input, &result7),
              "state-7 activation succeeds");
        CHECK(memcmp(&state4, &state7, sizeof(state4)) == 0 &&
                  memcmp(&events4, &events7, sizeof(events4)) == 0 &&
                  memcmp(&result4, &result7, sizeof(result4)) == 0,
              "source state 4/7 produce identical shared layer effects");
    }
}

static void test_first_last_player_and_teardown(void)
{
    NativeArcadeLaterLayerState state;
    NativeArcadeLaterLayerEventBuffer events;
    NativeArcadeLaterLayerInput input =
        input_for(NATIVE_ARCADE_LATER_RACE_AERIAL, UINT8_MAX);
    NativeArcadeLaterLayerResult result = {0};
    NativeArcadeLaterLayerGridScratch grid_before;
    uint16_t rng_before;
    uint8_t variant_before;
    size_t index;

    setup_aerial(&state);
    input.players[0].active = 1;
    input.players[0].live_layer = 4;
    native_arcade_later_layer_event_buffer_init(&events, 0, 0);
    CHECK(transact(&state, &events, &input, &result),
          "first qualifying player activates shared pool");
    CHECK(state.aerial_active == 1, "first player sets shared active flag");

    input.players[0].active = 0;
    input.players[0].live_layer = 0;
    input.players[1].active = 1;
    input.players[1].live_layer = 5;
    native_arcade_later_layer_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "second qualifying player retains shared pool");
    CHECK(state.aerial_active == 1 && result.aerial_torn_down == 0,
          "pool persists until last qualifying player leaves");

    state.records[0].timer = -1;
    state.records[3].timer = -1;
    state.records[8].timer = -1;
    state.records[0].retained_1 = UINT8_C(0xa5);
    state.records[0].retained_tail[0] = UINT8_C(0x5a);
    state.registry[0] = 5;
    state.registry[1] = 6;
    state.registry[2] = 7;
    state.registry[3] = UINT8_MAX;
    state.descriptors[5].kind = UINT8_C(0x29);
    state.descriptors[5].record_index = 0;
    state.descriptors[6].kind = UINT8_C(0x29);
    state.descriptors[6].record_index = 0;
    state.descriptors[7].kind = UINT8_C(0x29);
    state.descriptors[7].record_index = 3;
    CHECK(native_arcade_later_layer_state_reseal(&state),
          "teardown registry state reseals");
    grid_before = state.grid;
    rng_before = state.rng;
    variant_before = state.aerial_variant;
    input.players[1].active = 0;
    input.players[1].live_layer = 0;
    native_arcade_later_layer_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, &events, &input, &result),
          "last player teardown succeeds");
    CHECK(state.aerial_active == 0 && result.aerial_torn_down == 1,
          "last player clears shared active flag");
    for (index = 0; index < 36; ++index) {
        CHECK(state.records[index].timer == 0 &&
                  state.records[index].cell_x == 0 &&
                  state.records[index].cell_y == 0 &&
                  state.records[index].height == 0,
              "teardown clears every mutable record field");
        CHECK(state.records[index].index == index,
              "teardown retains every record index");
    }
    CHECK(state.records[0].retained_1 == UINT8_C(0xa5) &&
              state.records[0].retained_tail[0] == UINT8_C(0x5a),
          "teardown retains +1 and +8..+15 record bytes");
    CHECK(state.registry[0] == 6 && state.registry[1] == UINT8_MAX &&
              state.descriptors[5].kind == 0 &&
              state.descriptors[6].kind == UINT8_C(0x29) &&
              state.descriptors[7].kind == 0,
          "teardown removes first matching descriptors and shifts registry");
    CHECK(state.rng == rng_before && state.aerial_variant == variant_before &&
              memcmp(&state.grid, &grid_before, sizeof(grid_before)) == 0,
          "teardown retains RNG, selector and grid scratch");
}

static void test_script_transitions(void)
{
    size_t object_index;
    for (object_index = 0; object_index < 6; ++object_index) {
        NativeArcadeLaterLayerState state;
        NativeArcadeLaterLayerEventBuffer events;
        NativeArcadeLaterLayerInput input =
            input_for(NATIVE_ARCADE_LATER_RACE_AERIAL,
                      (uint8_t)(30 + object_index));
        NativeArcadeLaterLayerResult result = {0};
        NativeArcadeLaterLayerScriptSlot before;
        NativeArcadeLaterLayerScriptSlot *slot;
        setup_aerial(&state);
        slot = &state.scripts[object_index * 3];
        before = *slot;
        native_arcade_later_layer_event_buffer_init(&events, 1, 100);
        CHECK(transact(&state, &events, &input, &result),
              "Aerial canonical script transition succeeds");
        CHECK(events.event.command == object_commands[object_index] &&
                  result.script_transitioned == 1,
              "Aerial object layer emits exact raw command");
        CHECK(slot->state == 2 && slot->counter_1c == 1 &&
                  slot->counter_22 == 0 && slot->counter_23 == 2,
              "Aerial object transition writes exact counters/state");
        if (object_tags[object_index] == 0x0b) {
            CHECK(slot->script_pc == UINT32_C(0x1d772) &&
                      slot->animation_pc_a == UINT32_C(0x21fc2) &&
                      slot->animation_pc_b == UINT32_C(0x21fc2),
                  "tag B leaves exact VM pointers");
        } else {
            CHECK(slot->script_pc == UINT32_C(0x1d7b8) &&
                      slot->animation_pc_a == UINT32_C(0x22052) &&
                      slot->animation_pc_b == UINT32_C(0x22052),
                  "tag D leaves exact VM pointers");
        }
        CHECK(slot->active == before.active && slot->tag == before.tag &&
                  slot->layer == before.layer && slot->pose == before.pose &&
                  memcmp(slot->retained, before.retained,
                         sizeof(slot->retained)) == 0,
              "script transition retains active/tag/layer/pose/opaque bytes");

        native_arcade_later_layer_event_buffer_init(&events, 0, 101);
        memset(&result, 0, sizeof(result));
        CHECK(transact(&state, &events, &input, &result),
              "state-2 script repeat succeeds without capacity");
        CHECK(result.emitted == 0 && result.script_transitioned == 0,
              "state-2 script cannot emit or transition twice");
    }

    {
        NativeArcadeLaterLayerState state;
        NativeArcadeLaterLayerEventBuffer events;
        NativeArcadeLaterLayerInput input =
            input_for(NATIVE_ARCADE_LATER_RACE_AERIAL, 30);
        NativeArcadeLaterLayerResult result = {0};
        NativeArcadeLaterLayerPlan plan;
        setup_aerial(&state);
        state.scripts[1] = state.scripts[0];
        CHECK(native_arcade_later_layer_state_reseal(&state),
              "duplicate script state structurally reseals");
        native_arcade_later_layer_event_buffer_init(&events, 1, 0);
        native_arcade_later_layer_plan_init(&plan);
        CHECK(!native_arcade_later_layer_prepare(
                  &plan, &state, &events, &input, &result),
              "duplicate canonical Aerial layer fails closed");

        setup_aerial(&state);
        state.scripts[0].tag = UINT8_C(0x0d);
        CHECK(native_arcade_later_layer_state_reseal(&state),
              "wrong-tag state structurally reseals");
        CHECK(!native_arcade_later_layer_prepare(
                  &plan, &state, &events, &input, &result),
              "wrong canonical tag fails closed");
    }
}

static void test_snapshot_alias_and_plan_adversaries(void)
{
    NativeArcadeLaterLayerState state;
    NativeArcadeLaterLayerState state_snapshot;
    NativeArcadeLaterLayerEventBuffer events;
    NativeArcadeLaterLayerEventBuffer events_snapshot;
    NativeArcadeLaterLayerInput input =
        input_for(NATIVE_ARCADE_LATER_RACE_SILLY, 5);
    NativeArcadeLaterLayerResult result = {0};
    NativeArcadeLaterLayerResult result_snapshot;
    NativeArcadeLaterLayerPlan plan;
    NativeArcadeLaterLayerPlan plan_snapshot;
    NativeArcadeLaterLayerPlan copied;

    native_arcade_later_layer_state_init(&state);
    native_arcade_later_layer_event_buffer_init(&events, 1, 11);
    native_arcade_later_layer_plan_init(&plan);
    CHECK(native_arcade_later_layer_prepare(
              &plan, &state, &events, &input, &result),
          "adversary base prepare succeeds");
    plan_snapshot = plan;
    CHECK(!native_arcade_later_layer_prepare(
              &plan, &state, &events, &input, &result) &&
              memcmp(&plan, &plan_snapshot, sizeof(plan)) == 0,
          "second prepare cannot replace a pending plan");

    state_snapshot = state;
    events_snapshot = events;
    result_snapshot = result;
    state.cue_latch = UINT8_C(0x80);
    CHECK(native_arcade_later_layer_state_reseal(&state),
          "stale-state mutation reseals");
    CHECK(!native_arcade_later_layer_commit(
              &plan, &state, &events, &result),
          "stale state rejects commit");
    CHECK(memcmp(&plan, &plan_snapshot, sizeof(plan)) == 0 &&
              memcmp(&events, &events_snapshot, sizeof(events)) == 0 &&
              memcmp(&result, &result_snapshot, sizeof(result)) == 0,
          "stale-state rejection leaves plan/other outputs byte-identical");
    state = state_snapshot;

    native_arcade_later_layer_event_buffer_init(&events, 1, 12);
    CHECK(!native_arcade_later_layer_commit(
              &plan, &state, &events, &result),
          "stale event sink rejects commit");
    events = events_snapshot;

    result.emitted = 1;
    CHECK(!native_arcade_later_layer_commit(
              &plan, &state, &events, &result),
          "changed result slot rejects commit");
    result = result_snapshot;

    copied = plan;
    CHECK(!native_arcade_later_layer_commit(
              &copied, &state, &events, &result),
          "byte-copied address-bound plan rejects commit");
    CHECK(native_arcade_later_layer_commit(
              &plan, &state, &events, &result),
          "original plan remains reusable after stale/copy failures");
    CHECK(state.cue_latch == 1 && events.event.command == 0x15,
          "retry publishes exactly one original transition");

    native_arcade_later_layer_state_init(&state);
    native_arcade_later_layer_event_buffer_init(&events, 1, 0);
    memset(&result, 0, sizeof(result));
    native_arcade_later_layer_plan_init(&plan);
    CHECK(native_arcade_later_layer_prepare(
              &plan, &state, &events, &input, &result),
          "tail-tamper prepare succeeds");
    plan_snapshot = plan;
    plan.opaque[sizeof(plan.opaque) - 1] ^= UINT8_C(1);
    CHECK(!native_arcade_later_layer_commit(
              &plan, &state, &events, &result),
          "opaque tail tamper rejects commit");
    CHECK(memcmp(&state, &state_snapshot, sizeof(state)) == 0,
          "opaque tail tamper leaves source state unchanged");
    plan = plan_snapshot;
    CHECK(native_arcade_later_layer_commit(
              &plan, &state, &events, &result),
          "restored exact prepared plan commits");

    native_arcade_later_layer_state_init(&state);
    native_arcade_later_layer_event_buffer_init(&events, 1, 0);
    native_arcade_later_layer_plan_init(&plan);
    CHECK(!native_arcade_later_layer_prepare(
              &plan, &state, &events, &input,
              (NativeArcadeLaterLayerResult *)(void *)&state.records[0]),
          "result alias over source authority rejects prepare");
    CHECK(!native_arcade_later_layer_prepare(
              (NativeArcadeLaterLayerPlan *)(void *)&state,
              &state, &events, &input, &result),
          "plan alias over source authority rejects prepare");

    {
        size_t index;
        native_arcade_later_layer_state_init(&state);
        for (index = 0;
             index < NATIVE_ARCADE_LATER_LAYER_REGISTRY_BYTES; ++index) {
            state.registry[index] = (uint8_t)index;
        }
        CHECK(native_arcade_later_layer_state_reseal(&state) &&
                  native_arcade_later_layer_state_valid(&state),
              "a completely full 31-byte registry remains canonical");
    }

    input.muted = 2;
    CHECK(!native_arcade_later_layer_prepare(
              &plan, &state, &events, &input, &result),
          "malformed input Boolean fails closed");
    input.muted = 0;
    state.aerial_active = 2;
    state.identity = 1;
    CHECK(!native_arcade_later_layer_prepare(
              &plan, &state, &events, &input, &result),
          "malformed state Boolean fails closed");
}

int main(void)
{
    test_no_effect_races();
    test_silly_latches_and_event_failures();
    test_aerial_latches_timer_and_total_failure();
    test_all_rng_seeds_and_activation_tables();
    test_first_last_player_and_teardown();
    test_script_transitions();
    test_snapshot_alias_and_plan_adversaries();
    if (failures != 0) {
        fprintf(stderr, "%d later-layer test(s) failed\n", failures);
        return 1;
    }
    puts("native arcade later-race FUN_13966 core tests passed");
    return 0;
}
