#include "native_arcade_actors.h"

#include "native_arcade_player_lifecycle.h"

#include "arcade_physics.h"

#include <limits.h>
#include <string.h>

static uint32_t state_hash_i32(uint32_t hash, int32_t value)
{
    uint32_t bits = (uint32_t)value;
    unsigned byte;
    for (byte = 0; byte < 4; ++byte) {
        hash = (hash ^ ((bits >> (byte * 8)) & UINT32_C(0xff))) *
               UINT32_C(0x01000193);
    }
    return hash;
}

static uint64_t table_hash_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
}

static uint64_t table_hash_u64(uint64_t hash, uint64_t value)
{
    unsigned byte;
    for (byte = 0; byte < 8; ++byte) {
        hash = table_hash_byte(hash, (uint8_t)(value >> (byte * 8)));
    }
    return hash;
}

static uint64_t table_hash_domain(uint64_t hash, const char *domain)
{
    while (*domain != '\0') {
        hash = table_hash_byte(hash, (uint8_t)*domain);
        ++domain;
    }
    return hash;
}

#define HASH_FIELD(hash_, object_, field_) \
    ((hash_) = state_hash_i32((hash_), (object_)->field_))

uint32_t native_arcade_actors_state_hash(const NativeArcadeActors *actors)
{
    uint32_t hash = UINT32_C(0x811c9dc5);
    size_t slot;
    if (actors == NULL) return 0;

    hash = state_hash_i32(hash, actors->race);
    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        const NativeArcadeSlinky *s = &actors->slinkies[slot];
        hash = state_hash_i32(hash, (int32_t)slot);
        HASH_FIELD(hash, s, velocity_x);
        HASH_FIELD(hash, s, velocity_y);
        HASH_FIELD(hash, s, saved_velocity_x);
        HASH_FIELD(hash, s, saved_velocity_y);
        HASH_FIELD(hash, s, x);
        HASH_FIELD(hash, s, y);
        HASH_FIELD(hash, s, z);
        HASH_FIELD(hash, s, window_min);
        HASH_FIELD(hash, s, window_max);
        HASH_FIELD(hash, s, target);
        HASH_FIELD(hash, s, anim_cursor);
        HASH_FIELD(hash, s, anim);
        HASH_FIELD(hash, s, active);
        HASH_FIELD(hash, s, state);
        HASH_FIELD(hash, s, layer);
        HASH_FIELD(hash, s, anim_tick);
        HASH_FIELD(hash, s, anim_rate);
        HASH_FIELD(hash, s, anim_direction);
        HASH_FIELD(hash, s, lunge_tick);
        HASH_FIELD(hash, s, path);
        HASH_FIELD(hash, s, waypoint);
    }
    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        const NativeArcadeSteelie *s = &actors->steelies[slot];
        const NativeArcadeBody *body = &s->body;
        hash = state_hash_i32(hash, (int32_t)slot);
        HASH_FIELD(hash, body, velocity_x);
        HASH_FIELD(hash, body, velocity_y);
        HASH_FIELD(hash, body, velocity_z);
        HASH_FIELD(hash, body, x);
        HASH_FIELD(hash, body, y);
        HASH_FIELD(hash, body, z);
        HASH_FIELD(hash, body, previous_x);
        HASH_FIELD(hash, body, previous_y);
        HASH_FIELD(hash, body, previous_z);
        HASH_FIELD(hash, body, last_ground_z);
        HASH_FIELD(hash, body, active);
        HASH_FIELD(hash, body, index);
        HASH_FIELD(hash, body, state);
        HASH_FIELD(hash, body, layer);
        HASH_FIELD(hash, body, support);
        HASH_FIELD(hash, body, counter_56);
        HASH_FIELD(hash, body, counter_57);
        HASH_FIELD(hash, body, surface_tag);
        HASH_FIELD(hash, s, steer_speed);
        HASH_FIELD(hash, s, timer);
        HASH_FIELD(hash, s, window_min);
        HASH_FIELD(hash, s, window_max);
        HASH_FIELD(hash, s, target);
        HASH_FIELD(hash, s, graph);
        HASH_FIELD(hash, s, node);
        HASH_FIELD(hash, s, shatter_tick);
        HASH_FIELD(hash, s, shatter_frame);
    }
    return hash;
}

#undef HASH_FIELD

/*
 * Tables below were generated once from the audited ROM image by
 * work/objects/tools/gen_actor_tables.py; nothing reads ROM at runtime.
 */
typedef struct SlinkyWaypoint {
    int8_t x;
    int8_t y;
    int8_t next;
} SlinkyWaypoint;

typedef struct SteelieNode {
    int8_t x;
    int8_t y;
    uint8_t links[4];
} SteelieNode;

/* ROM 0x2260A, record 0x2259A. */
static const SlinkyWaypoint slinky_path_0[] = {
    {51, 45, 1}, {49, 44, 2}, {47, 43, 3}, {48, 45, 4},
    {50, 45, 5}, {50, 43, 0}, {48, 47, 3}, {47, 48, 6},
    {45, 48, 7}, {48, 41, 2}, {46, 41, 9}, {43, 41, 10},
    {53, 46, 0},
};

/* ROM 0x22642, record 0x225A2. */
static const SlinkyWaypoint slinky_path_1[] = {
    {45, 51, 1}, {44, 49, 2}, {43, 47, 3}, {45, 48, 4},
    {45, 50, 5}, {43, 50, 0}, {47, 48, 3}, {48, 47, 6},
    {48, 45, 7}, {41, 46, 2}, {41, 44, 9}, {41, 42, 10},
    {46, 53, 0},
};

/* ROM 0x2267A, record 0x225AA. */
static const SlinkyWaypoint slinky_path_2[] = {
    {61, 51, 1}, {59, 52, 2}, {57, 53, 3}, {58, 51, 4},
    {60, 51, 5}, {60, 53, 0},
};

/* ROM 0x2276E, record 0x22726. */
static const SteelieNode steelie_graph_0[] = {
    {40, 35, {1, 1, 1, 1}},
    {36, 35, {8, 8, 8, 8}},
    {25, 31, {3, 5, 4, 6}},
    {22, 30, {4, 2, 5, 5}},
    {19, 31, {5, 2, 3, 6}},
    {22, 32, {2, 3, 4, 6}},
    {22, 35, {5, 4, 4, 4}},
    {25, 35, {6, 6, 6, 6}},
    {28, 35, {7, 7, 7, 7}},
    {26, 34, {7, 7, 7, 7}},
    {25, 34, {7, 7, 7, 7}},
    {24, 34, {6, 6, 6, 6}},
    {23, 34, {6, 6, 6, 6}},
};

/* ROM 0x227C2, record 0x2272E. */
static const SteelieNode steelie_graph_1[] = {
    {57, 69, {1, 2, 3, 3}},
    {58, 72, {2, 0, 0, 0}},
    {59, 69, {3, 0, 1, 4}},
    {58, 66, {0, 2, 4, 4}},
    {60, 64, {3, 2, 2, 2}},
    {63, 64, {4, 4, 4, 4}},
    {63, 67, {5, 5, 5, 5}},
    {66, 70, {6, 6, 6, 6}},
    {66, 70, {7, 7, 7, 7}},
    {66, 67, {8, 8, 8, 8}},
    {66, 64, {9, 9, 9, 9}},
};

/* ROM 0x20C18. */
static const NativeArcadeSlinkyBox slinky_frames_idle[] = {
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
};

/* ROM 0x20C48. */
static const NativeArcadeSlinkyBox slinky_frames_hop_px[] = {
    {-4, -4, 8, 8}, {-4, -4, 9, 8}, {-4, -4, 12, 8}, {-4, -4, 15, 8},
    {-4, -4, 16, 8}, {-3, -4, 15, 8}, {0, -4, 12, 8}, {3, -4, 9, 8},
};

/* ROM 0x20C6C. */
static const NativeArcadeSlinkyBox slinky_frames_hop_py[] = {
    {-4, -4, 8, 8}, {-4, -4, 8, 9}, {-4, -4, 8, 12}, {-4, -4, 8, 15},
    {-4, -4, 8, 16}, {-4, -3, 8, 15}, {-4, 0, 8, 12}, {-4, 3, 8, 9},
};

/* ROM 0x20C90. */
static const NativeArcadeSlinkyBox slinky_frames_hop_my[] = {
    {-4, -4, 8, 8}, {-4, -5, 8, 9}, {-4, -8, 8, 12}, {-4, -11, 8, 15},
    {-4, -12, 8, 16}, {-4, -12, 8, 15}, {-4, -12, 8, 12}, {-4, -12, 8, 9},
};

/* ROM 0x20CB4. */
static const NativeArcadeSlinkyBox slinky_frames_hop_mx[] = {
    {-4, -4, 8, 8}, {-5, -4, 9, 8}, {-8, -4, 12, 8}, {-11, -4, 15, 8},
    {-12, -4, 16, 8}, {-12, -4, 15, 8}, {-12, -4, 12, 8}, {-12, -4, 9, 8},
};

/* ROM 0x20CD8. */
static const NativeArcadeSlinkyBox slinky_frames_lunge[] = {
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {0, 0, 8, 8},
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8},
    {0, 0, 8, 8}, {0, 0, 8, 8},
};

/* ROM 0x20D64. */
static const NativeArcadeSlinkyBox slinky_frames_pushed[] = {
    {-4, -4, 8, 8},
};

/* ROM 0x20D6C. */
static const NativeArcadeSlinkyBox slinky_frames_miss[] = {
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8},
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8},
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8},
};

/* ROM 0x20DD8. */
static const NativeArcadeSlinkyBox slinky_frames_recoil_px[] = {
    {-4, -4, 8, 8}, {-4, -4, 9, 8}, {-4, -4, 12, 8}, {-4, -4, 12, 8},
};

/* ROM 0x20DEC. */
static const NativeArcadeSlinkyBox slinky_frames_recoil_py[] = {
    {-4, -4, 8, 8}, {-4, -4, 8, 9}, {-4, -4, 8, 12}, {-4, -4, 8, 12},
};

/* ROM 0x20E00. */
static const NativeArcadeSlinkyBox slinky_frames_recoil_my[] = {
    {-4, -4, 8, 8}, {-4, -5, 8, 9}, {-4, -8, 8, 12}, {-4, -8, 8, 12},
};

/* ROM 0x20E14. */
static const NativeArcadeSlinkyBox slinky_frames_recoil_mx[] = {
    {-4, -4, 8, 8}, {-5, -4, 9, 8}, {-8, -4, 12, 8}, {-8, -4, 12, 8},
};

/* ROM 0x20E28. */
static const NativeArcadeSlinkyBox slinky_frames_capture[] = {
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8},
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8},
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8},
    {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 9, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8}, {-4, -4, 8, 8},
    {-4, -4, 8, 8}, {-4, -4, 8, 8},
};

