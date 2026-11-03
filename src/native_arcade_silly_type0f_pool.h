#ifndef MARBLE_NATIVE_ARCADE_SILLY_TYPE0F_POOL_H
#define MARBLE_NATIVE_ARCADE_SILLY_TYPE0F_POOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Dormant ROM-free owner for the ten 0x38-byte records at $4019F8.
 *
 * The numeric type 0x0F is the only proven identity.  This module deliberately
 * does not name a species, interpret raw command bytes, render, or bind to the
 * live game.  It is absent from NATIVE_OBJECTS.
 */
enum {
    NATIVE_ARCADE_SILLY_TYPE0F_SLOTS = 10,
    NATIVE_ARCADE_SILLY_TYPE0F_SOURCES = 5,
    NATIVE_ARCADE_SILLY_TYPE0F_AUX_RECORDS = 3,
    NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY = 31,
    NATIVE_ARCADE_SILLY_TYPE0F_EVENT_CAPACITY = 19,
    NATIVE_ARCADE_SILLY_TYPE0F_PLAN_BYTES = 4096,
    NATIVE_ARCADE_SILLY_RACE = 4,
    NATIVE_ARCADE_SILLY_TYPE0F_KIND = 0x0f,
};

enum {
    NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING = 0,
    NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO = 1,
    NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING = 2,
};

enum {
    NATIVE_ARCADE_SILLY_TYPE0F_ANIM_INTRO = 0x224ca,
    NATIVE_ARCADE_SILLY_TYPE0F_ANIM_MOVING = 0x224d6,
    NATIVE_ARCADE_SILLY_TYPE0F_ANIM_TERRAIN = 0x224e2,
    NATIVE_ARCADE_SILLY_TYPE0F_ANIM_HIT = 0x22546,
};

enum {
    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_0 = 0x54,
    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_1 = 0x55,
    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_2 = 0x56,
    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_3 = 0x57,
    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_4 = 0x58,
    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_TERRAIN = 0x59,
    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_PLAYER_HIT = 0x3e,
};

typedef struct NativeArcadeSillyType0fAux {
    uint16_t leading;
    uint8_t retained[4];
} NativeArcadeSillyType0fAux;

/* Semantic layout of one $4019F8 + slot*0x38 record. */
typedef struct NativeArcadeSillyType0fRecord {
    int32_t retained_velocity_x; /* +00 */
    int32_t velocity_y;          /* +04 */
    int32_t retained_velocity_z; /* +08 */
    int32_t x;                   /* +0C */
    int32_t y;                   /* +10 */
    int32_t z;                   /* +14 */
    uint8_t active;              /* +18: exact 0 or 1 */
    uint8_t index;               /* +19: immutable slot id */
    uint8_t state;               /* +1A */
    uint8_t dwell;               /* +1B */
    uint32_t animation_cursor;   /* +1C */
    uint32_t packed_screen;      /* +20 */
    uint8_t animation_tick;      /* +24 */
    uint8_t animation_divisor;   /* +25 */
    NativeArcadeSillyType0fAux
        aux[NATIVE_ARCADE_SILLY_TYPE0F_AUX_RECORDS]; /* +26/+2C/+32 */
} NativeArcadeSillyType0fRecord;

typedef struct NativeArcadeSillyType0fState {
    uint64_t identity;
    uint16_t rng;
    uint8_t registry[NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY];
    uint8_t reserved[7];
    NativeArcadeSillyType0fRecord
        records[NATIVE_ARCADE_SILLY_TYPE0F_SLOTS];
} NativeArcadeSillyType0fState;

typedef struct NativeArcadeSillyType0fPlayer {
    int32_t x;
    int32_t y;
    uint8_t index;
    uint8_t state;
    uint8_t counter_57;
    uint8_t reserved;
} NativeArcadeSillyType0fPlayer;

typedef enum NativeArcadeSillyType0fEventKind {
    NATIVE_ARCADE_SILLY_TYPE0F_EVENT_SPAWN = 0,
    NATIVE_ARCADE_SILLY_TYPE0F_EVENT_TERRAIN,
    NATIVE_ARCADE_SILLY_TYPE0F_EVENT_PLAYER_HIT,
} NativeArcadeSillyType0fEventKind;

typedef struct NativeArcadeSillyType0fRawEvent {
    uint64_t sequence;
    uint8_t command;
    uint8_t kind;
    uint8_t slot;
    uint8_t source;
    uint8_t reserved[4];
} NativeArcadeSillyType0fRawEvent;

