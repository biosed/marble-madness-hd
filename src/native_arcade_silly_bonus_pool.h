#ifndef MARBLE_NATIVE_ARCADE_SILLY_BONUS_POOL_H
#define MARBLE_NATIVE_ARCADE_SILLY_BONUS_POOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Dormant, ROM-free owner for the nine $401890 + i*0x28 records used only by
 * numeric race 4.  Numeric record types and raw command bytes are preserved
 * as data; this module assigns no species or audio meaning, renders nothing,
 * and is deliberately absent from NATIVE_OBJECTS.
 *
 * Source authority: Atari main68k SHA-256
 * 847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684.
 */
#define NATIVE_ARCADE_SILLY_BONUS_MAIN68K_SHA256 \
    "847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684"
#define NATIVE_ARCADE_SILLY_BONUS_MASK_DIRECTION_SHA256 \
    "0833040aa73160fd599968061b7e8043e4eff73c6f65ce58e5698aea1860077e"
#define NATIVE_ARCADE_SILLY_BONUS_ANIMATION_SHA256 \
    "f1bec96323cd4891d73b798d8ceb8940a9c68843cac167e2261fa658e13cbe1a"
#define NATIVE_ARCADE_SILLY_BONUS_SCORE_TABLE_SHA256 \
    "20cbcd2df526fa56b383923d1b4e670fc6c244209459f3af1448d5c4ed0253b6"
#define NATIVE_ARCADE_SILLY_BONUS_BOUNDED_RNG_SHA256 \
    "29f9d02bf60a6d23417b71d35af9a3384dd603484b0ab0e7b44f08aa6e8a59ac"

#define NATIVE_ARCADE_SILLY_BONUS_INIT_SHA256 \
    "8cb4e78e3d9fd7d85c23219897af817f735f33a8a1d37c29577b29b097b28e75"
#define NATIVE_ARCADE_SILLY_BONUS_CLEANUP_SHA256 \
    "d8b1d448484fe0f7ada1d66fafa90bb5bd180b9a421cfcab8ffc855504f4a8cd"
#define NATIVE_ARCADE_SILLY_BONUS_BODY_SHA256 \
    "3c567be0b13ca6dafc24b230604be4a44eb8f4e463f062abb8f9a2ba40749770"
#define NATIVE_ARCADE_SILLY_BONUS_COLLISION_SHA256 \
    "36aee5edf07cf35b76deae4327dc63101c3519ae185e4b8851582abc09b112e9"
#define NATIVE_ARCADE_SILLY_BONUS_GRID_COLLISION_SHA256 \
    "a92f898a1df8df9acdedbb036bef19ff5384827eab25be978ac14c9f23412afe"
#define NATIVE_ARCADE_SILLY_BONUS_DISPATCH_SHA256 \
    "241ee0cbdcf0c532a14d384a32c2da3775bf8afd5f9af4b1439385ae51c5ebe3"
#define NATIVE_ARCADE_SILLY_BONUS_ANIM_SELECT_SHA256 \
    "8be91f76b6a3a1b4e8aa580a47ea07f9f438c605ae28ad9dc48677dfdb070f11"
#define NATIVE_ARCADE_SILLY_BONUS_RANDOM_PLAN_SHA256 \
    "fce952e109fdb9279d0f189c08a2d85f003a09449ca297bded61c504107c7494"
#define NATIVE_ARCADE_SILLY_BONUS_TARGET_PLAN_SHA256 \
    "88378113306b7a47635747853c89b5896f2531ca5937dc2c21006b4470f132af"
#define NATIVE_ARCADE_SILLY_BONUS_AVOIDANCE_SHA256 \
    "f4549f35b53a9748e04895a64f9e86970f6737e2d233917313f6400d401e4f1a"
#define NATIVE_ARCADE_SILLY_BONUS_VECTOR_SHA256 \
    "a164c5c8d667093fd1c7892a5a98a6fa9978cd5b7da5f2419d0079365b52c4d3"
#define NATIVE_ARCADE_SILLY_BONUS_PROJECTION_SHA256 \
    "826d55f9712239a392ca972fc20e61025cc2104f8d1c1d95a56d061403e2043a"