/* ROM 0x2255A: lunge height above ground, indexed by lunge_tick - 6. */
static const int8_t slinky_lunge_height[32] = {
    0, 5, 10, 15, 18, 22, 24, 26, 28, 29, 30, 30, 31, 31, 32, 32,
    31, 31, 30, 30, 29, 28, 26, 24, 22, 17, 13, 8, 2, -6, 0, 0,
};

/* ROM 0x24AD6: contact separation, indexed by |velocity high word|. */
static const int8_t contact_separation[40] = {
    8, 8, 9, 9, 10, 11, 12, 13, 0, 13, 0, 14, 0, 15, 0, 16, 0, 17, 0, 18,
    0, 19, 0, 20, 0, 21, 0, 22, 0, 23, 0, 24, 0, 25, 0, 26, 0, 27, 0, 28,
};

typedef struct SlinkyAnimTable {
    const NativeArcadeSlinkyBox *frames;
    int16_t count;
} SlinkyAnimTable;

#define ANIM_ENTRY(name)                                                    \
    {slinky_frames_##name,                                                  \
     (int16_t)(sizeof(slinky_frames_##name) / sizeof(slinky_frames_##name[0]))}

static const SlinkyAnimTable slinky_anims[NATIVE_ARCADE_SLINKY_ANIM_COUNT] = {
    [NATIVE_ARCADE_SLINKY_ANIM_IDLE] = ANIM_ENTRY(idle),
    [NATIVE_ARCADE_SLINKY_ANIM_HOP_POS_X] = ANIM_ENTRY(hop_px),
    [NATIVE_ARCADE_SLINKY_ANIM_HOP_POS_Y] = ANIM_ENTRY(hop_py),
    [NATIVE_ARCADE_SLINKY_ANIM_HOP_NEG_Y] = ANIM_ENTRY(hop_my),
    [NATIVE_ARCADE_SLINKY_ANIM_HOP_NEG_X] = ANIM_ENTRY(hop_mx),
    [NATIVE_ARCADE_SLINKY_ANIM_LUNGE] = ANIM_ENTRY(lunge),
    [NATIVE_ARCADE_SLINKY_ANIM_PUSHED] = ANIM_ENTRY(pushed),
    [NATIVE_ARCADE_SLINKY_ANIM_MISS] = ANIM_ENTRY(miss),
    [NATIVE_ARCADE_SLINKY_ANIM_RECOIL_POS_X] = ANIM_ENTRY(recoil_px),
    [NATIVE_ARCADE_SLINKY_ANIM_RECOIL_POS_Y] = ANIM_ENTRY(recoil_py),
    [NATIVE_ARCADE_SLINKY_ANIM_RECOIL_NEG_Y] = ANIM_ENTRY(recoil_my),
    [NATIVE_ARCADE_SLINKY_ANIM_RECOIL_NEG_X] = ANIM_ENTRY(recoil_mx),
    [NATIVE_ARCADE_SLINKY_ANIM_SWALLOW] = ANIM_ENTRY(capture),
};

typedef struct SlinkyRecord {
    int8_t window_min;
    int8_t window_max;
    uint8_t layer;
    uint8_t waypoint_count;
    const SlinkyWaypoint *waypoints;
} SlinkyRecord;

#define WAYPOINTS(name) (uint8_t)(sizeof(name) / sizeof(name[0])), name

/* ROM 0x2259A. */
static const SlinkyRecord beginner_slinkies[] = {
    {5, 30, 3, WAYPOINTS(slinky_path_0)},
    {5, 31, 3, WAYPOINTS(slinky_path_1)},
    {6, 34, 4, WAYPOINTS(slinky_path_2)},
};

typedef struct SteelieRecord {
    int8_t window_min;
    int8_t window_max;
    /* FUN_15A12 spawns on window_max but despawns on this (0x15AA6). */
    int8_t despawn_max;
    uint8_t layer;
    uint8_t node_count;
    const SteelieNode *nodes;
} SteelieRecord;

/* ROM 0x22726. */
static const SteelieRecord beginner_steelies[] = {
    {0, 31, 15, 1, WAYPOINTS(steelie_graph_0)},
    {15, 40, 40, 7, WAYPOINTS(steelie_graph_1)},
};

enum {
    SLINKY_RECORD_COUNT = sizeof(beginner_slinkies) / sizeof(beginner_slinkies[0]),
    STEELIE_RECORD_COUNT = sizeof(beginner_steelies) / sizeof(beginner_steelies[0]),
    Q19_HALF_CELL = 0x40000,
    Q19_CELL_MASK = (int32_t)0xFFF80000,
    SLINKY_SCAN_MIN_SPEED = 0xC000,
    SLINKY_SCAN_MIN_METRIC = 0x180,
    SLINKY_SCAN_MAX_METRIC = 0x280,
    SLINKY_CAPTURE_METRIC = 0x70,
    SLINKY_KICK_METRIC = 0xC0,
    SLINKY_RESULT_AXIS_LIMIT = 0x100,
    SLINKY_STUN_BODIES = 50,
    STEELIE_CHASE_METRIC = 0x280,
    STEELIE_SLOW_METRIC = 0x40,
    STEELIE_HIT_TIMER = 150,
    STEELIE_HIT_COUNTER = 20,
    MARBLE_SHATTER_FRAMES = 32,
    MARBLE_SHATTER_RATE = 2,
    STEELIE_SHATTER_FRAMES = 32,
    STEELIE_SHATTER_SOUND_FRAME = 9,
    SOUND_STEELIE_CONTACT = 0x32,
    SOUND_SLINKY_SWALLOW = 0x33,
    SOUND_PLAYERS_CONTACT = 0x37,
    SOUND_SHATTER = 0x38,
    SOUND_SLINKY_STUN = 0x39,
    SOUND_RESET_A = 0x3A,
    SOUND_RESET_B = 0x3B,
    SOUND_SHATTER_FRAME = 0x5F,
    SURFACE_TAG_NO_CONTACT = 0x0A,
    AWARD_STEELIE = 3,
};

static int32_t asr32(int32_t value, unsigned shift)
{
    /* Arithmetic shift without relying on the implementation's >>. */
    return value < 0 ? -1 - ((-1 - value) >> shift) : value >> shift;
}

static int32_t u32_to_i32(uint32_t value)
{
    return value <= (uint32_t)INT32_MAX
               ? (int32_t)value
               : -1 - (int32_t)(UINT32_MAX - value);
}

/* 68K add.l and sub.l wrap. */
static int32_t add32(int32_t a, int32_t b)
{
    return u32_to_i32((uint32_t)a + (uint32_t)b);
}

static int32_t sub32(int32_t a, int32_t b)
{
    return u32_to_i32((uint32_t)a - (uint32_t)b);
}

static int32_t shl32(int32_t value, unsigned shift)
{
    return u32_to_i32((uint32_t)value << shift);
}

static uint32_t abs32(int32_t value)
{
    return value < 0 ? UINT32_C(0) - (uint32_t)value : (uint32_t)value;
}

static int8_t wrap8(int value)
{
    int low = value & 0xFF;
    return (int8_t)(low >= 0x80 ? low - 0x100 : low);
}

static int16_t wrap16(int32_t value)
{
    int32_t low = (int32_t)((uint32_t)value & UINT32_C(0xFFFF));
    return (int16_t)(low >= 0x8000 ? low - 0x10000 : low);
}

static int16_t high_word(int32_t value)
{
    return wrap16(asr32(value, 16));
}

static int32_t cell_of(int32_t value)
{
    return asr32(value, 19);
}

static int32_t cell_center(int cell)
{
    return add32(shl32(cell, 19), Q19_HALF_CELL);
}

/* The octagon used throughout: major + 3 * (minor >> 3). */
static uint32_t octagon(uint32_t a, uint32_t b)
{
    return a > b ? a + ((b >> 3) * 3u) : b + ((a >> 3) * 3u);
}

/* Separation of two Q19 points in the 1/128-cell metric. */
static uint32_t metric_between(int32_t dx, int32_t dy)
{
    return octagon((abs32(dx) >> 12) & 0xFFFFu, (abs32(dy) >> 12) & 0xFFFFu);
}

/* Separation of two cells in the same units, as the waypoint searches use. */
static uint32_t cell_metric(int32_t dx, int32_t dy)
{
    return octagon((abs32(dx) << 4) & 0xFFFFu, (abs32(dy) << 4) & 0xFFFFu);
}

/* divs.w with its quotient taken as a word. The divisor is never zero here. */
static int32_t divs_word(int32_t dividend, uint32_t divisor)
{
    return wrap16(dividend / (int32_t)divisor);
}

static void push_event(NativeArcadeActorEvents *events,
                       NativeArcadeActorEventType type,
                       unsigned subject,
                       unsigned value)
{
    if (events == NULL) {
        return;
    }
    if (events->count >= NATIVE_ARCADE_ACTOR_EVENT_CAPACITY) {
        events->overflowed = true;
        return;
    }
    events->items[events->count].type = (uint8_t)type;
    events->items[events->count].subject = (uint8_t)subject;
    events->items[events->count].value = (uint8_t)value;
    ++events->count;
}

static void push_sound(NativeArcadeActorEvents *events, unsigned command)
{
    push_event(events, NATIVE_ARCADE_ACTOR_EVENT_SOUND, 0, command);
}

/* FUN_15884. On race 2 the arcade omits the second command; not reachable here. */
static void push_reset_sounds(NativeArcadeActorEvents *events)
{
    push_sound(events, SOUND_RESET_A);
    push_sound(events, SOUND_RESET_B);
}

static int32_t ground_at(const NativeArcadeActors *actors, int32_t x, int32_t y)
{
    return actors->ground(actors->ground_context, x, y);
}

static bool player_can_be_targeted(const NativeArcadeBody *player)
{
    return player->state == NATIVE_ARCADE_MARBLE_NORMAL ||
           player->state == NATIVE_ARCADE_MARBLE_RECOVERING ||
           player->state == NATIVE_ARCADE_MARBLE_STUNNED;
}

/*
 * FUN_15FE6(second, first), with both players eligible: true selects the second
 * player, the one on a later layer or further along x + y on the same layer.
 */
static bool second_player_leads(const NativeArcadeBody *first,
                                const NativeArcadeBody *second)
{
    if (first->active != NATIVE_ARCADE_BODY_LIVE ||
        second->active != NATIVE_ARCADE_BODY_LIVE) {
        return false;
    }
    if (first->layer == second->layer) {
        int32_t second_progress = wrap16(cell_of(second->y)) + wrap16(cell_of(second->x));
        int32_t first_progress = wrap16(cell_of(first->y)) + wrap16(cell_of(first->x));
        return wrap16(second_progress) > wrap16(first_progress);
    }
    /*
     * The layer bytes compare signed. Kept from the ROM, but both callers need
     * each player on the actor's layer, so it can't run here.
     */
    return wrap8(first->layer) < wrap8(second->layer);
}

/* ---- State validation ---- */

static bool slinky_anim_valid(const NativeArcadeSlinky *slinky)
{
    return slinky->anim < NATIVE_ARCADE_SLINKY_ANIM_COUNT &&
           slinky->anim_cursor >= 0 &&
           slinky->anim_cursor < slinky_anims[slinky->anim].count;
}

/* Every table index, in every slot; other fields only matter in a live slot. */
static bool slinky_valid(const NativeArcadeSlinky *slinky, unsigned race)
{
    if (slinky->active > 1 || slinky->path >= SLINKY_RECORD_COUNT ||
        slinky->waypoint >= beginner_slinkies[slinky->path].waypoint_count ||
        !slinky_anim_valid(slinky)) {
        return false;
    }
    if (slinky->active == 0) {
        return true;
    }
    return race == NATIVE_ARCADE_RACE_BEGINNER &&
           slinky->state <= NATIVE_ARCADE_SLINKY_MISS &&
           (slinky->anim_direction == 1 || slinky->anim_direction == -1) &&
           (slinky->anim_rate == 1 || slinky->anim_rate == 2) &&
           slinky->anim_tick < slinky->anim_rate;
}

static bool steelie_valid(const NativeArcadeSteelie *steelie, unsigned race)
{
    if (steelie->body.active > NATIVE_ARCADE_BODY_DYING ||
        steelie->graph >= STEELIE_RECORD_COUNT ||
        steelie->node >= beginner_steelies[steelie->graph].node_count) {
        return false;
    }
    if (steelie->body.active == NATIVE_ARCADE_BODY_ABSENT) {
        return true;
    }
    return race == NATIVE_ARCADE_RACE_BEGINNER &&
           (steelie->body.state == NATIVE_ARCADE_STEELIE_SHATTER ||
            (steelie->body.state >= NATIVE_ARCADE_STEELIE_PATROL &&
             steelie->body.state <= NATIVE_ARCADE_STEELIE_STUNNED));
}

bool native_arcade_actors_valid(const NativeArcadeActors *actors)
{
    size_t slot;

    if (actors == NULL || actors->ground == NULL ||
        actors->race > NATIVE_ARCADE_RACE_BEGINNER) {
        return false;
    }
    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        if (!slinky_valid(&actors->slinkies[slot], actors->race)) {
            return false;
        }
    }
    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        if (!steelie_valid(&actors->steelies[slot], actors->race)) {
            return false;
        }
    }
    return true;
}

static bool actors_usable(const NativeArcadeActors *actors)
{
    return native_arcade_actors_valid(actors);
}

static bool players_usable(const NativeArcadeBody *players, size_t player_count)
{
    size_t p;

    if (player_count > NATIVE_ARCADE_PLAYER_SLOTS ||
        (players == NULL && player_count != 0)) {
        return false;
    }
    for (p = 0; p < player_count; ++p) {
        if (players[p].index != p) {
            return false;
        }
    }
    return true;
}

static bool coherence_players_usable(
    const NativeArcadeBody *players,
    const NativeArcadePlayerLifecycle *lifecycles,
    size_t player_count)
{
    return players_usable(players, player_count) &&
           (player_count == 0 || lifecycles != NULL);
}

static bool bool_representation_valid(const bool *value)
{
    bool false_value = false;
    bool true_value = true;
    unsigned char bytes[sizeof(bool)];
    unsigned char false_bytes[sizeof(bool)];
    unsigned char true_bytes[sizeof(bool)];

    memcpy(bytes, value, sizeof(bytes));
    memcpy(false_bytes, &false_value, sizeof(false_bytes));
    memcpy(true_bytes, &true_value, sizeof(true_bytes));
    return memcmp(bytes, false_bytes, sizeof(bytes)) == 0 ||
           memcmp(bytes, true_bytes, sizeof(bytes)) == 0;
}

static bool interrupted_swallow_shatter_valid(
    const NativeArcadeBody *player,
    const NativeArcadePlayerLifecycle *lifecycle)
{
    return player->active == NATIVE_ARCADE_BODY_LIVE &&
           player->state == NATIVE_ARCADE_MARBLE_SHATTERING &&
           player->velocity_x == 0 && player->velocity_y == 0 &&
           player->counter_56 == 2 &&
           lifecycle->animation == NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER &&
           lifecycle->animation_cursor < MARBLE_SHATTER_FRAMES &&
           lifecycle->animation_tick < MARBLE_SHATTER_RATE &&
           lifecycle->animation_rate == MARBLE_SHATTER_RATE &&
           bool_representation_valid(&lifecycle->recovery_active) &&
           !lifecycle->recovery_active;
}

static bool actor_events_usable(const NativeArcadeActorEvents *events)
{
    return events == NULL ||
           (!events->overflowed &&
            events->count <= NATIVE_ARCADE_ACTOR_EVENT_CAPACITY);
}

bool native_arcade_swallow_coherence_valid(
    const NativeArcadeActors *actors,
    const NativeArcadeBody *players,
    const NativeArcadePlayerLifecycle *lifecycles,
    size_t player_count)
{
    bool owned[NATIVE_ARCADE_PLAYER_SLOTS] = {false, false};
    bool lunged[NATIVE_ARCADE_PLAYER_SLOTS] = {false, false};
    size_t slot;
    size_t player;

    if (!actors_usable(actors) ||
        !coherence_players_usable(players, lifecycles, player_count)) {
        return false;
    }
    for (player = 0; player < player_count; ++player) {
        if (players[player].state != NATIVE_ARCADE_MARBLE_SWALLOWED) {
            continue;
        }
        if (actors->race != NATIVE_ARCADE_RACE_BEGINNER ||
            players[player].active != NATIVE_ARCADE_BODY_LIVE) {
            return false;
        }
    }
    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        const NativeArcadeSlinky *slinky = &actors->slinkies[slot];
        bool swallow_state;
        bool swallow_animation;

        if (slinky->active == 0) {
            continue;
        }
        swallow_state = slinky->state == NATIVE_ARCADE_SLINKY_SWALLOW;
        swallow_animation =
            slinky->anim == NATIVE_ARCADE_SLINKY_ANIM_SWALLOW;
        if (swallow_state != swallow_animation) {
            return false;
        }
        if (swallow_state) {
            size_t target;

            if (slinky->target < 0 ||
                (size_t)slinky->target >= player_count ||
                slinky->anim_direction != 1 || slinky->anim_rate != 1) {
                return false;
            }
            target = (size_t)slinky->target;
            if (owned[target] ||
                (players[target].state != NATIVE_ARCADE_MARBLE_SWALLOWED &&
                 !interrupted_swallow_shatter_valid(
                     &players[target], &lifecycles[target])) ||
                (players[target].state == NATIVE_ARCADE_MARBLE_SWALLOWED &&
                 players[target].active != NATIVE_ARCADE_BODY_LIVE)) {
                return false;
            }
            owned[target] = true;
        } else if (slinky->state == NATIVE_ARCADE_SLINKY_LUNGE &&
                   slinky->target >= 0 &&
                   (size_t)slinky->target < player_count) {
            lunged[slinky->target] = true;
        }
    }
    for (player = 0; player < player_count; ++player) {
        bool swallowed =
            players[player].state == NATIVE_ARCADE_MARBLE_SWALLOWED;

        if ((swallowed && !owned[player]) ||
            (owned[player] && lunged[player])) {
            return false;
        }
    }
    return true;
}