typedef struct NativeArcadeSillyType0fEventBuffer {
    uint64_t identity;
    uint64_t last_sequence;
    uint8_t capacity;
    uint8_t count;
    uint8_t reserved[6];
    NativeArcadeSillyType0fRawEvent
        items[NATIVE_ARCADE_SILLY_TYPE0F_EVENT_CAPACITY];
} NativeArcadeSillyType0fEventBuffer;

typedef enum NativeArcadeSillyType0fOperation {
    NATIVE_ARCADE_SILLY_TYPE0F_COLLIDE_PLAYER = 0,
    NATIVE_ARCADE_SILLY_TYPE0F_STEP_BODY = 1,
} NativeArcadeSillyType0fOperation;

typedef bool (*NativeArcadeSillyType0fTerrainSampler)(
    void *context,
    uint8_t slot,
    int32_t x,
    int32_t y,
    int32_t *height);

typedef bool (*NativeArcadeSillyType0fAuxProjector)(
    void *context,
    uint8_t slot,
    const NativeArcadeSillyType0fRecord *record,
    NativeArcadeSillyType0fAux
        output[NATIVE_ARCADE_SILLY_TYPE0F_AUX_RECORDS]);

typedef struct NativeArcadeSillyType0fInput {
    uint8_t race;
    uint8_t operation;
    uint8_t player_count;
    uint8_t player_slot;
    uint8_t spawn_gate;
    uint8_t reserved_0[3];
    uint32_t body_counter;
    int16_t camera_height;
    uint16_t reserved_1;
    NativeArcadeSillyType0fTerrainSampler terrain_sampler;
    void *terrain_context;
    NativeArcadeSillyType0fAuxProjector aux_projector;
    void *aux_context;
} NativeArcadeSillyType0fInput;

typedef struct NativeArcadeSillyType0fResult {
    uint8_t operation;
    uint8_t spawned;
    uint8_t impacts;
    uint8_t hits;
    uint8_t despawned;
    uint8_t rng_advanced;
    uint8_t events_appended;
    uint8_t reserved;
} NativeArcadeSillyType0fResult;

typedef union NativeArcadeSillyType0fPlan {
    max_align_t alignment;
    unsigned char opaque[NATIVE_ARCADE_SILLY_TYPE0F_PLAN_BYTES];
} NativeArcadeSillyType0fPlan;

typedef struct NativeArcadeSillyType0fSource {
    uint8_t cell_x;
    uint8_t cell_y;
    uint8_t raw_command;
} NativeArcadeSillyType0fSource;

extern const NativeArcadeSillyType0fSource
    native_arcade_silly_type0f_sources[NATIVE_ARCADE_SILLY_TYPE0F_SOURCES];
extern const uint8_t native_arcade_silly_type0f_source_rom_bytes[30];
extern const uint8_t native_arcade_silly_type0f_pointer_rom_bytes[40];
extern const uint8_t native_arcade_silly_type0f_animation_rom_bytes[144];

void native_arcade_silly_type0f_state_init(
    NativeArcadeSillyType0fState *state,
    uint16_t rng);
bool native_arcade_silly_type0f_state_reseal(
    NativeArcadeSillyType0fState *state);
bool native_arcade_silly_type0f_state_valid(
    const NativeArcadeSillyType0fState *state);

void native_arcade_silly_type0f_event_buffer_init(
    NativeArcadeSillyType0fEventBuffer *events,
    uint8_t capacity,
    uint64_t last_sequence);
bool native_arcade_silly_type0f_event_buffer_valid(
    const NativeArcadeSillyType0fEventBuffer *events);

void native_arcade_silly_type0f_plan_init(
    NativeArcadeSillyType0fPlan *plan);

/*
 * Prepare invokes injected terrain/projection callbacks only on local copies.
 * Callbacks must not mutate any certified source/output storage indirectly.
 */
bool native_arcade_silly_type0f_prepare(
    NativeArcadeSillyType0fPlan *plan,
    const NativeArcadeSillyType0fState *state,
    const NativeArcadeSillyType0fPlayer *players,
    const NativeArcadeSillyType0fEventBuffer *events,
    const NativeArcadeSillyType0fInput *input,
    NativeArcadeSillyType0fResult *result);

/* Commit revalidates exact source snapshots and publishes atomically. */
bool native_arcade_silly_type0f_commit(
    NativeArcadeSillyType0fPlan *plan,
    NativeArcadeSillyType0fState *state,
    NativeArcadeSillyType0fPlayer *players,
    NativeArcadeSillyType0fEventBuffer *events,
    NativeArcadeSillyType0fResult *result);

#endif