enum {
    NATIVE_ARCADE_SILLY_BONUS_RACE = 4,
    NATIVE_ARCADE_SILLY_BONUS_RECORDS = 9,
    NATIVE_ARCADE_SILLY_BONUS_RECORD_BYTES = 0x28,
    NATIVE_ARCADE_SILLY_BONUS_REGISTRY_CAPACITY = 31,
    NATIVE_ARCADE_SILLY_BONUS_PLAYER_SLOTS = 2,
    NATIVE_ARCADE_SILLY_BONUS_EFFECT_CAPACITY = 36,
    NATIVE_ARCADE_SILLY_BONUS_PLAN_BYTES = 8192,

    NATIVE_ARCADE_SILLY_BONUS_RAM_FIRST = 0x401890,
    NATIVE_ARCADE_SILLY_BONUS_RAM_LAST = 0x4019f8,
    NATIVE_ARCADE_SILLY_BONUS_MASK_DIRECTION_FIRST = 0x24496,
    NATIVE_ARCADE_SILLY_BONUS_MASK_DIRECTION_LAST = 0x244f6,
    NATIVE_ARCADE_SILLY_BONUS_ANIMATION_BYTES = 360,
    NATIVE_ARCADE_SILLY_BONUS_SCORE_TABLE_FIRST = 0x23cd4,
    NATIVE_ARCADE_SILLY_BONUS_SCORE_TABLE_LAST = 0x23cf6,

    NATIVE_ARCADE_SILLY_BONUS_BOUNDED_RNG_FIRST = 0x13a98,
    NATIVE_ARCADE_SILLY_BONUS_BOUNDED_RNG_LAST = 0x13ade,

    NATIVE_ARCADE_SILLY_BONUS_INIT_FIRST = 0x18ffa,
    NATIVE_ARCADE_SILLY_BONUS_INIT_LAST = 0x190ee,
    NATIVE_ARCADE_SILLY_BONUS_CLEANUP_FIRST = 0x190ee,
    NATIVE_ARCADE_SILLY_BONUS_CLEANUP_LAST = 0x1912c,
    NATIVE_ARCADE_SILLY_BONUS_BODY_FIRST = 0x1912c,
    NATIVE_ARCADE_SILLY_BONUS_BODY_LAST = 0x1924e,
    NATIVE_ARCADE_SILLY_BONUS_COLLISION_FIRST = 0x1924e,
    NATIVE_ARCADE_SILLY_BONUS_COLLISION_LAST = 0x1937c,
    NATIVE_ARCADE_SILLY_BONUS_GRID_COLLISION_FIRST = 0x1937c,
    NATIVE_ARCADE_SILLY_BONUS_GRID_COLLISION_LAST = 0x194ba,
    NATIVE_ARCADE_SILLY_BONUS_DISPATCH_FIRST = 0x194ba,
    NATIVE_ARCADE_SILLY_BONUS_DISPATCH_LAST = 0x1953e,
    NATIVE_ARCADE_SILLY_BONUS_ANIM_SELECT_FIRST = 0x1953e,
    NATIVE_ARCADE_SILLY_BONUS_ANIM_SELECT_LAST = 0x1960e,
    NATIVE_ARCADE_SILLY_BONUS_RANDOM_PLAN_FIRST = 0x1960e,
    NATIVE_ARCADE_SILLY_BONUS_RANDOM_PLAN_LAST = 0x1973c,
    NATIVE_ARCADE_SILLY_BONUS_TARGET_PLAN_FIRST = 0x1973c,
    NATIVE_ARCADE_SILLY_BONUS_TARGET_PLAN_LAST = 0x198bc,
    NATIVE_ARCADE_SILLY_BONUS_AVOIDANCE_FIRST = 0x198bc,
    NATIVE_ARCADE_SILLY_BONUS_AVOIDANCE_LAST = 0x19976,
    NATIVE_ARCADE_SILLY_BONUS_VECTOR_FIRST = 0x19976,
    NATIVE_ARCADE_SILLY_BONUS_VECTOR_LAST = 0x199d6,
    NATIVE_ARCADE_SILLY_BONUS_PROJECTION_FIRST = 0x199d6,
    NATIVE_ARCADE_SILLY_BONUS_PROJECTION_LAST = 0x19a40,
};