bool native_arcade_actors_tables_valid(void)
{
    size_t r;
    int a;

    for (r = 0; r < SLINKY_RECORD_COUNT; ++r) {
        const SlinkyRecord *record = &beginner_slinkies[r];
        unsigned i;
        for (i = 0; i < record->waypoint_count; ++i) {
            if (record->waypoints[i].next < 0 ||
                record->waypoints[i].next >= record->waypoint_count) {
                return false;
            }
        }
    }
    for (r = 0; r < STEELIE_RECORD_COUNT; ++r) {
        const SteelieRecord *record = &beginner_steelies[r];
        unsigned i;
        for (i = 0; i < record->node_count; ++i) {
            unsigned link;
            for (link = 0; link < 4; ++link) {
                if (record->nodes[i].links[link] >= record->node_count) {
                    return false;
                }
            }
        }
    }
    for (a = 0; a < NATIVE_ARCADE_SLINKY_ANIM_COUNT; ++a) {
        if (slinky_anims[a].frames == NULL || slinky_anims[a].count <= 0) {
            return false;
        }
    }
    return true;
}

uint64_t native_arcade_actors_table_identity(unsigned race)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t record_index;
    size_t item_index;
    int anim_index;

    if (race > NATIVE_ARCADE_RACE_BEGINNER ||
        !native_arcade_actors_tables_valid()) {
        return 0;
    }
    hash = table_hash_domain(hash, "native-arcade-actor-tables-v1");
    hash = table_hash_byte(hash, (uint8_t)race);

    if (race == NATIVE_ARCADE_RACE_PRACTICE) {
        /* Practice has no Slinky or Steelie records. */
        hash = table_hash_u64(hash, 0);
        hash = table_hash_u64(hash, 0);
        hash = table_hash_u64(hash, 0);
        hash = table_hash_u64(hash, 0);
        hash = table_hash_u64(hash, 0);
        return hash;
    }

    hash = table_hash_u64(hash, SLINKY_RECORD_COUNT);
    for (record_index = 0; record_index < SLINKY_RECORD_COUNT;
         ++record_index) {
        const SlinkyRecord *record = &beginner_slinkies[record_index];
        hash = table_hash_byte(hash, (uint8_t)record->window_min);
        hash = table_hash_byte(hash, (uint8_t)record->window_max);
        hash = table_hash_byte(hash, record->layer);
        hash = table_hash_byte(hash, record->waypoint_count);
        for (item_index = 0; item_index < record->waypoint_count;
             ++item_index) {
            const SlinkyWaypoint *waypoint = &record->waypoints[item_index];
            hash = table_hash_byte(hash, (uint8_t)waypoint->x);
            hash = table_hash_byte(hash, (uint8_t)waypoint->y);
            hash = table_hash_byte(hash, (uint8_t)waypoint->next);
        }
    }

    hash = table_hash_u64(hash, STEELIE_RECORD_COUNT);
    for (record_index = 0; record_index < STEELIE_RECORD_COUNT;
         ++record_index) {
        const SteelieRecord *record = &beginner_steelies[record_index];
        hash = table_hash_byte(hash, (uint8_t)record->window_min);
        hash = table_hash_byte(hash, (uint8_t)record->window_max);
        hash = table_hash_byte(hash, (uint8_t)record->despawn_max);
        hash = table_hash_byte(hash, record->layer);
        hash = table_hash_byte(hash, record->node_count);
        for (item_index = 0; item_index < record->node_count; ++item_index) {
            const SteelieNode *node = &record->nodes[item_index];
            unsigned link;
            hash = table_hash_byte(hash, (uint8_t)node->x);
            hash = table_hash_byte(hash, (uint8_t)node->y);
            for (link = 0; link < 4; ++link) {
                hash = table_hash_byte(hash, node->links[link]);
            }
        }
    }

    hash = table_hash_u64(hash, NATIVE_ARCADE_SLINKY_ANIM_COUNT);
    for (anim_index = 0; anim_index < NATIVE_ARCADE_SLINKY_ANIM_COUNT;
         ++anim_index) {
        const SlinkyAnimTable *anim = &slinky_anims[anim_index];
        hash = table_hash_u64(hash, (uint64_t)(uint16_t)anim->count);
        for (item_index = 0; item_index < (size_t)anim->count; ++item_index) {
            const NativeArcadeSlinkyBox *frame = &anim->frames[item_index];
            hash = table_hash_byte(hash, (uint8_t)frame->x);
            hash = table_hash_byte(hash, (uint8_t)frame->y);
            hash = table_hash_byte(hash, (uint8_t)frame->width);
            hash = table_hash_byte(hash, (uint8_t)frame->height);
        }
    }

    hash = table_hash_u64(
        hash, sizeof(slinky_lunge_height) / sizeof(slinky_lunge_height[0]));
    for (item_index = 0;
         item_index < sizeof(slinky_lunge_height) /
                          sizeof(slinky_lunge_height[0]);
         ++item_index) {
        hash = table_hash_byte(hash, (uint8_t)slinky_lunge_height[item_index]);
    }
    hash = table_hash_u64(
        hash, sizeof(contact_separation) / sizeof(contact_separation[0]));
    for (item_index = 0;
         item_index < sizeof(contact_separation) /
                          sizeof(contact_separation[0]);
         ++item_index) {
        hash = table_hash_byte(hash, (uint8_t)contact_separation[item_index]);
    }
    return hash;
}

