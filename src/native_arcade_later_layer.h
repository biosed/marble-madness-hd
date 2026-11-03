#ifndef MARBLE_NATIVE_ARCADE_LATER_LAYER_H
#define MARBLE_NATIVE_ARCADE_LATER_LAYER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Dormant ROM-free FUN_13966 core for races whose canonical runtime binding
 * has not landed yet.  Raw command bytes are data only: this module neither
 * maps nor plays audio and is deliberately absent from NATIVE_OBJECTS.
 */
enum {
    NATIVE_ARCADE_LATER_RACE_INTERMEDIATE = 2,
    NATIVE_ARCADE_LATER_RACE_AERIAL = 3,
    NATIVE_ARCADE_LATER_RACE_SILLY = 4,
    NATIVE_ARCADE_LATER_RACE_ULTIMATE = 5,
    NATIVE_ARCADE_LATER_LAYER_PLAYER_SLOTS = 2,
    NATIVE_ARCADE_LATER_LAYER_AERIAL_RECORDS = 36,
    NATIVE_ARCADE_LATER_LAYER_REGISTRY_BYTES = 31,
    NATIVE_ARCADE_LATER_LAYER_DESCRIPTOR_COUNT = 255,
    NATIVE_ARCADE_LATER_LAYER_SCRIPT_SLOTS = 25,
    NATIVE_ARCADE_LATER_LAYER_PLAN_BYTES = 4096,
};

typedef struct NativeArcadeLaterLayerPlayer {
    uint8_t active;
    uint8_t live_layer;
    uint8_t reserved[2];
} NativeArcadeLaterLayerPlayer;

/* Semantic bytes of one $401650 + i*0x10 record. */
typedef struct NativeArcadeLaterLayerRecord {
    uint8_t index;
    uint8_t retained_1;
    int16_t timer;
    int8_t cell_x;
    int8_t cell_y;
    int16_t height;
    uint8_t retained_tail[8];
} NativeArcadeLaterLayerRecord;

/* Registry bytes index this source-owned descriptor table. */
typedef struct NativeArcadeLaterLayerDescriptor {
    uint8_t kind;
    uint8_t record_index;
} NativeArcadeLaterLayerDescriptor;

/* Only decoded FUN_13966 fields are named; retained bytes stay authoritative. */
typedef struct NativeArcadeLaterLayerScriptSlot {
    uint8_t active;
    uint8_t state;
    uint8_t layer;
    uint8_t tag;
    uint8_t counter_1c;
    uint8_t counter_22;
    uint8_t counter_23;
    uint8_t reserved;
    uint32_t script_pc;
    uint32_t animation_pc_a;
    uint32_t animation_pc_b;
    uint32_t pose;
    uint8_t retained[8];
} NativeArcadeLaterLayerScriptSlot;

typedef struct NativeArcadeLaterLayerGridScratch {
    int16_t x_q3;
    int16_t y_q3;
    int16_t retained_height;
    int16_t cell_x;
    int16_t cell_y;
    int16_t remainder_x;
    int16_t remainder_y;
    uint16_t x_before_y;
    uint32_t retained_corner_cache[4];
} NativeArcadeLaterLayerGridScratch;

typedef struct NativeArcadeLaterLayerState {
    uint64_t identity;
    uint16_t rng;
    uint16_t layer_timer;
    uint8_t cue_latch;
    uint8_t aerial_active;
    uint8_t aerial_variant;
    uint8_t reserved;
    NativeArcadeLaterLayerRecord
        records[NATIVE_ARCADE_LATER_LAYER_AERIAL_RECORDS];
    uint8_t registry[NATIVE_ARCADE_LATER_LAYER_REGISTRY_BYTES];
    NativeArcadeLaterLayerDescriptor
        descriptors[NATIVE_ARCADE_LATER_LAYER_DESCRIPTOR_COUNT];
    NativeArcadeLaterLayerScriptSlot
        scripts[NATIVE_ARCADE_LATER_LAYER_SCRIPT_SLOTS];
    NativeArcadeLaterLayerGridScratch grid;
} NativeArcadeLaterLayerState;

typedef struct NativeArcadeLaterLayerInput {
    uint8_t race;
    uint8_t target_layer;
    uint8_t muted;
    uint8_t player_count;
    uint8_t source_player_state;
    uint8_t reserved[3];
    NativeArcadeLaterLayerPlayer
        players[NATIVE_ARCADE_LATER_LAYER_PLAYER_SLOTS];
} NativeArcadeLaterLayerInput;

typedef struct NativeArcadeLaterLayerRawEvent {
    uint64_t sequence;
    uint8_t command;
    uint8_t reserved[7];
} NativeArcadeLaterLayerRawEvent;

/* A one-call scratch sink.  Capacity is exactly zero or one. */
typedef struct NativeArcadeLaterLayerEventBuffer {
    uint64_t identity;
    uint64_t last_sequence;
    uint8_t capacity;
    uint8_t count;
    uint8_t reserved[6];
    NativeArcadeLaterLayerRawEvent event;
} NativeArcadeLaterLayerEventBuffer;

typedef struct NativeArcadeLaterLayerResult {
    uint64_t event_sequence;
    uint8_t emitted;
    uint8_t raw_command;
    uint8_t rng_advanced;
    uint8_t aerial_activated;
    uint8_t aerial_torn_down;
    uint8_t script_transitioned;
    uint8_t race;
    uint8_t target_layer;
} NativeArcadeLaterLayerResult;

/* Address-bound opaque storage.  A byte copy is not a valid plan. */
typedef union NativeArcadeLaterLayerPlan {
    max_align_t alignment;
    unsigned char opaque[NATIVE_ARCADE_LATER_LAYER_PLAN_BYTES];
} NativeArcadeLaterLayerPlan;

void native_arcade_later_layer_state_init(
    NativeArcadeLaterLayerState *state);
bool native_arcade_later_layer_state_reseal(
    NativeArcadeLaterLayerState *state);
bool native_arcade_later_layer_state_valid(
    const NativeArcadeLaterLayerState *state);

void native_arcade_later_layer_event_buffer_init(
    NativeArcadeLaterLayerEventBuffer *events,
    uint8_t capacity,
    uint64_t last_sequence);
bool native_arcade_later_layer_event_buffer_valid(
    const NativeArcadeLaterLayerEventBuffer *events);

void native_arcade_later_layer_plan_init(NativeArcadeLaterLayerPlan *plan);

/*
 * Prepare writes only plan scratch.  State, event buffer and result are
 * certified exact storage slots and remain byte-identical on every failure.
 */
bool native_arcade_later_layer_prepare(
    NativeArcadeLaterLayerPlan *plan,
    const NativeArcadeLaterLayerState *state,
    const NativeArcadeLaterLayerEventBuffer *events,
    const NativeArcadeLaterLayerInput *input,
    NativeArcadeLaterLayerResult *result);

/*
 * Commit revalidates the exact source snapshots and publishes state, event and
 * result together.  Failure leaves all four objects byte-identical and the
 * prepared plan reusable after the stale source is restored.
 */
bool native_arcade_later_layer_commit(
    NativeArcadeLaterLayerPlan *plan,
    NativeArcadeLaterLayerState *state,
    NativeArcadeLaterLayerEventBuffer *events,
    NativeArcadeLaterLayerResult *result);

#endif