/* Semantic object representation of one exact 0x28-byte arcade record. */
typedef struct NativeArcadeSillyBonusRecord {
    int32_t velocity_x;          /* +$00 */
    int32_t velocity_y;          /* +$04 */
    int32_t retained_velocity_z; /* +$08; init clears, cleanup retains */
    int32_t x;                   /* +$0C, 16.16 */
    int32_t y;                   /* +$10, 16.16 */
    int32_t z;                   /* +$14, 16.16 */
    uint8_t active;              /* +$18 */
    uint8_t slot;                /* +$19, immutable 0..8 */
    uint8_t state;               /* +$1A, numeric 0/1/2 */
    uint8_t four_step_counter;   /* +$1B */
    uint32_t animation_cursor;   /* +$1C, canonical numeric ROM address */
    uint32_t packed_screen;      /* +$20 */
    uint8_t animation_tick;      /* +$24, retained on re-entry */
    uint8_t type;                /* +$25, numeric 7/8/9 */
    uint8_t direction;           /* +$26, 0..16, retained on re-entry */
    uint8_t retained_27;         /* +$27 */
} NativeArcadeSillyBonusRecord;

typedef struct NativeArcadeSillyBonusPool {
    uint64_t identity;
    uint16_t rng;
    uint8_t reserved[6];
    NativeArcadeSillyBonusRecord
        records[NATIVE_ARCADE_SILLY_BONUS_RECORDS];
} NativeArcadeSillyBonusPool;

/* Semantic form of one ordered shared render-registry descriptor. */
typedef struct NativeArcadeSillyBonusRegistryEntry {
    uint8_t type;
    uint8_t slot;
} NativeArcadeSillyBonusRegistryEntry;

typedef struct NativeArcadeSillyBonusRegistry {
    uint64_t identity;
    uint8_t count;
    uint8_t reserved[7];
    NativeArcadeSillyBonusRegistryEntry
        entries[NATIVE_ARCADE_SILLY_BONUS_REGISTRY_CAPACITY];
} NativeArcadeSillyBonusRegistry;

typedef struct NativeArcadeSillyBonusPlayer {
    int32_t x;
    int32_t y;
    int32_t z;
    uint32_t score;
    uint16_t timer_seconds;
    uint8_t active;
    uint8_t layer;
    uint8_t score_dirty;
    uint8_t popup_code;
    uint8_t reserved[2];
} NativeArcadeSillyBonusPlayer;

typedef struct NativeArcadeSillyBonusPlayers {
    uint64_t identity;
    uint8_t count;
    uint8_t reserved[7];
    NativeArcadeSillyBonusPlayer
        items[NATIVE_ARCADE_SILLY_BONUS_PLAYER_SLOTS];
} NativeArcadeSillyBonusPlayers;

typedef enum NativeArcadeSillyBonusEffectType {
    /* value is zero; raw_command is the uninterpreted sound-CPU byte. */
    NATIVE_ARCADE_SILLY_BONUS_EFFECT_RAW_COMMAND = 0,
    /* Logical writes/calls, ordered after the raw command. */
    NATIVE_ARCADE_SILLY_BONUS_EFFECT_TIME_ADD = 1,
    NATIVE_ARCADE_SILLY_BONUS_EFFECT_POPUP = 2,
    NATIVE_ARCADE_SILLY_BONUS_EFFECT_SCORE_ADD = 3,
} NativeArcadeSillyBonusEffectType;

typedef struct NativeArcadeSillyBonusEffect {
    uint64_t sequence;
    uint32_t value;
    uint8_t effect_type;
    uint8_t player;
    uint8_t slot;
    uint8_t record_type;
    uint8_t raw_command;
    uint8_t reserved[7];
} NativeArcadeSillyBonusEffect;

typedef struct NativeArcadeSillyBonusEffects {
    uint64_t identity;
    uint64_t last_sequence;
    uint8_t capacity;
    uint8_t count;
    uint8_t reserved[6];
    NativeArcadeSillyBonusEffect
        items[NATIVE_ARCADE_SILLY_BONUS_EFFECT_CAPACITY];
} NativeArcadeSillyBonusEffects;