/* ---- Slinky ---- */

static const SlinkyRecord *slinky_record(const NativeArcadeSlinky *slinky)
{
    return &beginner_slinkies[slinky->path];
}

/* FUN_14DEC: the nearest waypoint of the whole path, in cells. */
static void slinky_pick_nearest(NativeArcadeSlinky *slinky)
{
    const SlinkyRecord *record = slinky_record(slinky);
    int32_t cell_x = wrap16(cell_of(slinky->x));
    int32_t cell_y = wrap16(cell_of(slinky->y));
    uint32_t best = 0x400;
    unsigned i;

    for (i = 0; i < record->waypoint_count; ++i) {
        uint32_t distance = cell_metric(cell_x - record->waypoints[i].x,
                                        cell_y - record->waypoints[i].y);
        if (distance < best) {
            best = distance;
            slinky->waypoint = (uint8_t)i;
        }
    }
}

/* The patrol half of FUN_15460: choose the next one-cell hop. */
static void slinky_select_hop(NativeArcadeSlinky *slinky)
{
    const SlinkyWaypoint *target =
        &slinky_record(slinky)->waypoints[slinky->waypoint];
    int32_t cell_x = wrap16(cell_of(slinky->x));
    int32_t cell_y = wrap16(cell_of(slinky->y));
    int step_x = 0;
    int step_y = 0;

    if (slinky->velocity_x == 0) {
        if (cell_x > target->x) {
            step_x = -8;
        } else if (cell_x < target->x) {
            step_x = 8;
        } else if (cell_y > target->y) {
            step_y = -8;
        } else if (cell_y < target->y) {
            step_y = 8;
        }
    } else {
        if (cell_y > target->y) {
            step_y = -8;
        } else if (cell_y < target->y) {
            step_y = 8;
        } else if (cell_x > target->x) {
            step_x = -8;
        } else if (cell_x < target->x) {
            step_x = 8;
        }
    }

    if (step_y > 0) {
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_HOP_POS_Y;
    } else if (step_y < 0) {
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_HOP_NEG_Y;
    } else if (step_x > 0) {
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_HOP_POS_X;
    } else if (step_x < 0) {
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_HOP_NEG_X;
    } else {
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_IDLE;
    }
    slinky->velocity_x = shl32(step_x, 16);
    slinky->velocity_y = shl32(step_y, 16);
    slinky->anim_direction = 1;
}

/* FUN_15460: pick the animation (and hop) for the current state. */
static void slinky_select_anim(NativeArcadeSlinky *slinky)
{
    switch (slinky->state) {
    case NATIVE_ARCADE_SLINKY_PATROL:
    case NATIVE_ARCADE_SLINKY_RETURN:
        slinky_select_hop(slinky);
        break;
    case NATIVE_ARCADE_SLINKY_LUNGE:
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_LUNGE;
        slinky->lunge_tick = 0;
        slinky->anim_direction = 1;
        break;
    case NATIVE_ARCADE_SLINKY_PUSHED:
        if (slinky->anim == NATIVE_ARCADE_SLINKY_ANIM_PUSHED) {
            break;
        }
        if (slinky->anim_cursor == 0) {
            slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_PUSHED;
            slinky->anim_direction = 1;
        } else {
            slinky->anim_direction = slinky->anim_cursor >= 4 ? 1 : -1;
        }
        break;
    case NATIVE_ARCADE_SLINKY_RECOIL: {
        uint32_t saved_x = abs32(slinky->saved_velocity_x);
        uint32_t saved_y = abs32(slinky->saved_velocity_y);
        if (saved_x > saved_y) {
            slinky->anim = slinky->saved_velocity_x > 0
                               ? NATIVE_ARCADE_SLINKY_ANIM_RECOIL_POS_X
                               : NATIVE_ARCADE_SLINKY_ANIM_RECOIL_NEG_X;
        } else {
            slinky->anim = slinky->saved_velocity_y > 0
                               ? NATIVE_ARCADE_SLINKY_ANIM_RECOIL_POS_Y
                               : NATIVE_ARCADE_SLINKY_ANIM_RECOIL_NEG_Y;
        }
        slinky->anim_direction = 1;
        break;
    }
    case NATIVE_ARCADE_SLINKY_SWALLOW:
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_SWALLOW;
        break;
    case NATIVE_ARCADE_SLINKY_MISS:
    default:
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_MISS;
        break;
    }
    slinky->anim_cursor = 0;
    slinky->anim_tick = 0;
    slinky->anim_rate = (slinky->state == NATIVE_ARCADE_SLINKY_PATROL ||
                         slinky->state == NATIVE_ARCADE_SLINKY_RECOIL)
                            ? 2
                            : 1;
}

/* FUN_15670: run at every patrol animation-loop end, hop or idle. */
static void slinky_scan(NativeArcadeActors *actors,
                        NativeArcadeSlinky *slinky,
                        const NativeArcadeBody *players,
                        size_t player_count)
{
    const NativeArcadeBody *chosen = NULL;
    size_t eligible = 0;
    size_t p;
    uint32_t metric;

    for (p = 0; p < player_count; ++p) {
        const NativeArcadeBody *player = &players[p];
        bool already_lunged_at = false;
        size_t k;

        if (player->active != NATIVE_ARCADE_BODY_LIVE ||
            slinky->layer != player->layer) {
            continue;
        }
        if (abs32(player->velocity_y) + abs32(player->velocity_x) <=
            SLINKY_SCAN_MIN_SPEED) {
            continue;
        }
        if (player->support == NATIVE_ARCADE_SUPPORT_AIRBORNE ||
            !player_can_be_targeted(player)) {
            continue;
        }
        for (k = 0; k < NATIVE_ARCADE_SLINKY_SLOTS; ++k) {
            const NativeArcadeSlinky *other = &actors->slinkies[k];
            if (other != slinky && other->active == 1 &&
                other->state == NATIVE_ARCADE_SLINKY_LUNGE &&
                other->target == (int16_t)player->index) {
                already_lunged_at = true;
            }
        }
        if (!already_lunged_at) {
            ++eligible;
            chosen = player;
        }
    }
    if (chosen == NULL) {
        return;
    }
    if (player_count == 2 && eligible == 2) {
        chosen = second_player_leads(&players[0], &players[1]) ? &players[1]
                                                               : &players[0];
    }
    metric = metric_between(sub32(chosen->x, slinky->x),
                            sub32(chosen->y, slinky->y));
    slinky->target = (int16_t)chosen->index;
    if (metric > SLINKY_SCAN_MIN_METRIC && metric < SLINKY_SCAN_MAX_METRIC) {
        slinky->state = NATIVE_ARCADE_SLINKY_LUNGE;
        slinky_select_anim(slinky);
    }
}

static NativeArcadeBody *slinky_target(const NativeArcadeSlinky *slinky,
                                       NativeArcadeBody *players,
                                       size_t player_count)
{
    if (slinky->target < 0 || (size_t)slinky->target >= player_count) {
        return NULL;
    }
    return &players[slinky->target];
}

/* $15196: patrol and return, at an animation-loop end. */
static void slinky_step_patrol(NativeArcadeActors *actors,
                               NativeArcadeSlinky *slinky,
                               const NativeArcadeBody *players,
                               size_t player_count)
{
    const SlinkyRecord *record = slinky_record(slinky);
    const SlinkyWaypoint *home = &record->waypoints[0];
    const SlinkyWaypoint *target = &record->waypoints[slinky->waypoint];
    int32_t cell_x = wrap16(cell_of(slinky->x));
    int32_t cell_y = wrap16(cell_of(slinky->y));

    if (home->x == cell_x && home->y == cell_y &&
        slinky->anim != NATIVE_ARCADE_SLINKY_ANIM_IDLE) {
        if (slinky->state == NATIVE_ARCADE_SLINKY_RETURN) {
            slinky->state = NATIVE_ARCADE_SLINKY_PATROL;
        }
        slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_IDLE;
        slinky->velocity_x = 0;
        slinky->velocity_y = 0;
        slinky->anim_direction = 1;
        slinky->anim_cursor = 0;
        slinky->anim_tick = 0;
        slinky->anim_rate = 2;
        slinky->waypoint = (uint8_t)target->next;
    } else {
        if (target->x == cell_x && target->y == cell_y) {
            if (slinky->state == NATIVE_ARCADE_SLINKY_RETURN) {
                slinky->state = NATIVE_ARCADE_SLINKY_PATROL;
            }
            slinky->waypoint = (uint8_t)target->next;
        }
        slinky_select_anim(slinky);
    }
    if (slinky->state == NATIVE_ARCADE_SLINKY_PATROL) {
        slinky_scan(actors, slinky, players, player_count);
    }
}

/* $15316: the end of a lunge. */
static void slinky_step_lunge_end(NativeArcadeSlinky *slinky,
                                  NativeArcadeBody *players,
                                  size_t player_count,
                                  NativeArcadeActorEvents *events)
{
    NativeArcadeBody *target = slinky_target(slinky, players, player_count);
    NativeArcadeSlinkyState next = NATIVE_ARCADE_SLINKY_MISS;

    if (target != NULL) {
        int32_t dx = sub32(target->x, slinky->x);
        int32_t dy = sub32(target->y, slinky->y);
        uint32_t axis_x = (abs32(dx) >> 12) & 0xFFFFu;
        uint32_t axis_y = (abs32(dy) >> 12) & 0xFFFFu;

        if (axis_x <= SLINKY_RESULT_AXIS_LIMIT &&
            axis_y <= SLINKY_RESULT_AXIS_LIMIT) {
            uint32_t metric = octagon(axis_x, axis_y);
            if (metric < SLINKY_CAPTURE_METRIC) {
                target->x = slinky->x;
                target->y = slinky->y;
                target->state = NATIVE_ARCADE_MARBLE_SWALLOWED;
                next = NATIVE_ARCADE_SLINKY_SWALLOW;
                push_sound(events, SOUND_SLINKY_SWALLOW);
            } else if (metric < SLINKY_KICK_METRIC) {
                target->velocity_x = asr32(0x400 * divs_word(dx, metric), 4);
                target->velocity_y = asr32(0x400 * divs_word(dy, metric), 4);
            }
        }
    }
    slinky->state = (uint8_t)next;
    slinky_select_anim(slinky);
}

/* $1527C: pushed by a marble, every body. */
static void slinky_step_pushed(const NativeArcadeActors *actors,
                               NativeArcadeSlinky *slinky)
{
    ArcadePlanarBody planar;
    int32_t old_x;
    int32_t old_y;
    int32_t old_z;
    int32_t new_z;

    memset(&planar, 0, sizeof(planar));
    planar.velocity_x = slinky->velocity_x;
    planar.velocity_y = slinky->velocity_y;
    arcade_physics_apply_drag(&planar, ARCADE_DRAG_HIGH);
    slinky->velocity_x = planar.velocity_x;
    slinky->velocity_y = planar.velocity_y;

    if (slinky->velocity_x == 0 && slinky->velocity_y == 0) {
        slinky->state = NATIVE_ARCADE_SLINKY_RECOIL;
        slinky_select_anim(slinky);
        return;
    }
    old_x = slinky->x;
    old_y = slinky->y;
    old_z = slinky->z;
    slinky->x = add32(slinky->x, slinky->velocity_x);
    slinky->y = add32(slinky->y, slinky->velocity_y);
    new_z = ground_at(actors, slinky->x, slinky->y);
    slinky->z = new_z;
    if (new_z != old_z) {
        slinky->state = old_z > new_z ? NATIVE_ARCADE_SLINKY_RECOIL
                                      : NATIVE_ARCADE_SLINKY_LUNGE;
        slinky->x = old_x;
        slinky->y = old_y;
        slinky->z = old_z;
    }
    slinky_select_anim(slinky);
}

/* $153EA: the end of a swallow or a miss. */
static void slinky_step_finish(NativeArcadeSlinky *slinky,
                               NativeArcadeBody *players,
                               size_t player_count,
                               NativeArcadeActorEvents *events)
{
    slinky->x = add32(u32_to_i32((uint32_t)slinky->x & (uint32_t)Q19_CELL_MASK),
                      Q19_HALF_CELL);
    slinky->y = add32(u32_to_i32((uint32_t)slinky->y & (uint32_t)Q19_CELL_MASK),
                      Q19_HALF_CELL);
    if (slinky->state == NATIVE_ARCADE_SLINKY_SWALLOW) {
        NativeArcadeBody *target = slinky_target(slinky, players, player_count);
        push_reset_sounds(events);
        if (target != NULL) {
            target->counter_57 = 0x65;
            push_event(events, NATIVE_ARCADE_ACTOR_EVENT_MARBLE_RESPAWN,
                       target->index, 0);
        }
    }
    slinky->state = NATIVE_ARCADE_SLINKY_RETURN;
    slinky_pick_nearest(slinky);
    slinky_select_anim(slinky);
}

/* FUN_15148. */
static void slinky_step(NativeArcadeActors *actors,
                        NativeArcadeSlinky *slinky,
                        NativeArcadeBody *players,
                        size_t player_count,
                        NativeArcadeActorEvents *events)
{
    switch (slinky->state) {
    case NATIVE_ARCADE_SLINKY_PATROL:
    case NATIVE_ARCADE_SLINKY_RETURN:
        slinky_step_patrol(actors, slinky, players, player_count);
        break;
    case NATIVE_ARCADE_SLINKY_LUNGE:
        slinky_step_lunge_end(slinky, players, player_count, events);
        break;
    case NATIVE_ARCADE_SLINKY_PUSHED:
        slinky_step_pushed(actors, slinky);
        break;
    case NATIVE_ARCADE_SLINKY_RECOIL:
        slinky->state = NATIVE_ARCADE_SLINKY_LUNGE;
        slinky_select_anim(slinky);
        break;
    case NATIVE_ARCADE_SLINKY_SWALLOW:
    case NATIVE_ARCADE_SLINKY_MISS:
    default:
        slinky_step_finish(slinky, players, player_count, events);
        break;
    }
}

/* $14A3C..$14BB8: lunge height and homing, while lunge_tick is in (5, 0x26). */
static void slinky_lunge_motion(const NativeArcadeActors *actors,
                                NativeArcadeSlinky *slinky,
                                NativeArcadeBody *players,
                                size_t player_count)
{
    int32_t ground = ground_at(actors, slinky->x, slinky->y);
    const NativeArcadeBody *target =
        slinky_target(slinky, players, player_count);
    int32_t old_x;
    int32_t old_y;

    slinky->z = add32(ground,
                      shl32(slinky_lunge_height[slinky->lunge_tick - 6], 16));
    if (target != NULL && target->active == NATIVE_ARCADE_BODY_LIVE &&
        slinky->layer == target->layer &&
        target->support == NATIVE_ARCADE_SUPPORT_GROUNDED &&
        target->z == ground &&
        (player_can_be_targeted(target) ||
         target->state == NATIVE_ARCADE_MARBLE_SWALLOWED)) {
        int32_t dx = sub32(target->x, slinky->x);
        int32_t dy = sub32(target->y, slinky->y);
        uint32_t metric = metric_between(dx, dy);
        int32_t direction_x = 0;
        int32_t direction_y = 0;

        slinky->velocity_x = asr32(dx, 4);
        slinky->velocity_y = asr32(dy, 4);
        if (metric != 0) {
            direction_x = divs_word(dx, metric);
            direction_y = divs_word(dy, metric);
        }
        slinky->velocity_x = add32(
            slinky->velocity_x,
            asr32(sub32(asr32(0x800 * direction_x, 4), slinky->velocity_x), 5));
        slinky->velocity_y = add32(
            slinky->velocity_y,
            asr32(sub32(asr32(0x800 * direction_y, 4), slinky->velocity_y), 5));
    } else {
        slinky->velocity_x = 0;
        slinky->velocity_y = 0;
    }
    old_x = slinky->x;
    old_y = slinky->y;
    slinky->x = add32(slinky->x, slinky->velocity_x);
    slinky->y = add32(slinky->y, slinky->velocity_y);
    if (ground_at(actors, slinky->x, slinky->y) != ground) {
        slinky->x = old_x;
        slinky->y = old_y;
    }
}

/* FUN_14966. */
static void slinky_body(NativeArcadeActors *actors,
                        NativeArcadeSlinky *slinky,
                        NativeArcadeBody *players,
                        size_t player_count,
                        NativeArcadeActorEvents *events)
{
    bool step = false;

    if (slinky->active == 0) {
        return;
    }
    ++slinky->anim_tick;
    if (slinky->anim_rate > slinky->anim_tick) {
        step = slinky->state == NATIVE_ARCADE_SLINKY_PUSHED;
    } else {
        int cursor;
        slinky->anim_tick = 0;
        cursor = slinky->anim_cursor + slinky->anim_direction;
        /*
         * The sentinel ends a table going forward. Going back, stepping onto
         * the first frame ends it; every table is preceded by a sentinel.
         */
        if (cursor <= 0 || cursor >= slinky_anims[slinky->anim].count) {
            slinky->anim_cursor = 0;
            if (slinky->anim_direction > 0 &&
                (slinky->state == NATIVE_ARCADE_SLINKY_PATROL ||
                 slinky->state == NATIVE_ARCADE_SLINKY_RETURN)) {
                slinky->x = add32(slinky->x, slinky->velocity_x);
                slinky->y = add32(slinky->y, slinky->velocity_y);
            }
            step = true;
        } else {
            slinky->anim_cursor = (int16_t)cursor;
            step = slinky->state == NATIVE_ARCADE_SLINKY_PUSHED;
        }
    }
    if (step) {
        slinky_step(actors, slinky, players, player_count, events);
    }
    if (slinky->state == NATIVE_ARCADE_SLINKY_LUNGE ||
        slinky->state == NATIVE_ARCADE_SLINKY_SWALLOW ||
        slinky->state == NATIVE_ARCADE_SLINKY_MISS) {
        if (slinky->lunge_tick > 5 && slinky->lunge_tick < 0x26) {
            slinky_lunge_motion(actors, slinky, players, player_count);
        }
        ++slinky->lunge_tick;
    }
}

NativeArcadeSlinkyBox native_arcade_slinky_box(const NativeArcadeSlinky *slinky)
{
    static const NativeArcadeSlinkyBox none = {0, 0, 0, 0};

    if (slinky == NULL || !slinky_anim_valid(slinky)) {
        return none;
    }
    return slinky_anims[slinky->anim].frames[slinky->anim_cursor];
}