typedef enum NativeArcadeSillyBonusAction {
    /* Signed old/new camera-band crossing; enter [0x1D,0x38], leave it. */
    NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND = 0,
    /* FUN_1912C once, after both players' collision passes. */
    NATIVE_ARCADE_SILLY_BONUS_ACTION_BODY = 1,
    /* FUN_1924E for exactly player_index; callers use ascending players. */
    NATIVE_ARCADE_SILLY_BONUS_ACTION_COLLIDE_PLAYER = 2,
} NativeArcadeSillyBonusAction;

typedef struct NativeArcadeSillyBonusRequest {
    int16_t old_band;
    int16_t new_band;
    int16_t render_origin;
    uint8_t action;
    uint8_t race;
    uint8_t player_index;
    uint8_t reserved[5];
} NativeArcadeSillyBonusRequest;

typedef struct NativeArcadeSillyBonusResult {
    uint64_t first_effect_sequence;
    uint8_t action;
    uint8_t entered;
    uint8_t cleaned;
    uint8_t body_ran;
    uint8_t player_index;
    uint8_t hit_count;
    uint8_t effect_count;
    uint8_t reserved;
} NativeArcadeSillyBonusResult;

/* Address-bound opaque storage. A byte copy is never a valid prepared plan. */
typedef union NativeArcadeSillyBonusPlan {
    max_align_t alignment;
    unsigned char opaque[NATIVE_ARCADE_SILLY_BONUS_PLAN_BYTES];
} NativeArcadeSillyBonusPlan;

void native_arcade_silly_bonus_pool_init(
    NativeArcadeSillyBonusPool *pool, uint16_t rng_seed);

/* Exact 16-bit state and bounded result of the shared $13A98 routine. */
uint16_t native_arcade_silly_bonus_bounded_rng(
    uint16_t *rng_state, uint16_t bound);

bool native_arcade_silly_bonus_pool_reseal(
    NativeArcadeSillyBonusPool *pool);
bool native_arcade_silly_bonus_pool_valid(
    const NativeArcadeSillyBonusPool *pool);

void native_arcade_silly_bonus_registry_init(
    NativeArcadeSillyBonusRegistry *registry);
bool native_arcade_silly_bonus_registry_reseal(
    NativeArcadeSillyBonusRegistry *registry);
bool native_arcade_silly_bonus_registry_valid(
    const NativeArcadeSillyBonusRegistry *registry);

void native_arcade_silly_bonus_players_init(
    NativeArcadeSillyBonusPlayers *players, uint8_t player_count);
bool native_arcade_silly_bonus_players_reseal(
    NativeArcadeSillyBonusPlayers *players);
bool native_arcade_silly_bonus_players_valid(
    const NativeArcadeSillyBonusPlayers *players);

void native_arcade_silly_bonus_effects_init(
    NativeArcadeSillyBonusEffects *effects, uint8_t capacity,
    uint64_t last_sequence);
bool native_arcade_silly_bonus_effects_reseal(
    NativeArcadeSillyBonusEffects *effects);
bool native_arcade_silly_bonus_effects_valid(
    const NativeArcadeSillyBonusEffects *effects);

void native_arcade_silly_bonus_plan_init(
    NativeArcadeSillyBonusPlan *plan);

/*
 * Prepare changes only opaque plan scratch. Pool, shared registry, players,
 * effects and result are exact certified slots and stay byte-identical on
 * every failure.
 */
bool native_arcade_silly_bonus_prepare(
    NativeArcadeSillyBonusPlan *plan,
    const NativeArcadeSillyBonusPool *pool,
    const NativeArcadeSillyBonusRegistry *registry,
    const NativeArcadeSillyBonusPlayers *players,
    const NativeArcadeSillyBonusEffects *effects,
    const NativeArcadeSillyBonusRequest *request,
    NativeArcadeSillyBonusResult *result);

/*
 * Commit revalidates the exact snapshots and atomically publishes all five
 * destinations. Failure changes none of them; a stale source may be restored
 * and the same prepared plan retried.
 */
bool native_arcade_silly_bonus_commit(
    NativeArcadeSillyBonusPlan *plan,
    NativeArcadeSillyBonusPool *pool,
    NativeArcadeSillyBonusRegistry *registry,
    NativeArcadeSillyBonusPlayers *players,
    NativeArcadeSillyBonusEffects *effects,
    NativeArcadeSillyBonusResult *result);

#endif