bool native_arcade_slinky_body_slot(NativeArcadeActors *actors,
                                    size_t slot,
                                    NativeArcadeBody *players,
                                    size_t player_count,
                                    NativeArcadeActorEvents *events)
{
    NativeArcadeActors actor_work;
    NativeArcadeBody player_work[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeActorEvents event_work;
    size_t player;

    if (!actors_usable(actors) || !players_usable(players, player_count) ||
        !actor_events_usable(events) ||
        slot >= NATIVE_ARCADE_SLINKY_SLOTS) {
        return false;
    }
    actor_work = *actors;
    for (player = 0; player < player_count; ++player) {
        player_work[player] = players[player];
    }
    if (events != NULL) {
        event_work = *events;
    } else {
        memset(&event_work, 0, sizeof(event_work));
    }

    slinky_body(&actor_work, &actor_work.slinkies[slot], player_work,
                player_count, &event_work);
    if (event_work.overflowed || !actors_usable(&actor_work) ||
        !players_usable(player_work, player_count)) {
        return false;
    }

    *actors = actor_work;
    for (player = 0; player < player_count; ++player) {
        players[player] = player_work[player];
    }
    if (events != NULL) {
        *events = event_work;
    }
    return true;
}

bool native_arcade_slinkies_body(NativeArcadeActors *actors,
                                 NativeArcadeBody *players,
                                 size_t player_count,
                                 NativeArcadeActorEvents *events)
{
    NativeArcadeActors actor_work;
    NativeArcadeBody player_work[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeActorEvents event_work;
    NativeArcadeActorEvents *event_output = NULL;
    size_t slot;
    size_t player;

    if (!actors_usable(actors) || !players_usable(players, player_count) ||
        !actor_events_usable(events)) {
        return false;
    }
    actor_work = *actors;
    for (player = 0; player < player_count; ++player) {
        player_work[player] = players[player];
    }
    if (events != NULL) {
        event_work = *events;
        event_output = &event_work;
    }
    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        if (!native_arcade_slinky_body_slot(
                &actor_work, slot, player_work, player_count, event_output)) {
            return false;
        }
    }
    *actors = actor_work;
    for (player = 0; player < player_count; ++player) {
        players[player] = player_work[player];
    }
    if (events != NULL) {
        *events = event_work;
    }
    return true;
}

/* The strict range tests of $14F54..$14FAC: either end of the marble inside. */
static bool span_touches(int min, int max, int marble_low, int marble_high)
{
    return (min <= marble_low && marble_low <= max) ||
           (min <= marble_high && marble_high <= max);
}

bool native_arcade_slinky_contact(NativeArcadeActors *actors,
                                  NativeArcadeBody *player,
                                  NativeArcadeActorEvents *events)
{
    int player_x;
    int player_y;
    int player_z;
    size_t slot;

    if (!actors_usable(actors) || player == NULL ||
        player->index >= NATIVE_ARCADE_PLAYER_SLOTS ||
        actors->race != NATIVE_ARCADE_RACE_BEGINNER) {
        return false;
    }
    player_x = high_word(player->x);
    player_y = high_word(player->y);
    player_z = high_word(player->z);

    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        NativeArcadeSlinky *slinky = &actors->slinkies[slot];
        NativeArcadeSlinkyBox box;
        int box_x;
        int box_y;
        int box_z;

        if (slinky->active == 0) {
            continue;
        }
        box = native_arcade_slinky_box(slinky);
        box_x = high_word(slinky->x) + box.x;
        box_y = high_word(slinky->y) + box.y;
        box_z = high_word(slinky->z);
        if (!span_touches(box_z, box_z + 0x10, player_z, player_z + 0x0E) ||
            !span_touches(box_x, box_x + box.width, player_x - 3, player_x + 3) ||
            !span_touches(box_y, box_y + box.height, player_y - 3, player_y + 3)) {
            continue;
        }

        if (slinky->state == NATIVE_ARCADE_SLINKY_PATROL ||
            slinky->state == NATIVE_ARCADE_SLINKY_RETURN) {
            slinky->state = NATIVE_ARCADE_SLINKY_PUSHED;
            slinky_select_anim(slinky);
            slinky->velocity_x = player->velocity_x;
            slinky->saved_velocity_x = player->velocity_x;
            slinky->velocity_y = player->velocity_y;
            slinky->saved_velocity_y = player->velocity_y;
        }
        if ((slinky->state == NATIVE_ARCADE_SLINKY_LUNGE ||
             slinky->state == NATIVE_ARCADE_SLINKY_MISS) &&
            slinky->target == (int16_t)player->index) {
            return true;
        }
        if (player->state != NATIVE_ARCADE_MARBLE_STUNNED &&
            slinky->state != NATIVE_ARCADE_SLINKY_SWALLOW) {
            slinky->target = (int16_t)player->index;
        }
        player->x = player->previous_x;
        player->y = player->previous_y;
        player->velocity_x = 0;
        player->velocity_y = 0;
        if (player->state == NATIVE_ARCADE_MARBLE_RECOVERING) {
            push_event(events, NATIVE_ARCADE_ACTOR_EVENT_MARBLE_WOBBLE,
                       player->index, 1);
        } else if (player->state != NATIVE_ARCADE_MARBLE_STUNNED) {
            push_sound(events, SOUND_SLINKY_STUN);
            push_event(events, NATIVE_ARCADE_ACTOR_EVENT_MARBLE_WOBBLE,
                       player->index, 0);
        }
        if (player->state != NATIVE_ARCADE_MARBLE_STUNNED &&
            player->state != NATIVE_ARCADE_MARBLE_SWALLOWED) {
            player->state = NATIVE_ARCADE_MARBLE_STUNNED;
            player->counter_56 = SLINKY_STUN_BODIES;
        }
        return true;
    }
    return false;
}

/* ---- Steelie ---- */

static const SteelieRecord *steelie_record(const NativeArcadeSteelie *steelie)
{
    return &beginner_steelies[steelie->graph];
}

/* FUN_15D10: the nearest node of the whole graph, in cells. */
static void steelie_pick_nearest(NativeArcadeSteelie *steelie)
{
    const SteelieRecord *record = steelie_record(steelie);
    int32_t cell_x = wrap16(cell_of(steelie->body.x));
    int32_t cell_y = wrap16(cell_of(steelie->body.y));
    uint32_t best = 0x400;
    unsigned i;

    for (i = 0; i < record->node_count; ++i) {
        uint32_t distance = cell_metric(cell_x - record->nodes[i].x,
                                        cell_y - record->nodes[i].y);
        if (distance < best) {
            best = distance;
            steelie->node = (uint8_t)i;
        }
    }
}

/* FUN_160D4. */
static void steelie_enter_return(NativeArcadeSteelie *steelie)
{
    steelie->body.state = NATIVE_ARCADE_STEELIE_RETURN;
    steelie_pick_nearest(steelie);
    steelie->steer_speed = 0x70000;
}

static const NativeArcadeBody *steelie_target(const NativeArcadeSteelie *steelie,
                                              const NativeArcadeBody *players,
                                              size_t player_count)
{
    if (steelie->target < 0 || (size_t)steelie->target >= player_count) {
        return NULL;
    }
    return &players[steelie->target];
}

/* FUN_15C46: which of the four links lands nearest the target's cell. */
static unsigned steelie_best_link(const NativeArcadeSteelie *steelie,
                                  const NativeArcadeBody *players,
                                  size_t player_count)
{
    const SteelieRecord *record = steelie_record(steelie);
    const SteelieNode *node = &record->nodes[steelie->node];
    const NativeArcadeBody *target =
        steelie_target(steelie, players, player_count);
    uint32_t best = 0x800;
    unsigned best_link = 0;
    unsigned link;

    if (target == NULL) {
        return 0;
    }
    for (link = 0; link < 4; ++link) {
        const SteelieNode *to = &record->nodes[node->links[link]];
        uint32_t distance = cell_metric(wrap16(cell_of(target->x)) - to->x,
                                        wrap16(cell_of(target->y)) - to->y);
        if (distance < best) {
            best = distance;
            best_link = link;
        }
    }
    return best_link;
}

/* FUN_15E24: state from the players, then speed and next node. */
static void steelie_choose(NativeArcadeSteelie *steelie,
                           bool arrived,
                           const NativeArcadeBody *players,
                           size_t player_count)
{
    NativeArcadeBody *body = &steelie->body;
    uint8_t old_state = body->state;
    const NativeArcadeBody *chosen = NULL;
    size_t eligible = 0;
    size_t p;
    bool chase = false;
    bool seek = false;

    for (p = 0; p < player_count; ++p) {
        const NativeArcadeBody *player = &players[p];
        if (player->active == NATIVE_ARCADE_BODY_LIVE &&
            body->layer == player->layer &&
            player->support != NATIVE_ARCADE_SUPPORT_AIRBORNE &&
            player_can_be_targeted(player)) {
            ++eligible;
            chosen = player;
        }
    }
    if (chosen != NULL) {
        uint32_t metric;

        if (player_count == 2 && eligible == 2) {
            chosen = second_player_leads(&players[0], &players[1]) ? &players[1]
                                                                   : &players[0];
        }
        metric = metric_between(sub32(chosen->x, body->x),
                                sub32(chosen->y, body->y));
        steelie->target = (int16_t)chosen->index;
        chase = metric < STEELIE_CHASE_METRIC &&
                (steelie->timer != 0 || body->layer == 7 || body->layer == 9) &&
                body->support == NATIVE_ARCADE_SUPPORT_GROUNDED;
        seek = !chase && steelie->timer != 0;
    }
    if (chase) {
        body->state = NATIVE_ARCADE_STEELIE_CHASE;
    } else if (seek) {
        body->state = NATIVE_ARCADE_STEELIE_SEEK;
    } else if (body->state != NATIVE_ARCADE_STEELIE_RETURN) {
        body->state = NATIVE_ARCADE_STEELIE_PATROL;
    }

    if (body->state != old_state) {
        /* $15F74: any change away from chase returns to the nearest node. */
        if (old_state == NATIVE_ARCADE_STEELIE_CHASE) {
            steelie_enter_return(steelie);
        } else {
            arrived = true;
        }
    }
    if (arrived) {
        const SteelieRecord *record = steelie_record(steelie);
        switch (body->state) {
        case NATIVE_ARCADE_STEELIE_CHASE:
            steelie->steer_speed = 0xC0000;
            break;
        case NATIVE_ARCADE_STEELIE_SEEK:
            steelie->steer_speed = 0x80000;
            steelie->node = record->nodes[steelie->node].links[
                steelie_best_link(steelie, players, player_count)];
            break;
        case NATIVE_ARCADE_STEELIE_PATROL:
            steelie->steer_speed = 0x70000;
            steelie->node = record->nodes[steelie->node].links[0];
            break;
        case NATIVE_ARCADE_STEELIE_RETURN:
            steelie->steer_speed = 0x70000;
            break;
        default:
            steelie->steer_speed = 0;
            break;
        }
    }
}

/* FUN_15DB6. */
static void steelie_update_goal(NativeArcadeSteelie *steelie,
                                const NativeArcadeBody *players,
                                size_t player_count)
{
    const SteelieNode *node = &steelie_record(steelie)->nodes[steelie->node];
    NativeArcadeBody *body = &steelie->body;
    bool arrived = false;

    if (node->x == cell_of(body->x) && node->y == cell_of(body->y)) {
        if (body->state == NATIVE_ARCADE_STEELIE_RETURN) {
            body->state = NATIVE_ARCADE_STEELIE_PATROL;
        }
        arrived = true;
    }
    if (body->state == NATIVE_ARCADE_STEELIE_RETURN) {
        steelie_pick_nearest(steelie);
    } else {
        steelie_choose(steelie, arrived, players, player_count);
    }
}

/* FUN_182BA. */
static void steelie_steer(NativeArcadeSteelie *steelie,
                          const NativeArcadeBody *players,
                          size_t player_count)
{
    NativeArcadeBody *body = &steelie->body;
    ArcadePlanarBody planar;

    steelie_update_goal(steelie, players, player_count);

    if (body->support == NATIVE_ARCADE_SUPPORT_AIRBORNE) {
        body->velocity_z = add32(body->velocity_z, -ARCADE_PHYSICS_GRAVITY_STEP);
        if (body->velocity_z < -ARCADE_PHYSICS_TERMINAL_FALL_SPEED) {
            body->velocity_z = -ARCADE_PHYSICS_TERMINAL_FALL_SPEED;
        }
    } else {
        const NativeArcadeBody *target =
            steelie_target(steelie, players, player_count);
        const SteelieNode *node = &steelie_record(steelie)->nodes[steelie->node];
        int32_t dx;
        int32_t dy;
        uint32_t metric;
        int32_t direction_x = 0;
        int32_t direction_y = 0;
        int32_t speed;
        int32_t force_x;
        int32_t force_y;

        if (body->state == NATIVE_ARCADE_STEELIE_CHASE && target != NULL &&
            target->active == NATIVE_ARCADE_BODY_LIVE &&
            body->layer == target->layer && player_can_be_targeted(target)) {
            dx = sub32(target->x, body->x);
            dy = sub32(target->y, body->y);
        } else {
            dx = sub32(cell_center(node->x), body->x);
            dy = sub32(cell_center(node->y), body->y);
        }
        metric = metric_between(dx, dy);
        if (metric != 0) {
            direction_x = divs_word(dx, metric);
            direction_y = divs_word(dy, metric);
        }
        if ((metric & 0xFFFFu) < STEELIE_SLOW_METRIC) {
            steelie->steer_speed = 0x10000;
        }
        speed = wrap16(asr32(steelie->steer_speed, 8));
        force_x = asr32(sub32(asr32(speed * direction_x, 4), body->velocity_x), 5);
        force_y = asr32(sub32(asr32(speed * direction_y, 4), body->velocity_y), 5);
        /*
         * The ROM scales this force for state 0x24 here (0x183E2), but
         * FUN_15E24 above has already overwritten that state, so it never runs.
         */
        body->velocity_x = add32(body->velocity_x, force_x);
        body->velocity_y = add32(body->velocity_y, force_y);
    }

    memset(&planar, 0, sizeof(planar));
    planar.velocity_x = body->velocity_x;
    planar.velocity_y = body->velocity_y;
    arcade_physics_cap_velocity(&planar, body->state);
    body->velocity_x = planar.velocity_x;
    body->velocity_y = planar.velocity_y;
}

/* FUN_25FC2 for a dying Steelie: frame every 2 bodies, sound on frame 9. */
static void steelie_shatter_body(NativeArcadeSteelie *steelie,
                                 size_t slot,
                                 NativeArcadeActorEvents *events)
{
    if (++steelie->shatter_tick < 2) {
        return;
    }
    steelie->shatter_tick = 0;
    ++steelie->shatter_frame;
    if (steelie->shatter_frame == STEELIE_SHATTER_SOUND_FRAME) {
        push_sound(events, SOUND_SHATTER_FRAME);
    }
    if (steelie->shatter_frame >= STEELIE_SHATTER_FRAMES) {
        steelie->body.active = NATIVE_ARCADE_BODY_ABSENT;
        push_event(events, NATIVE_ARCADE_ACTOR_EVENT_STEELIE_DESPAWN,
                   (unsigned)slot, 0);
    }
}

/* FUN_25BAE(body, 2), shared by marble and Steelie. */
static void body_start_shatter(NativeArcadeBody *body,
                               NativeArcadeActorEvents *events)
{
    body->velocity_x = 0;
    body->velocity_y = 0;
    /* 0x25BC0: ROM only, not observed live. */
    if (body->state == NATIVE_ARCADE_MARBLE_STATE_6) {
        body->active = NATIVE_ARCADE_BODY_STATE_3;
    }
    push_sound(events, SOUND_SHATTER);
    body->counter_56 = 2;
    body->state = NATIVE_ARCADE_MARBLE_SHATTERING;
}

static void steelie_start_shatter(NativeArcadeSteelie *steelie,
                                  size_t slot,
                                  NativeArcadeActorEvents *events)
{
    steelie->shatter_tick = 0;
    steelie->shatter_frame = 0;
    body_start_shatter(&steelie->body, events);
    push_event(events, NATIVE_ARCADE_ACTOR_EVENT_STEELIE_SHATTER,
               (unsigned)slot, 0);
}

bool native_arcade_steelie_think(NativeArcadeActors *actors,
                                 size_t slot,
                                 const NativeArcadeBody *players,
                                 size_t player_count,
                                 NativeArcadeActorEvents *events)
{
    NativeArcadeSteelie *steelie;
    NativeArcadeBody *body;

    if (!actors_usable(actors) || !players_usable(players, player_count) ||
        slot >= NATIVE_ARCADE_STEELIE_SLOTS) {
        return false;
    }
    steelie = &actors->steelies[slot];
    body = &steelie->body;
    if (body->active == NATIVE_ARCADE_BODY_ABSENT) {
        return false;
    }
    if (steelie->timer > 0) {
        --steelie->timer;
        if (steelie->timer == 0 &&
            (body->state == NATIVE_ARCADE_STEELIE_CHASE ||
             body->state == NATIVE_ARCADE_STEELIE_SEEK)) {
            steelie_enter_return(steelie);
        }
    }
    if (body->state == NATIVE_ARCADE_STEELIE_STUNNED) {
        if (body->counter_56 != 0) {
            body->counter_56 = wrap8(body->counter_56 - 1);
        }
        if (body->counter_56 == 0) {
            steelie_enter_return(steelie);
        }
    } else if (body->active == NATIVE_ARCADE_BODY_DYING) {
        steelie_shatter_body(steelie, slot, events);
        return false;
    }
    if (body->support == NATIVE_ARCADE_SUPPORT_GROUNDED) {
        body->last_ground_z = body->z;
    }
    steelie_steer(steelie, players, player_count);
    return true;
}

/* FUN_15BD0. */
static void steelie_remove(NativeArcadeActors *actors,
                           size_t slot,
                           bool award,
                           bool remove,
                           const NativeArcadeBody *players,
                           size_t player_count,
                           NativeArcadeActorEvents *events)
{
    if (remove) {
        actors->steelies[slot].body.active = NATIVE_ARCADE_BODY_ABSENT;
        push_event(events, NATIVE_ARCADE_ACTOR_EVENT_STEELIE_DESPAWN,
                   (unsigned)slot, 0);
    }
    if (award) {
        size_t p;
        for (p = 0; p < player_count; ++p) {
            if (players[p].active != NATIVE_ARCADE_BODY_ABSENT &&
                players[p].active != NATIVE_ARCADE_BODY_DYING) {
                push_event(events, NATIVE_ARCADE_ACTOR_EVENT_AWARD,
                           players[p].index, AWARD_STEELIE);
            }
        }
    }
}

bool native_arcade_steelie_remove(NativeArcadeActors *actors,
                                  size_t slot,
                                  bool award,
                                  bool remove,
                                  const NativeArcadeBody *players,
                                  size_t player_count,
                                  NativeArcadeActorEvents *events)
{
    if (!actors_usable(actors) || !players_usable(players, player_count) ||
        slot >= NATIVE_ARCADE_STEELIE_SLOTS) {
        return false;
    }
    steelie_remove(actors, slot, award, remove, players, player_count, events);
    return true;
}

bool native_arcade_steelie_check_fall(NativeArcadeActors *actors,
                                      size_t slot,
                                      const NativeArcadeBody *players,
                                      size_t player_count,
                                      NativeArcadeActorEvents *events)
{
    const NativeArcadeBody *body;

    if (!actors_usable(actors) || !players_usable(players, player_count) ||
        slot >= NATIVE_ARCADE_STEELIE_SLOTS) {
        return false;
    }
    body = &actors->steelies[slot].body;
    if (body->active == NATIVE_ARCADE_BODY_ABSENT ||
        body->support != NATIVE_ARCADE_SUPPORT_AIRBORNE ||
        sub32(body->last_ground_z, body->z) <= 0x800000) {
        return false;
    }
    steelie_remove(actors, slot, true, true, players, player_count, events);
    return true;
}

bool native_arcade_steelie_landed(NativeArcadeActors *actors,
                                  size_t slot,
                                  int16_t severity,
                                  const NativeArcadeBody *players,
                                  size_t player_count,
                                  NativeArcadeActorEvents *events)
{
    NativeArcadeSteelie *steelie;
    NativeArcadeBody *body;
    int counter;

    if (!actors_usable(actors) || !players_usable(players, player_count) ||
        slot >= NATIVE_ARCADE_STEELIE_SLOTS) {
        return false;
    }
    steelie = &actors->steelies[slot];
    body = &steelie->body;
    if (body->active == NATIVE_ARCADE_BODY_ABSENT) {
        return false;
    }
    body->state = NATIVE_ARCADE_STEELIE_STUNNED;
    counter = body->counter_57 + severity;
    if (counter > 0x7F) {
        counter = 0x7F;
    }
    body->counter_57 = wrap8(counter);
    body->counter_56 = wrap8(body->counter_56 + severity);
    if (body->counter_56 > 0x50 || severity > 0x1F) {
        steelie_remove(actors, slot, true, false, players, player_count, events);
        body->active = NATIVE_ARCADE_BODY_DYING;
        steelie_start_shatter(steelie, slot, events);
    }
    return true;
}

static int contact_separation_at(int32_t velocity)
{
    uint32_t index = abs32(high_word(velocity));
    if (index >= sizeof(contact_separation)) {
        index = sizeof(contact_separation) - 1;
    }
    return contact_separation[index];
}

/* Signed separation impulse along one axis, for the body at own against other. */
static int32_t contact_impulse(int32_t velocity,
                               bool mixed,
                               int32_t own,
                               int32_t other)
{
    int32_t impulse = shl32(contact_separation_at(velocity), 12);
    if (mixed) {
        impulse = shl32(impulse, 2);
    }
    return own > other ? sub32(0, impulse) : impulse;
}

static void steelie_on_hit(NativeArcadeSteelie *steelie)
{
    if (steelie->timer == -1) {
        steelie->timer = STEELIE_HIT_TIMER;
    }
    steelie->body.counter_56 =
        wrap8(steelie->body.counter_56 + STEELIE_HIT_COUNTER);
    /* The arcade writes the stunned state first; FUN_160D4 overwrites it. */
    steelie_enter_return(steelie);
}

/* The Steelie slot of an embedded body, or the slot count for a player. */
static size_t steelie_slot_of(const NativeArcadeActors *actors,
                              const NativeArcadeBody *body)
{
    size_t slot;
    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        if (body == &actors->steelies[slot].body) {
            return slot;
        }
    }
    return NATIVE_ARCADE_STEELIE_SLOTS;
}

bool native_arcade_marble_contact(NativeArcadeActors *actors,
                                  NativeArcadeBody *mover,
                                  NativeArcadeBody *players,
                                  size_t player_count,
                                  NativeArcadeActorEvents *events)
{
    /* The table at 0x24AC6, in order. Steelies only on races 1, 3 and 5. */
    NativeArcadeBody *others[NATIVE_ARCADE_PLAYER_SLOTS + NATIVE_ARCADE_STEELIE_SLOTS];
    size_t other_count = 0;
    size_t mover_slot;
    bool mover_is_player;
    int mover_x;
    int mover_y;
    int mover_z;
    bool hit = false;
    size_t i;

    if (!actors_usable(actors) || !players_usable(players, player_count) ||
        mover == NULL) {
        return false;
    }
    mover_slot = steelie_slot_of(actors, mover);
    mover_is_player = mover_slot == NATIVE_ARCADE_STEELIE_SLOTS;
    if (mover_is_player) {
        bool known = false;
        for (i = 0; i < player_count; ++i) {
            known = known || mover == &players[i];
        }
        if (!known) {
            return false;
        }
    }
    mover_x = high_word(mover->x);
    mover_y = high_word(mover->y);
    mover_z = high_word(mover->z);

    for (i = 0; i < player_count; ++i) {
        others[other_count++] = &players[i];
    }
    if (actors->race == NATIVE_ARCADE_RACE_BEGINNER) {
        for (i = 0; i < NATIVE_ARCADE_STEELIE_SLOTS; ++i) {
            others[other_count++] = &actors->steelies[i].body;
        }
    }

    for (i = 0; i < other_count; ++i) {
        NativeArcadeBody *other = others[i];
        size_t other_slot;
        bool other_is_player;
        bool mixed;
        int dx;
        int dy;
        int dz;
        int32_t temp;

        if (other == mover || other->active != NATIVE_ARCADE_BODY_LIVE) {
            continue;
        }
        dx = mover_x - high_word(other->x);
        dy = mover_y - high_word(other->y);
        dz = mover_z - high_word(other->z);
        if (dx < -7 || dx > 7 || dy < -7 || dy > 7 || dz < -14 || dz > 14) {
            continue;
        }
        if (other->state == NATIVE_ARCADE_MARBLE_RESPAWNING ||
            other->state == NATIVE_ARCADE_MARBLE_SHATTERING ||
            other->state == NATIVE_ARCADE_MARBLE_STATE_0B ||
            mover->surface_tag == SURFACE_TAG_NO_CONTACT) {
            continue;
        }
        if (octagon(abs32(dx) << 4, abs32(dy) << 4) >= 0x70) {
            continue;
        }
        hit = true;
        other_slot = steelie_slot_of(actors, other);
        other_is_player = other_slot == NATIVE_ARCADE_STEELIE_SLOTS;
        mixed = mover_is_player != other_is_player;

        mover->x = mover->previous_x;
        mover->y = mover->previous_y;
        mover->z = mover->previous_z;

        /* Swap the two bodies' vx, then their vy. */
        temp = mover->velocity_x;
        mover->velocity_x = other->velocity_x;
        other->velocity_x = temp;
        temp = mover->velocity_y;
        mover->velocity_y = other->velocity_y;
        other->velocity_y = temp;

        mover->velocity_x = sub32(
            mover->velocity_x,
            contact_impulse(mover->velocity_x, mixed, mover->x, other->x));
        mover->velocity_y = sub32(
            mover->velocity_y,
            contact_impulse(mover->velocity_y, mixed, mover->y, other->y));
        other->velocity_x = add32(
            other->velocity_x,
            contact_impulse(other->velocity_x, mixed, mover->x, other->x));
        other->velocity_y = add32(
            other->velocity_y,
            contact_impulse(other->velocity_y, mixed, mover->y, other->y));

        if (!mover_is_player) {
            steelie_on_hit(&actors->steelies[mover_slot]);
        }
        if (!other_is_player) {
            steelie_on_hit(&actors->steelies[other_slot]);
        }
        push_sound(events, mover_is_player && other_is_player
                               ? SOUND_PLAYERS_CONTACT
                               : SOUND_STEELIE_CONTACT);

        if (dz >= 0 && mover->support != NATIVE_ARCADE_SUPPORT_GROUNDED) {
            if (other_is_player) {
                push_reset_sounds(events);
                body_start_shatter(other, events);
                push_event(events, NATIVE_ARCADE_ACTOR_EVENT_MARBLE_SHATTER,
                           other->index, 0);
            } else {
                steelie_remove(actors, other_slot, true, false, players,
                               player_count, events);
                other->active = NATIVE_ARCADE_BODY_DYING;
                steelie_start_shatter(&actors->steelies[other_slot], other_slot,
                                      events);
            }
        }
    }
    return hit;
}

/* ---- Streaming ---- */

static bool stream_enters(int8_t old_index,
                          int8_t new_index,
                          int8_t window_min,
                          int8_t window_max)
{
    return (new_index == window_min || new_index == window_max) &&
           (old_index < window_min || old_index > window_max);
}

static bool stream_leaves(int8_t old_index,
                          int8_t new_index,
                          int16_t window_min,
                          int16_t window_max)
{
    return (old_index == window_min && new_index < window_min) ||
           (old_index == window_max && new_index > window_max);
}

static void stream_steelies(NativeArcadeActors *actors,
                            int8_t old_index,
                            int8_t new_index,
                            NativeArcadeActorEvents *events)
{
    size_t r;
    size_t slot;

    for (r = 0; r < STEELIE_RECORD_COUNT; ++r) {
        const SteelieRecord *record = &beginner_steelies[r];
        NativeArcadeSteelie *free_slot = NULL;
        NativeArcadeBody *body;
        size_t free_index = 0;
        bool live = false;

        /* FUN_1599A: the highest free slot; none ends the whole scan. */
        for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
            if (actors->steelies[slot].body.active == NATIVE_ARCADE_BODY_ABSENT) {
                free_slot = &actors->steelies[slot];
                free_index = slot;
            }
        }
        if (free_slot == NULL) {
            break;
        }
        for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
            if (actors->steelies[slot].body.active != NATIVE_ARCADE_BODY_ABSENT &&
                actors->steelies[slot].graph == r) {
                live = true;
            }
        }
        if (live || !stream_enters(old_index, new_index, record->window_min,
                                   record->window_max)) {
            continue;
        }
        body = &free_slot->body;
        free_slot->graph = (uint8_t)r;
        free_slot->node = 0;
        free_slot->window_min = record->window_min;
        free_slot->window_max = record->despawn_max;
        body->x = cell_center(record->nodes[0].x);
        body->y = cell_center(record->nodes[0].y);
        body->z = ground_at(actors, body->x, body->y);
        body->velocity_x = 0;
        body->velocity_y = 0;
        body->layer = record->layer;
        body->active = NATIVE_ARCADE_BODY_LIVE;
        body->support = NATIVE_ARCADE_SUPPORT_GROUNDED;
        body->state = NATIVE_ARCADE_STEELIE_PATROL;
        body->counter_56 = 0;
        body->surface_tag = 0;
        free_slot->timer = -1;
        push_event(events, NATIVE_ARCADE_ACTOR_EVENT_STEELIE_SPAWN,
                   (unsigned)free_index, 0);
    }

    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        NativeArcadeSteelie *steelie = &actors->steelies[slot];
        if (steelie->body.active != NATIVE_ARCADE_BODY_ABSENT &&
            stream_leaves(old_index, new_index, steelie->window_min,
                          steelie->window_max)) {
            steelie_remove(actors, slot, false, true, NULL, 0, events);
        }
    }
}

static void stream_slinkies(NativeArcadeActors *actors,
                            int8_t old_index,
                            int8_t new_index,
                            NativeArcadeActorEvents *events)
{
    size_t r;
    size_t slot;

    for (r = 0; r < SLINKY_RECORD_COUNT; ++r) {
        const SlinkyRecord *record = &beginner_slinkies[r];
        NativeArcadeSlinky *free_slot = NULL;
        size_t free_index = 0;
        bool live = false;

        /* FUN_14BCE: the highest free slot; none ends the whole scan. */
        for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
            if (actors->slinkies[slot].active == 0) {
                free_slot = &actors->slinkies[slot];
                free_index = slot;
            }
        }
        if (free_slot == NULL) {
            break;
        }
        for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
            if (actors->slinkies[slot].active != 0 &&
                actors->slinkies[slot].path == r) {
                live = true;
            }
        }
        if (live || !stream_enters(old_index, new_index, record->window_min,
                                   record->window_max)) {
            continue;
        }
        free_slot->path = (uint8_t)r;
        free_slot->waypoint = 0;
        free_slot->layer = record->layer;
        free_slot->window_min = record->window_min;
        free_slot->window_max = record->window_max;
        free_slot->x = cell_center(record->waypoints[0].x);
        free_slot->y = cell_center(record->waypoints[0].y);
        free_slot->z = ground_at(actors, free_slot->x, free_slot->y);
        free_slot->velocity_x = 0;
        free_slot->velocity_y = 0;
        free_slot->active = 1;
        free_slot->state = NATIVE_ARCADE_SLINKY_PATROL;
        free_slot->anim = NATIVE_ARCADE_SLINKY_ANIM_IDLE;
        free_slot->anim_cursor = 0;
        free_slot->anim_direction = 1;
        free_slot->anim_tick = 0;
        free_slot->anim_rate = 2;
        push_event(events, NATIVE_ARCADE_ACTOR_EVENT_SLINKY_SPAWN,
                   (unsigned)free_index, 0);
    }

    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        NativeArcadeSlinky *slinky = &actors->slinkies[slot];
        if (slinky->active != 0 &&
            stream_leaves(old_index, new_index, slinky->window_min,
                          slinky->window_max)) {
            slinky->active = 0;
            push_event(events, NATIVE_ARCADE_ACTOR_EVENT_SLINKY_DESPAWN,
                       (unsigned)slot, 0);
        }
    }
}

bool native_arcade_actors_stream(NativeArcadeActors *actors,
                                 int8_t old_index,
                                 int8_t new_index,
                                 NativeArcadeActorEvents *events)
{
    if (!actors_usable(actors)) {
        return false;
    }
    if (actors->race == NATIVE_ARCADE_RACE_BEGINNER) {
        stream_steelies(actors, old_index, new_index, events);
        stream_slinkies(actors, old_index, new_index, events);
    }
    return true;
}

bool native_arcade_actors_init(NativeArcadeActors *actors,
                               unsigned race,
                               NativeArcadeGroundFn ground,
                               void *ground_context)
{
    size_t slot;

    if (actors == NULL || ground == NULL ||
        race > NATIVE_ARCADE_RACE_BEGINNER) {
        return false;
    }
    memset(actors, 0, sizeof(*actors));
    actors->race = (uint8_t)race;
    actors->ground = ground;
    actors->ground_context = ground_context;
    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        actors->steelies[slot].body.index = (uint8_t)slot;
    }
    return true;
}
