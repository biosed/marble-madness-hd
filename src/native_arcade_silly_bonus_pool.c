#include "native_arcade_silly_bonus_pool.h"

#include <string.h>

enum {
    TYPE_7 = 7,
    TYPE_8 = 8,
    TYPE_9 = 9,
    STATE_0 = 0,
    STATE_1 = 1,
    STATE_2 = 2,
    DIRECTION_STATIONARY = 16,
    POPUP_0E = 0x0e,
};

/* $24496..$244B5: sixteen big-endian row words, bit X in row Y. */
static const uint16_t forbidden_rows[16] = {
    UINT16_C(0xffff), UINT16_C(0xc739), UINT16_C(0xc399),
    UINT16_C(0xc389), UINT16_C(0xc08f), UINT16_C(0xc00f),
    UINT16_C(0xc70f), UINT16_C(0xc301), UINT16_C(0xc171),
    UINT16_C(0xc031), UINT16_C(0xc7f1), UINT16_C(0xc3f1),
    UINT16_C(0xc011), UINT16_C(0xc001), UINT16_C(0xffff),
    UINT16_C(0xffff),
};

/* $244B6..$244F5. Direction 16 is the separately handled zero vector. */
static const int16_t direction_x[16] = {
    INT16_C(0x0400), INT16_C(0x03b3), INT16_C(0x02cd), INT16_C(0x0188),
    INT16_C(0x0000), -INT16_C(0x0188), -INT16_C(0x02cd), -INT16_C(0x03b3),
    -INT16_C(0x0400), -INT16_C(0x03b3), -INT16_C(0x02cd), -INT16_C(0x0188),
    INT16_C(0x0000), INT16_C(0x0188), INT16_C(0x02cd), INT16_C(0x03b3),
};

static const int16_t direction_y[16] = {
    INT16_C(0x0000), INT16_C(0x0188), INT16_C(0x02cd), INT16_C(0x03b3),
    INT16_C(0x0400), INT16_C(0x03b3), INT16_C(0x02cd), INT16_C(0x0188),
    INT16_C(0x0000), -INT16_C(0x0188), -INT16_C(0x02cd), -INT16_C(0x03b3),
    -INT16_C(0x0400), -INT16_C(0x03b3), -INT16_C(0x02cd), -INT16_C(0x0188),
};

/*
 * Exact pointer-list words from the fifteen behavioral animation ranges,
 * concatenated by ascending ROM address. Each range includes its FFFFFFFF
 * terminator. 90 words == 360 bytes; the public hash pins the byte order.
 */
static const uint32_t animation_words[90] = {
    UINT32_C(0x2192a), UINT32_MAX,
    UINT32_C(0x2192a), UINT32_C(0x21956), UINT32_C(0x21962),
    UINT32_C(0x2196e), UINT32_MAX,
    UINT32_C(0x2192a), UINT32_C(0x2198e), UINT32_C(0x2199a),
    UINT32_C(0x219a6), UINT32_MAX,
    UINT32_C(0x2192a), UINT32_C(0x2192a), UINT32_C(0x219c6),
    UINT32_C(0x219c6), UINT32_C(0x219d2), UINT32_C(0x219de),
    UINT32_C(0x219de), UINT32_C(0x21936), UINT32_MAX,
    UINT32_C(0x2192a), UINT32_C(0x2192a), UINT32_C(0x21a0e),
    UINT32_C(0x21a0e), UINT32_C(0x21a1a), UINT32_C(0x21a26),
    UINT32_C(0x21a26), UINT32_C(0x21942), UINT32_MAX,
    UINT32_C(0x21a56), UINT32_MAX,
    UINT32_C(0x21cce), UINT32_C(0x21cfa), UINT32_C(0x21d06),
    UINT32_C(0x21d12), UINT32_C(0x21d1e), UINT32_C(0x21d2a),
    UINT32_C(0x21d36), UINT32_C(0x21d42), UINT32_MAX,
    UINT32_C(0x21cce), UINT32_C(0x21d72), UINT32_C(0x21d7e),
    UINT32_C(0x21d8a), UINT32_C(0x21d96), UINT32_C(0x21da2),
    UINT32_C(0x21dae), UINT32_C(0x21dba), UINT32_MAX,
    UINT32_C(0x21cce), UINT32_C(0x21dea), UINT32_C(0x21df6),
    UINT32_C(0x21e02), UINT32_C(0x21e0e), UINT32_C(0x21e1a),
    UINT32_C(0x21e26), UINT32_C(0x21e32), UINT32_MAX,
    UINT32_C(0x21cce), UINT32_C(0x21e62), UINT32_C(0x21e6e),
    UINT32_C(0x21e7a), UINT32_C(0x21e86), UINT32_C(0x21e92),
    UINT32_C(0x21e9e), UINT32_C(0x21eaa), UINT32_MAX,
    UINT32_C(0x21ee6), UINT32_MAX,
    UINT32_C(0x21cce), UINT32_C(0x21cee), UINT32_C(0x21cfa),
    UINT32_C(0x21cfa), UINT32_C(0x21cfa), UINT32_C(0x21cee),
    UINT32_C(0x21ce2), UINT32_C(0x21dea), UINT32_C(0x21dea),
    UINT32_C(0x21dea), UINT32_C(0x21ce2), UINT32_MAX,
    UINT32_C(0x21f42), UINT32_MAX,
    UINT32_C(0x21f4e), UINT32_C(0x21f5a), UINT32_C(0x21f66),
    UINT32_MAX,
    UINT32_C(0x21f66), UINT32_MAX,
};

typedef struct AnimationRange {
    uint32_t start;
    uint8_t word_offset;
    uint8_t word_count;
} AnimationRange;

static const AnimationRange animation_ranges[15] = {
    {UINT32_C(0x2194e), 0, 2},   {UINT32_C(0x2197a), 2, 5},
    {UINT32_C(0x219b2), 7, 5},   {UINT32_C(0x219ea), 12, 9},
    {UINT32_C(0x21a32), 21, 9},  {UINT32_C(0x21a62), 30, 2},
    {UINT32_C(0x21d4e), 32, 9},  {UINT32_C(0x21dc6), 41, 9},
    {UINT32_C(0x21e3e), 50, 9},  {UINT32_C(0x21eb6), 59, 9},
    {UINT32_C(0x21efe), 68, 2},  {UINT32_C(0x21f06), 70, 12},
    {UINT32_C(0x21f72), 82, 2},  {UINT32_C(0x21f7a), 84, 4},
    {UINT32_C(0x21f8a), 88, 2},
};

typedef struct NativeArcadeSillyBonusPlanPrivate {
    uintptr_t self_address;
    uintptr_t pool_address;
    uintptr_t registry_address;
    uintptr_t players_address;
    uintptr_t effects_address;
    uintptr_t result_address;
    uint64_t magic;
    NativeArcadeSillyBonusPool pool_before;
    NativeArcadeSillyBonusRegistry registry_before;
    NativeArcadeSillyBonusPlayers players_before;
    NativeArcadeSillyBonusEffects effects_before;
    NativeArcadeSillyBonusResult result_before;
    NativeArcadeSillyBonusPool next_pool;
    NativeArcadeSillyBonusRegistry next_registry;
    NativeArcadeSillyBonusPlayers next_players;
    NativeArcadeSillyBonusEffects next_effects;
    NativeArcadeSillyBonusResult next_result;
    uint8_t prepared;
    uint8_t reserved[7];
    uint64_t seal;
} NativeArcadeSillyBonusPlanPrivate;

static const uint64_t plan_magic = UINT64_C(0x53424f4e55533189);

_Static_assert(sizeof(NativeArcadeSillyBonusRecord) == 0x28,
               "numeric pool record must preserve its exact 0x28 stride");
_Static_assert(offsetof(NativeArcadeSillyBonusRecord, active) == 0x18,
               "record active offset must be exact");
_Static_assert(offsetof(NativeArcadeSillyBonusRecord, animation_cursor) == 0x1c,
               "record animation cursor offset must be exact");
_Static_assert(offsetof(NativeArcadeSillyBonusRecord, animation_tick) == 0x24,
               "record tail offset must be exact");
_Static_assert(sizeof(animation_words) ==
                   NATIVE_ARCADE_SILLY_BONUS_ANIMATION_BYTES,
               "animation range bytes must remain exact");
_Static_assert(sizeof(NativeArcadeSillyBonusResult) == 16,
               "result must have a padding-free object representation");
_Static_assert(sizeof(NativeArcadeSillyBonusPlanPrivate) <=
                   sizeof(NativeArcadeSillyBonusPlan),
               "opaque plan storage is too small");
_Static_assert(_Alignof(NativeArcadeSillyBonusPlanPrivate) <=
                   _Alignof(NativeArcadeSillyBonusPlan),
               "opaque plan storage is under-aligned");
_Static_assert(offsetof(NativeArcadeSillyBonusPlanPrivate, seal) +
                       sizeof(uint64_t) ==
                   sizeof(NativeArcadeSillyBonusPlanPrivate),
               "plan seal must be the final private field");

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

static uint64_t hash_bytes(uint64_t hash, const uint8_t *bytes, size_t count)
{
    size_t index;
    for (index = 0; index < count; ++index) {
        hash = hash_byte(hash, bytes[index]);
    }
    return hash;
}

static bool all_zero(const void *object, size_t size)
{
    const uint8_t *bytes = object;
    size_t index;
    for (index = 0; index < size; ++index) {
        if (bytes[index] != 0) return false;
    }
    return true;
}

static uint8_t expected_type(size_t slot)
{
    return (uint8_t)(slot < 3 ? TYPE_7 : slot < 6 ? TYPE_8 : TYPE_9);
}

static bool cursor_in_range(uint32_t cursor, size_t range_index)
{
    const AnimationRange *range = &animation_ranges[range_index];
    uint32_t byte_offset;
    if (cursor < range->start) return false;
    byte_offset = cursor - range->start;
    return (byte_offset & UINT32_C(3)) == 0 &&
           byte_offset < (uint32_t)(range->word_count - 1U) * UINT32_C(4);
}

static bool cursor_valid_for_record(const NativeArcadeSillyBonusRecord *record)
{
    size_t index;
    if (record->type == TYPE_7) {
        if (record->state != STATE_2) {
            return record->animation_cursor == UINT32_C(0x21f72);
        }
        return cursor_in_range(record->animation_cursor, 13) ||
               cursor_in_range(record->animation_cursor, 14);
    }
    if (record->type == TYPE_8) {
        if (record->state == STATE_2) {
            return record->animation_cursor == UINT32_C(0x21a62);
        }
        for (index = 0; index < 5; ++index) {
            if (cursor_in_range(record->animation_cursor, index)) return true;
        }
        return false;
    }
    if (record->type == TYPE_9) {
        if (record->state == STATE_2) {
            return record->animation_cursor == UINT32_C(0x21efe);
        }
        for (index = 6; index <= 9; ++index) {
            if (cursor_in_range(record->animation_cursor, index)) return true;
        }
        return cursor_in_range(record->animation_cursor, 11);
    }
    return false;
}

static bool direction_valid_for_record(
    const NativeArcadeSillyBonusRecord *record)
{
    if (record->direction > DIRECTION_STATIONARY) return false;
    if (record->type == TYPE_7) return true;
    return record->direction == 0 || record->direction == 4 ||
           record->direction == 8 || record->direction == 12 ||
           record->direction == DIRECTION_STATIONARY;
}

static bool pool_shape_valid(const NativeArcadeSillyBonusPool *pool)
{
    bool any_active = false;
    bool any_inactive = false;
    bool initial_types = true;
    size_t index;
    if (pool == NULL || !all_zero(pool->reserved, sizeof(pool->reserved))) {
        return false;
    }
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        const NativeArcadeSillyBonusRecord *record = &pool->records[index];
        if (record->slot != index || record->active > 1) return false;
        any_active = any_active || record->active != 0;
        any_inactive = any_inactive || record->active == 0;
        initial_types = initial_types && record->type == 0;
    }
    if (any_active && any_inactive) return false;
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        const NativeArcadeSillyBonusRecord *record = &pool->records[index];
        if (initial_types) {
            NativeArcadeSillyBonusRecord initial = {0};
            initial.slot = (uint8_t)index;
            if (memcmp(record, &initial, sizeof(initial)) != 0) return false;
        } else if (record->type != expected_type(index) || record->state > 2 ||
                   !direction_valid_for_record(record) ||
                   !cursor_valid_for_record(record) ||
                   record->retained_velocity_z != 0 ||
                   record->z != INT32_C(0x3f6e0000)) {
            return false;
        }
    }
    return !any_active || !initial_types;
}

static uint64_t pool_identity(const NativeArcadeSillyBonusPool *pool)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    hash = hash_u16(hash, pool->rng);
    hash = hash_bytes(hash, pool->reserved, sizeof(pool->reserved));
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        const NativeArcadeSillyBonusRecord *record = &pool->records[index];
        hash = hash_u32(hash, (uint32_t)record->velocity_x);
        hash = hash_u32(hash, (uint32_t)record->velocity_y);
        hash = hash_u32(hash, (uint32_t)record->retained_velocity_z);
        hash = hash_u32(hash, (uint32_t)record->x);
        hash = hash_u32(hash, (uint32_t)record->y);
        hash = hash_u32(hash, (uint32_t)record->z);
        hash = hash_byte(hash, record->active);
        hash = hash_byte(hash, record->slot);
        hash = hash_byte(hash, record->state);
        hash = hash_byte(hash, record->four_step_counter);
        hash = hash_u32(hash, record->animation_cursor);
        hash = hash_u32(hash, record->packed_screen);
        hash = hash_byte(hash, record->animation_tick);
        hash = hash_byte(hash, record->type);
        hash = hash_byte(hash, record->direction);
        hash = hash_byte(hash, record->retained_27);
    }
    return hash;
}

bool native_arcade_silly_bonus_pool_valid(
    const NativeArcadeSillyBonusPool *pool)
{
    return pool_shape_valid(pool) && pool->identity != 0 &&
           pool->identity == pool_identity(pool);
}

bool native_arcade_silly_bonus_pool_reseal(
    NativeArcadeSillyBonusPool *pool)
{
    uint64_t identity;
    if (!pool_shape_valid(pool)) return false;
    identity = pool_identity(pool);
    if (identity == 0) return false;
    pool->identity = identity;
    return true;
}

void native_arcade_silly_bonus_pool_init(
    NativeArcadeSillyBonusPool *pool, uint16_t rng_seed)
{
    size_t index;
    if (pool == NULL) return;
    memset(pool, 0, sizeof(*pool));
    pool->rng = rng_seed;
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        pool->records[index].slot = (uint8_t)index;
    }
    (void)native_arcade_silly_bonus_pool_reseal(pool);
}

static bool registry_shape_valid(
    const NativeArcadeSillyBonusRegistry *registry)
{
    size_t first;
    size_t second;
    if (registry == NULL ||
        registry->count > NATIVE_ARCADE_SILLY_BONUS_REGISTRY_CAPACITY ||
        !all_zero(registry->reserved, sizeof(registry->reserved))) {
        return false;
    }
    for (first = 0; first < registry->count; ++first) {
        for (second = first + 1; second < registry->count; ++second) {
            if (registry->entries[first].type ==
                    registry->entries[second].type &&
                registry->entries[first].slot ==
                    registry->entries[second].slot) {
                return false;
            }
        }
    }
    return all_zero(&registry->entries[registry->count],
                    (NATIVE_ARCADE_SILLY_BONUS_REGISTRY_CAPACITY -
                     registry->count) * sizeof(registry->entries[0]));
}

static uint64_t registry_identity(
    const NativeArcadeSillyBonusRegistry *registry)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    hash = hash_byte(hash, registry->count);
    hash = hash_bytes(hash, registry->reserved, sizeof(registry->reserved));
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_REGISTRY_CAPACITY;
         ++index) {
        hash = hash_byte(hash, registry->entries[index].type);
        hash = hash_byte(hash, registry->entries[index].slot);
    }
    return hash;
}

bool native_arcade_silly_bonus_registry_valid(
    const NativeArcadeSillyBonusRegistry *registry)
{
    return registry_shape_valid(registry) && registry->identity != 0 &&
           registry->identity == registry_identity(registry);
}

bool native_arcade_silly_bonus_registry_reseal(
    NativeArcadeSillyBonusRegistry *registry)
{
    uint64_t identity;
    if (!registry_shape_valid(registry)) return false;
    identity = registry_identity(registry);
    if (identity == 0) return false;
    registry->identity = identity;
    return true;
}

void native_arcade_silly_bonus_registry_init(
    NativeArcadeSillyBonusRegistry *registry)
{
    if (registry == NULL) return;
    memset(registry, 0, sizeof(*registry));
    (void)native_arcade_silly_bonus_registry_reseal(registry);
}

static bool player_shape_valid(const NativeArcadeSillyBonusPlayers *players)
{
    size_t index;
    if (players == NULL || players->count == 0 ||
        players->count > NATIVE_ARCADE_SILLY_BONUS_PLAYER_SLOTS ||
        !all_zero(players->reserved, sizeof(players->reserved))) {
        return false;
    }
    for (index = 0; index < players->count; ++index) {
        const NativeArcadeSillyBonusPlayer *player = &players->items[index];
        if (player->active > 1 || player->score_dirty > 1 ||
            !all_zero(player->reserved, sizeof(player->reserved))) {
            return false;
        }
    }
    return all_zero(&players->items[players->count],
                    (NATIVE_ARCADE_SILLY_BONUS_PLAYER_SLOTS - players->count) *
                        sizeof(players->items[0]));
}

static uint64_t players_identity(const NativeArcadeSillyBonusPlayers *players)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    hash = hash_byte(hash, players->count);
    hash = hash_bytes(hash, players->reserved, sizeof(players->reserved));
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_PLAYER_SLOTS;
         ++index) {
        const NativeArcadeSillyBonusPlayer *player = &players->items[index];
        hash = hash_u32(hash, (uint32_t)player->x);
        hash = hash_u32(hash, (uint32_t)player->y);
        hash = hash_u32(hash, (uint32_t)player->z);
        hash = hash_u32(hash, player->score);
        hash = hash_u16(hash, player->timer_seconds);
        hash = hash_byte(hash, player->active);
        hash = hash_byte(hash, player->layer);
        hash = hash_byte(hash, player->score_dirty);
        hash = hash_byte(hash, player->popup_code);
        hash = hash_bytes(hash, player->reserved, sizeof(player->reserved));
    }
    return hash;
}

bool native_arcade_silly_bonus_players_valid(
    const NativeArcadeSillyBonusPlayers *players)
{
    return player_shape_valid(players) && players->identity != 0 &&
           players->identity == players_identity(players);
}

bool native_arcade_silly_bonus_players_reseal(
    NativeArcadeSillyBonusPlayers *players)
{
    uint64_t identity;
    if (!player_shape_valid(players)) return false;
    identity = players_identity(players);
    if (identity == 0) return false;
    players->identity = identity;
    return true;
}

void native_arcade_silly_bonus_players_init(
    NativeArcadeSillyBonusPlayers *players, uint8_t player_count)
{
    if (players == NULL) return;
    memset(players, 0, sizeof(*players));
    players->count = player_count;
    (void)native_arcade_silly_bonus_players_reseal(players);
}

static bool effect_semantic_valid(const NativeArcadeSillyBonusEffect *effect)
{
    uint8_t expected_raw;
    if (effect->sequence == 0 ||
        effect->effect_type > NATIVE_ARCADE_SILLY_BONUS_EFFECT_SCORE_ADD ||
        effect->player >= NATIVE_ARCADE_SILLY_BONUS_PLAYER_SLOTS ||
        effect->slot >= NATIVE_ARCADE_SILLY_BONUS_RECORDS ||
        effect->record_type < TYPE_7 || effect->record_type > TYPE_9 ||
        !all_zero(effect->reserved, sizeof(effect->reserved))) {
        return false;
    }
    expected_raw = effect->record_type == TYPE_9
                       ? UINT8_C(0x5c)
                       : effect->record_type == TYPE_7 ? UINT8_C(0x5b)
                                                       : UINT8_C(0x5a);
    switch (effect->effect_type) {
    case NATIVE_ARCADE_SILLY_BONUS_EFFECT_RAW_COMMAND:
        return effect->raw_command == expected_raw && effect->value == 0;
    case NATIVE_ARCADE_SILLY_BONUS_EFFECT_TIME_ADD:
        return effect->raw_command == 0 && effect->value == 3;
    case NATIVE_ARCADE_SILLY_BONUS_EFFECT_POPUP:
        return effect->raw_command == 0 && effect->value == POPUP_0E;
    case NATIVE_ARCADE_SILLY_BONUS_EFFECT_SCORE_ADD:
        return effect->raw_command == 0 && effect->value == 500;
    default:
        return false;
    }
}

static bool effects_shape_valid(const NativeArcadeSillyBonusEffects *effects)
{
    uint64_t first_sequence;
    size_t index;
    if (effects == NULL ||
        effects->capacity > NATIVE_ARCADE_SILLY_BONUS_EFFECT_CAPACITY ||
        effects->count > effects->capacity ||
        !all_zero(effects->reserved, sizeof(effects->reserved))) {
        return false;
    }
    if (effects->count != 0) {
        if (effects->last_sequence < effects->count) return false;
        first_sequence = effects->last_sequence - effects->count + 1;
        for (index = 0; index < effects->count; ++index) {
            if (!effect_semantic_valid(&effects->items[index]) ||
                effects->items[index].sequence != first_sequence + index) {
                return false;
            }
        }
    }
    return all_zero(&effects->items[effects->count],
                    (NATIVE_ARCADE_SILLY_BONUS_EFFECT_CAPACITY -
                     effects->count) * sizeof(effects->items[0]));
}

static uint64_t effects_identity(const NativeArcadeSillyBonusEffects *effects)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    hash = hash_u64(hash, effects->last_sequence);
    hash = hash_byte(hash, effects->capacity);
    hash = hash_byte(hash, effects->count);
    hash = hash_bytes(hash, effects->reserved, sizeof(effects->reserved));
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_EFFECT_CAPACITY;
         ++index) {
        const NativeArcadeSillyBonusEffect *effect = &effects->items[index];
        hash = hash_u64(hash, effect->sequence);
        hash = hash_u32(hash, effect->value);
        hash = hash_byte(hash, effect->effect_type);
        hash = hash_byte(hash, effect->player);
        hash = hash_byte(hash, effect->slot);
        hash = hash_byte(hash, effect->record_type);
        hash = hash_byte(hash, effect->raw_command);
        hash = hash_bytes(hash, effect->reserved, sizeof(effect->reserved));
    }
    return hash;
}

bool native_arcade_silly_bonus_effects_valid(
    const NativeArcadeSillyBonusEffects *effects)
{
    return effects_shape_valid(effects) && effects->identity != 0 &&
           effects->identity == effects_identity(effects);
}

bool native_arcade_silly_bonus_effects_reseal(
    NativeArcadeSillyBonusEffects *effects)
{
    uint64_t identity;
    if (!effects_shape_valid(effects)) return false;
    identity = effects_identity(effects);
    if (identity == 0) return false;
    effects->identity = identity;
    return true;
}

void native_arcade_silly_bonus_effects_init(
    NativeArcadeSillyBonusEffects *effects, uint8_t capacity,
    uint64_t last_sequence)
{
    if (effects == NULL) return;
    memset(effects, 0, sizeof(*effects));
    effects->capacity = capacity;
    effects->last_sequence = last_sequence;
    (void)native_arcade_silly_bonus_effects_reseal(effects);
}

static bool registry_has_pair(const NativeArcadeSillyBonusRegistry *registry,
                              uint8_t type, uint8_t slot)
{
    size_t index;
    for (index = 0; index < registry->count; ++index) {
        if (registry->entries[index].type == type &&
            registry->entries[index].slot == slot) {
            return true;
        }
    }
    return false;
}

static bool pool_registry_coherent(
    const NativeArcadeSillyBonusPool *pool,
    const NativeArcadeSillyBonusRegistry *registry)
{
    bool active = pool->records[0].active != 0;
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        if (registry_has_pair(registry, expected_type(index), (uint8_t)index) !=
            active) {
            return false;
        }
    }
    return true;
}

static int16_t high_word(int32_t value)
{
    return (int16_t)((uint32_t)value >> 16);
}

static int32_t wrap_add_i32(int32_t left, int32_t right)
{
    return (int32_t)((uint32_t)left + (uint32_t)right);
}

static uint16_t abs_word(int16_t value)
{
    if (value >= 0) return (uint16_t)value;
    return (uint16_t)(0U - (uint16_t)value);
}

static int16_t arithmetic_shift_word_3(int16_t value)
{
    int32_t wide = value;
    if (wide >= 0) return (int16_t)(wide / 8);
    return (int16_t)(-(((-wide) + 7) / 8));
}

static int16_t arithmetic_shift_word_4(int16_t value)
{
    int32_t wide = value;
    if (wide >= 0) return (int16_t)(wide / 16);
    return (int16_t)(-(((-wide) + 15) / 16));
}

static int32_t arithmetic_shift_long_1(int32_t value)
{
    if (value >= 0) return value / 2;
    return -(((-value) + 1) / 2);
}

static uint16_t advance_rng(uint16_t seed)
{
    uint8_t mixed = (uint8_t)((seed >> 8) ^ (seed & UINT16_C(0x00ff)));
    uint16_t bit;
    if (mixed == 0) mixed = UINT8_C(0x40);
    bit = (mixed & UINT8_C(0x40)) != 0 ? UINT16_C(1) : UINT16_C(0);
    return (uint16_t)((uint16_t)(seed << 1) | bit);
}

uint16_t native_arcade_silly_bonus_bounded_rng(uint16_t *rng_state,
                                                uint16_t bound)
{
    uint16_t shifted_bound = bound;
    uint16_t result_mask = 0;
    uint16_t result;

    /*
     * $13A98 advances once for every right shift needed to clear the bound.
     * Its ROL.L on an initial $FFFF0000 builds the low-word mask here.
     * The zero-bound case still performs the loop once, then returns the
     * advanced state without the mask/reduction pass.
     */
    do {
        *rng_state = advance_rng(*rng_state);
        result_mask = (uint16_t)((uint16_t)(result_mask << 1) | UINT16_C(1));
        shifted_bound = (uint16_t)(shifted_bound >> 1);
    } while (shifted_bound != 0);

    if (bound == 0) return *rng_state;
    result = (uint16_t)(*rng_state & result_mask);
    while (result >= bound) result = (uint16_t)(result - bound);
    return result;
}

static bool position_forbidden(const NativeArcadeSillyBonusPool *pool,
                               size_t subject)
{
    const NativeArcadeSillyBonusRecord *record = &pool->records[subject];
    int16_t x = high_word(record->x);
    int16_t y = high_word(record->y);
    int8_t cell_x;
    int8_t cell_y;
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        const NativeArcadeSillyBonusRecord *other = &pool->records[index];
        int16_t delta_x;
        int16_t delta_y;
        if (index == subject || other->active == 0 || other->state == STATE_2) {
            continue;
        }
        delta_x = (int16_t)((uint16_t)high_word(other->x) - (uint16_t)x);
        delta_y = (int16_t)((uint16_t)high_word(other->y) - (uint16_t)y);
        if (abs_word(delta_x) < 12 && abs_word(delta_y) < 12) return true;
    }
    cell_x = (int8_t)(uint8_t)(
        (uint8_t)arithmetic_shift_word_3(x) - UINT8_C(0x59));
    cell_y = (int8_t)(uint8_t)(
        (uint8_t)arithmetic_shift_word_3(y) - UINT8_C(0x5a));
    if (cell_x < 0 || cell_x > 15 || cell_y < 0 || cell_y > 15) {
        return true;
    }
    return (forbidden_rows[(size_t)cell_y] &
            (uint16_t)(UINT16_C(1) << (unsigned)cell_x)) != 0;
}

static void apply_direction(NativeArcadeSillyBonusRecord *record)
{
    int32_t full_x;
    int32_t full_y;
    if (record->direction == DIRECTION_STATIONARY) {
        record->velocity_x = 0;
        record->velocity_y = 0;
        return;
    }
    full_x = (int32_t)direction_x[record->direction] * INT32_C(256);
    full_y = (int32_t)direction_y[record->direction] * INT32_C(256);
    record->x = wrap_add_i32(record->x, full_x);
    record->y = wrap_add_i32(record->y, full_y);
    if (record->type == TYPE_7) {
        record->velocity_x = full_x / 4;
        record->velocity_y = full_y / 4;
    } else {
        record->velocity_x = full_x;
        record->velocity_y = full_y;
    }
}

static void finish_direction_search(NativeArcadeSillyBonusPool *pool,
                                    size_t subject, bool target_search)
{
    NativeArcadeSillyBonusRecord *record = &pool->records[subject];
    int32_t saved_x;
    int32_t saved_y;
    uint8_t step;
    uint8_t counter;
    uint8_t original;
    uint8_t limit;
    if (record->direction == DIRECTION_STATIONARY) return;
    saved_x = record->x;
    saved_y = record->y;
    step = record->type == TYPE_7 ? UINT8_C(1) : UINT8_C(4);
    apply_direction(record);
    if (!position_forbidden(pool, subject)) {
        record->x = saved_x;
        record->y = saved_y;
        return;
    }
    original = record->direction;
    if (target_search) record->direction = (uint8_t)(record->direction - 4U);
    limit = target_search ? UINT8_C(9) : UINT8_C(12);
    for (counter = 0; counter < limit; ++counter) {
        if (record->type != TYPE_7 && (counter & UINT8_C(3)) != 0) continue;
        record->x = saved_x;
        record->y = saved_y;
        record->direction = (uint8_t)((record->direction + step) & UINT8_C(15));
        if (target_search && record->direction == original) continue;
        apply_direction(record);
        if (!position_forbidden(pool, subject)) {
            record->x = saved_x;
            record->y = saved_y;
            return;
        }
    }
    record->direction = DIRECTION_STATIONARY;
    record->velocity_x = 0;
    record->velocity_y = 0;
    record->x = saved_x;
    record->y = saved_y;
}

static void random_plan(NativeArcadeSillyBonusPool *pool, size_t subject)
{
    NativeArcadeSillyBonusRecord *record = &pool->records[subject];
    if (record->type == TYPE_7) {
        uint8_t delta =
            (uint8_t)native_arcade_silly_bonus_bounded_rng(&pool->rng, 5);
        record->direction =
            (uint8_t)((record->direction + delta - 2U) & UINT8_C(15));
    } else {
        uint8_t axis = record->velocity_x == 0 ? UINT8_C(0) : UINT8_C(4);
        record->direction =
            (uint8_t)(axis +
                      (uint8_t)(native_arcade_silly_bonus_bounded_rng(
                                    &pool->rng, 2) *
                                8U));
        if (native_arcade_silly_bonus_bounded_rng(&pool->rng, 4) == 0 &&
            record->type == TYPE_9) {
            record->direction = DIRECTION_STATIONARY;
            record->velocity_x = 0;
            record->velocity_y = 0;
        }
    }
    finish_direction_search(pool, subject, false);
}

static uint16_t distance_metric(const NativeArcadeSillyBonusRecord *record,
                                const NativeArcadeSillyBonusPlayer *player)
{
    int16_t delta_x =
        (int16_t)((uint16_t)high_word(record->x) -
                  (uint16_t)high_word(player->x));
    int16_t delta_y =
        (int16_t)((uint16_t)high_word(record->y) -
                  (uint16_t)high_word(player->y));
    uint16_t x = (uint16_t)(abs_word(delta_x) << 4);
    uint16_t y = (uint16_t)(abs_word(delta_y) << 4);
    if (x >= y) return (uint16_t)(x + (uint16_t)((y >> 3) * 3U));
    return (uint16_t)(y + (uint16_t)((x >> 3) * 3U));
}

static void target_plan(NativeArcadeSillyBonusPool *pool,
                        const NativeArcadeSillyBonusPlayers *players,
                        size_t subject)
{
    NativeArcadeSillyBonusRecord *record = &pool->records[subject];
    const NativeArcadeSillyBonusPlayer *target = &players->items[0];
    uint16_t best = UINT16_C(0x0140);
    int16_t delta_x;
    int16_t delta_y;
    size_t index;
    for (index = 0; index < players->count; ++index) {
        uint16_t metric;
        if (players->items[index].active == 0) continue;
        metric = distance_metric(record, &players->items[index]);
        if (metric < best) {
            best = metric;
            target = &players->items[index];
        }
    }
    delta_x = (int16_t)((uint16_t)high_word(record->x) -
                        (uint16_t)high_word(target->x));
    delta_y = (int16_t)((uint16_t)high_word(record->y) -
                        (uint16_t)high_word(target->y));
    if (record->type == TYPE_7) {
        uint16_t x = (uint16_t)(abs_word(delta_x) >> 4);
        uint16_t y = (uint16_t)(abs_word(delta_y) >> 4);
        if (y == 0) {
            record->direction = 0;
        } else if (x > y) {
            record->direction = 1;
        } else if (y > x) {
            record->direction = 3;
        } else {
            record->direction = 2;
        }
        if (delta_x > 0 && delta_y < 0) {
            record->direction = (uint8_t)(record->direction + 12U);
        } else if (delta_x < 0 && delta_y < 0) {
            record->direction = (uint8_t)(record->direction + 8U);
        } else if (delta_x < 0 && delta_y > 0) {
            record->direction = (uint8_t)(record->direction + 4U);
        }
    } else {
        int16_t x = arithmetic_shift_word_4(delta_x);
        int16_t y = arithmetic_shift_word_4(delta_y);
        if (y > 0) {
            record->direction = 4;
        } else if (y < 0) {
            record->direction = 12;
        } else if (x > 0) {
            record->direction = 0;
        } else {
            record->direction = 8;
        }
    }
    finish_direction_search(pool, subject, true);
}

static void select_animation(NativeArcadeSillyBonusRecord *record)
{
    int16_t velocity_x = high_word(record->velocity_x);
    int16_t velocity_y = high_word(record->velocity_y);
    if (record->type == TYPE_7) {
        record->animation_cursor = UINT32_C(0x21f72);
    } else if (record->type == TYPE_8) {
        record->animation_cursor = velocity_y > 0   ? UINT32_C(0x219b2)
                                   : velocity_y < 0 ? UINT32_C(0x21a32)
                                   : velocity_x > 0 ? UINT32_C(0x2197a)
                                   : velocity_x < 0 ? UINT32_C(0x219ea)
                                                    : UINT32_C(0x2194e);
    } else {
        record->animation_cursor = velocity_y > 0   ? UINT32_C(0x21e3e)
                                   : velocity_y < 0 ? UINT32_C(0x21eb6)
                                   : velocity_x > 0 ? UINT32_C(0x21d4e)
                                   : velocity_x < 0 ? UINT32_C(0x21dc6)
                                                    : UINT32_C(0x21f06);
    }
}

static void dispatch_state(NativeArcadeSillyBonusPool *pool,
                           const NativeArcadeSillyBonusPlayers *players,
                           size_t subject)
{
    NativeArcadeSillyBonusRecord *record = &pool->records[subject];
    if (record->state == STATE_0) {
        random_plan(pool, subject);
        select_animation(record);
    } else if (record->state == STATE_1) {
        target_plan(pool, players, subject);
        select_animation(record);
    } else if (record->type == TYPE_7) {
        record->animation_cursor = UINT32_C(0x21f8a);
    } else if (record->type == TYPE_8) {
        record->animation_cursor = UINT32_C(0x21a62);
    } else {
        record->animation_cursor = UINT32_C(0x21efe);
    }
}

static bool animation_word_at(uint32_t cursor, uint32_t *word)
{
    size_t index;
    for (index = 0; index < 15; ++index) {
        const AnimationRange *range = &animation_ranges[index];
        uint32_t byte_offset;
        uint32_t word_index;
        if (cursor < range->start) continue;
        byte_offset = cursor - range->start;
        if ((byte_offset & UINT32_C(3)) != 0) continue;
        word_index = byte_offset / 4U;
        if (word_index < range->word_count) {
            *word = animation_words[range->word_offset + word_index];
            return true;
        }
    }
    return false;
}

static void project_record(NativeArcadeSillyBonusRecord *record,
                           int16_t render_origin)
{
    int16_t x = high_word(record->x);
    int16_t y = high_word(record->y);
    int16_t z = high_word(record->z);
    uint16_t cross = (uint16_t)((uint16_t)y - (uint16_t)x + UINT16_C(0x88));
    uint16_t down =
        (uint16_t)((uint16_t)z + (uint16_t)render_origin + UINT16_C(0x54));
    int32_t average = arithmetic_shift_long_1((int32_t)x + (int32_t)y);
    down = (uint16_t)(down - (uint16_t)average);
    record->packed_screen = ((uint32_t)cross << 16) | down;
}

static bool registry_append(NativeArcadeSillyBonusRegistry *registry,
                            uint8_t type, uint8_t slot)
{
    if (registry->count >= NATIVE_ARCADE_SILLY_BONUS_REGISTRY_CAPACITY ||
        registry_has_pair(registry, type, slot)) {
        return false;
    }
    registry->entries[registry->count].type = type;
    registry->entries[registry->count].slot = slot;
    ++registry->count;
    return true;
}

static void registry_remove_first(NativeArcadeSillyBonusRegistry *registry,
                                  uint8_t type, uint8_t slot)
{
    size_t index;
    for (index = 0; index < registry->count; ++index) {
        if (registry->entries[index].type == type &&
            registry->entries[index].slot == slot) {
            size_t remaining = registry->count - index - 1U;
            if (remaining != 0) {
                memmove(&registry->entries[index], &registry->entries[index + 1],
                        remaining * sizeof(registry->entries[0]));
            }
            --registry->count;
            memset(&registry->entries[registry->count], 0,
                   sizeof(registry->entries[0]));
            return;
        }
    }
}

static bool enter_pool(NativeArcadeSillyBonusPool *pool,
                       NativeArcadeSillyBonusRegistry *registry,
                       const NativeArcadeSillyBonusPlayers *players,
                       int16_t render_origin)
{
    size_t index;
    if (pool->records[0].active != 0) return true;
    if ((size_t)registry->count + NATIVE_ARCADE_SILLY_BONUS_RECORDS >
        NATIVE_ARCADE_SILLY_BONUS_REGISTRY_CAPACITY) {
        return false;
    }
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        NativeArcadeSillyBonusRecord *record = &pool->records[index];
        record->type = expected_type(index);
        record->active = 1;
        record->state = STATE_0;
        do {
            uint16_t x =
                native_arcade_silly_bonus_bounded_rng(&pool->rng, 32);
            uint16_t y =
                native_arcade_silly_bonus_bounded_rng(&pool->rng, 32);
            record->x = (int32_t)((uint32_t)(UINT16_C(0x02ca) + x * 4U)
                                  << 16);
            record->y = (int32_t)((uint32_t)(UINT16_C(0x02d2) + y * 4U)
                                  << 16);
        } while (position_forbidden(pool, index));
        record->z = INT32_C(0x3f6e0000);
        record->velocity_x = 0;
        record->velocity_y = 0;
        record->retained_velocity_z = 0;
        record->four_step_counter = 0;
        dispatch_state(pool, players, index);
        project_record(record, render_origin);
        if (!registry_append(registry, record->type, record->slot)) return false;
    }
    return true;
}

static void clean_pool(NativeArcadeSillyBonusPool *pool,
                       NativeArcadeSillyBonusRegistry *registry)
{
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        NativeArcadeSillyBonusRecord *record = &pool->records[index];
        record->active = 0;
        registry_remove_first(registry, record->type, record->slot);
    }
}

static bool inside_band(int16_t band)
{
    return band >= INT16_C(0x1d) && band <= INT16_C(0x38);
}

static void run_body(NativeArcadeSillyBonusPool *pool,
                     const NativeArcadeSillyBonusPlayers *players,
                     int16_t render_origin)
{
    uint8_t mode = 0;
    size_t index;
    for (index = 0; index < players->count; ++index) {
        const NativeArcadeSillyBonusPlayer *player = &players->items[index];
        if (player->active == 1 && high_word(player->z) == INT16_C(0x3f6e) &&
            player->layer == 1) {
            mode = 1;
        }
    }
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        NativeArcadeSillyBonusRecord *record = &pool->records[index];
        int8_t interval;
        uint32_t word;
        if (record->active == 0) continue;
        ++record->animation_tick;
        if (record->state != STATE_2) record->state = mode;
        interval = record->state == STATE_1 ? INT8_C(1) : INT8_C(3);
        if ((int8_t)record->animation_tick >= interval) {
            record->animation_tick = 0;
            if (record->type == TYPE_7) {
                if (record->state == STATE_2) {
                    record->animation_cursor += UINT32_C(4);
                    if (!animation_word_at(record->animation_cursor, &word) ||
                        word == UINT32_MAX) {
                        dispatch_state(pool, players, index);
                    }
                } else {
                    record->x = wrap_add_i32(record->x, record->velocity_x);
                    record->y = wrap_add_i32(record->y, record->velocity_y);
                    ++record->four_step_counter;
                    if ((int8_t)record->four_step_counter >= INT8_C(4)) {
                        dispatch_state(pool, players, index);
                        record->four_step_counter = 0;
                    }
                }
            } else {
                record->animation_cursor += UINT32_C(4);
                if (!animation_word_at(record->animation_cursor, &word) ||
                    word == UINT32_MAX) {
                    record->x = wrap_add_i32(record->x, record->velocity_x);
                    record->y = wrap_add_i32(record->y, record->velocity_y);
                    dispatch_state(pool, players, index);
                }
            }
        }
        project_record(record, render_origin);
    }
}

static bool effect_capacity_available(
    const NativeArcadeSillyBonusEffects *effects, size_t additional)
{
    return additional <= (size_t)(effects->capacity - effects->count) &&
           additional <= UINT64_MAX - effects->last_sequence;
}

static void append_effect(NativeArcadeSillyBonusEffects *effects,
                          uint8_t effect_type, uint8_t player, uint8_t slot,
                          uint8_t record_type, uint8_t raw_command,
                          uint32_t value)
{
    NativeArcadeSillyBonusEffect *effect = &effects->items[effects->count];
    memset(effect, 0, sizeof(*effect));
    effect->sequence = ++effects->last_sequence;
    effect->effect_type = effect_type;
    effect->player = player;
    effect->slot = slot;
    effect->record_type = record_type;
    effect->raw_command = raw_command;
    effect->value = value;
    ++effects->count;
}

static uint8_t count_player_hits(const NativeArcadeSillyBonusPool *pool,
                                 const NativeArcadeSillyBonusPlayer *player)
{
    uint8_t hits = 0;
    size_t index;
    int16_t player_x = high_word(player->x);
    int16_t player_y = high_word(player->y);
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        const NativeArcadeSillyBonusRecord *record = &pool->records[index];
        uint16_t threshold;
        int16_t delta_x;
        int16_t delta_y;
        if (record->active == 0 || record->state == STATE_2) continue;
        threshold = record->type == TYPE_7 ? UINT16_C(5) : UINT16_C(4);
        delta_x = (int16_t)((uint16_t)player_x -
                            (uint16_t)high_word(record->x));
        delta_y = (int16_t)((uint16_t)player_y -
                            (uint16_t)high_word(record->y));
        if (abs_word(delta_x) < threshold && abs_word(delta_y) < threshold) {
            ++hits;
        }
    }
    return hits;
}

static bool collide_player(NativeArcadeSillyBonusPool *pool,
                           NativeArcadeSillyBonusPlayers *players,
                           NativeArcadeSillyBonusEffects *effects,
                           uint8_t player_index, NativeArcadeSillyBonusResult *result)
{
    NativeArcadeSillyBonusPlayer *player = &players->items[player_index];
    uint8_t hits;
    size_t index;
    if (player->layer != 1) return true;
    hits = count_player_hits(pool, player);
    if (!effect_capacity_available(effects, (size_t)hits * 4U)) return false;
    if (hits != 0) result->first_effect_sequence = effects->last_sequence + 1U;
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        NativeArcadeSillyBonusRecord *record = &pool->records[index];
        uint16_t threshold;
        int16_t delta_x;
        int16_t delta_y;
        uint8_t raw_command;
        if (record->active == 0 || record->state == STATE_2) continue;
        threshold = record->type == TYPE_7 ? UINT16_C(5) : UINT16_C(4);
        delta_x = (int16_t)((uint16_t)high_word(player->x) -
                            (uint16_t)high_word(record->x));
        delta_y = (int16_t)((uint16_t)high_word(player->y) -
                            (uint16_t)high_word(record->y));
        if (abs_word(delta_x) >= threshold || abs_word(delta_y) >= threshold) {
            continue;
        }
        record->state = STATE_2;
        record->velocity_x = 0;
        record->velocity_y = 0;
        dispatch_state(pool, players, index);
        if (record->type == TYPE_9) {
            record->animation_cursor = UINT32_C(0x21efe);
            raw_command = UINT8_C(0x5c);
        } else if (record->type == TYPE_7) {
            record->animation_cursor = UINT32_C(0x21f7a);
            raw_command = UINT8_C(0x5b);
        } else {
            raw_command = UINT8_C(0x5a);
        }
        append_effect(effects, NATIVE_ARCADE_SILLY_BONUS_EFFECT_RAW_COMMAND,
                      player_index, (uint8_t)index, record->type, raw_command, 0);
        player->timer_seconds = (uint16_t)(player->timer_seconds + 3U);
        append_effect(effects, NATIVE_ARCADE_SILLY_BONUS_EFFECT_TIME_ADD,
                      player_index, (uint8_t)index, record->type, 0, 3);
        player->popup_code = POPUP_0E;
        player->score_dirty = 1;
        append_effect(effects, NATIVE_ARCADE_SILLY_BONUS_EFFECT_POPUP,
                      player_index, (uint8_t)index, record->type, 0, POPUP_0E);
        player->score += UINT32_C(500);
        player->score_dirty = 1;
        append_effect(effects, NATIVE_ARCADE_SILLY_BONUS_EFFECT_SCORE_ADD,
                      player_index, (uint8_t)index, record->type, 0, 500);
    }
    result->hit_count = hits;
    result->effect_count = (uint8_t)(hits * 4U);
    return true;
}

static bool request_valid(const NativeArcadeSillyBonusRequest *request,
                          uint8_t player_count)
{
    if (request == NULL ||
        request->action > NATIVE_ARCADE_SILLY_BONUS_ACTION_COLLIDE_PLAYER ||
        request->race > 5 ||
        !all_zero(request->reserved, sizeof(request->reserved))) {
        return false;
    }
    if (request->action == NATIVE_ARCADE_SILLY_BONUS_ACTION_COLLIDE_PLAYER) {
        return request->player_index < player_count;
    }
    return request->player_index == 0;
}

static bool run_request(NativeArcadeSillyBonusPool *pool,
                        NativeArcadeSillyBonusRegistry *registry,
                        NativeArcadeSillyBonusPlayers *players,
                        NativeArcadeSillyBonusEffects *effects,
                        const NativeArcadeSillyBonusRequest *request,
                        NativeArcadeSillyBonusResult *result)
{
    memset(result, 0, sizeof(*result));
    result->action = request->action;
    result->player_index = request->player_index;
    if (request->race != NATIVE_ARCADE_SILLY_BONUS_RACE) return true;
    if (request->action == NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND) {
        if (!inside_band(request->old_band) && inside_band(request->new_band)) {
            if (!enter_pool(pool, registry, players, request->render_origin)) {
                return false;
            }
            result->entered = 1;
        } else if (inside_band(request->old_band) &&
                   !inside_band(request->new_band)) {
            clean_pool(pool, registry);
            result->cleaned = 1;
        }
    } else if (request->action == NATIVE_ARCADE_SILLY_BONUS_ACTION_BODY) {
        run_body(pool, players, request->render_origin);
        result->body_ran = 1;
    } else if (!collide_player(pool, players, effects,
                               request->player_index, result)) {
        return false;
    }
    return true;
}

static bool ranges_overlap(const void *left, size_t left_size,
                           const void *right, size_t right_size)
{
    uintptr_t left_start = (uintptr_t)left;
    uintptr_t right_start = (uintptr_t)right;
    if (left_size == 0 || right_size == 0) return false;
    if (left_start <= right_start) return right_start - left_start < left_size;
    return left_start - right_start < right_size;
}

typedef struct ObjectRange {
    const void *address;
    size_t size;
} ObjectRange;

static bool ranges_distinct(const ObjectRange *ranges, size_t count)
{
    size_t first;
    size_t second;
    for (first = 0; first < count; ++first) {
        if (ranges[first].address == NULL) return false;
        for (second = first + 1; second < count; ++second) {
            if (ranges_overlap(ranges[first].address, ranges[first].size,
                               ranges[second].address, ranges[second].size)) {
                return false;
            }
        }
    }
    return true;
}

static bool prepare_aliases_valid(
    const NativeArcadeSillyBonusPlan *plan,
    const NativeArcadeSillyBonusPool *pool,
    const NativeArcadeSillyBonusRegistry *registry,
    const NativeArcadeSillyBonusPlayers *players,
    const NativeArcadeSillyBonusEffects *effects,
    const NativeArcadeSillyBonusRequest *request,
    const NativeArcadeSillyBonusResult *result)
{
    const ObjectRange ranges[] = {
        {plan, sizeof(*plan)},       {pool, sizeof(*pool)},
        {registry, sizeof(*registry)}, {players, sizeof(*players)},
        {effects, sizeof(*effects)}, {request, sizeof(*request)},
        {result, sizeof(*result)},
    };
    return ranges_distinct(ranges, sizeof(ranges) / sizeof(ranges[0]));
}

static bool commit_aliases_valid(
    const NativeArcadeSillyBonusPlan *plan,
    const NativeArcadeSillyBonusPool *pool,
    const NativeArcadeSillyBonusRegistry *registry,
    const NativeArcadeSillyBonusPlayers *players,
    const NativeArcadeSillyBonusEffects *effects,
    const NativeArcadeSillyBonusResult *result)
{
    const ObjectRange ranges[] = {
        {plan, sizeof(*plan)},       {pool, sizeof(*pool)},
        {registry, sizeof(*registry)}, {players, sizeof(*players)},
        {effects, sizeof(*effects)}, {result, sizeof(*result)},
    };
    return ranges_distinct(ranges, sizeof(ranges) / sizeof(ranges[0]));
}

static uint64_t plan_seal(const NativeArcadeSillyBonusPlanPrivate *plan)
{
    return hash_bytes(UINT64_C(14695981039346656037),
                      (const uint8_t *)plan,
                      offsetof(NativeArcadeSillyBonusPlanPrivate, seal));
}

void native_arcade_silly_bonus_plan_init(NativeArcadeSillyBonusPlan *plan)
{
    if (plan != NULL) memset(plan, 0, sizeof(*plan));
}

bool native_arcade_silly_bonus_prepare(
    NativeArcadeSillyBonusPlan *plan,
    const NativeArcadeSillyBonusPool *pool,
    const NativeArcadeSillyBonusRegistry *registry,
    const NativeArcadeSillyBonusPlayers *players,
    const NativeArcadeSillyBonusEffects *effects,
    const NativeArcadeSillyBonusRequest *request,
    NativeArcadeSillyBonusResult *result)
{
    NativeArcadeSillyBonusPlanPrivate candidate;
    if (!prepare_aliases_valid(plan, pool, registry, players, effects, request,
                               result) ||
        !all_zero(plan, sizeof(*plan)) ||
        !native_arcade_silly_bonus_pool_valid(pool) ||
        !native_arcade_silly_bonus_registry_valid(registry) ||
        !native_arcade_silly_bonus_players_valid(players) ||
        !native_arcade_silly_bonus_effects_valid(effects) ||
        !pool_registry_coherent(pool, registry) ||
        !request_valid(request, players->count)) {
        return false;
    }
    memset(&candidate, 0, sizeof(candidate));
    candidate.self_address = (uintptr_t)(void *)plan;
    candidate.pool_address = (uintptr_t)(const void *)pool;
    candidate.registry_address = (uintptr_t)(const void *)registry;
    candidate.players_address = (uintptr_t)(const void *)players;
    candidate.effects_address = (uintptr_t)(const void *)effects;
    candidate.result_address = (uintptr_t)(void *)result;
    candidate.magic = plan_magic;
    candidate.pool_before = *pool;
    candidate.registry_before = *registry;
    candidate.players_before = *players;
    candidate.effects_before = *effects;
    candidate.result_before = *result;
    candidate.next_pool = *pool;
    candidate.next_registry = *registry;
    candidate.next_players = *players;
    candidate.next_effects = *effects;
    if (!run_request(&candidate.next_pool, &candidate.next_registry,
                     &candidate.next_players, &candidate.next_effects,
                     request, &candidate.next_result) ||
        !native_arcade_silly_bonus_pool_reseal(&candidate.next_pool) ||
        !native_arcade_silly_bonus_registry_reseal(&candidate.next_registry) ||
        !native_arcade_silly_bonus_players_reseal(&candidate.next_players) ||
        !native_arcade_silly_bonus_effects_reseal(&candidate.next_effects) ||
        !pool_registry_coherent(&candidate.next_pool,
                                &candidate.next_registry)) {
        return false;
    }
    candidate.prepared = 1;
    candidate.seal = plan_seal(&candidate);
    memcpy(plan, &candidate, sizeof(candidate));
    return true;
}

bool native_arcade_silly_bonus_commit(
    NativeArcadeSillyBonusPlan *plan,
    NativeArcadeSillyBonusPool *pool,
    NativeArcadeSillyBonusRegistry *registry,
    NativeArcadeSillyBonusPlayers *players,
    NativeArcadeSillyBonusEffects *effects,
    NativeArcadeSillyBonusResult *result)
{
    NativeArcadeSillyBonusPlanPrivate *prepared =
        (NativeArcadeSillyBonusPlanPrivate *)(void *)plan;
    if (!commit_aliases_valid(plan, pool, registry, players, effects, result) ||
        prepared->magic != plan_magic ||
        prepared->self_address != (uintptr_t)(void *)plan ||
        prepared->pool_address != (uintptr_t)(void *)pool ||
        prepared->registry_address != (uintptr_t)(void *)registry ||
        prepared->players_address != (uintptr_t)(void *)players ||
        prepared->effects_address != (uintptr_t)(void *)effects ||
        prepared->result_address != (uintptr_t)(void *)result ||
        prepared->prepared != 1 ||
        !all_zero(prepared->reserved, sizeof(prepared->reserved)) ||
        !all_zero(plan->opaque + sizeof(*prepared),
                  sizeof(plan->opaque) - sizeof(*prepared)) ||
        prepared->seal != plan_seal(prepared) ||
        !native_arcade_silly_bonus_pool_valid(pool) ||
        !native_arcade_silly_bonus_registry_valid(registry) ||
        !native_arcade_silly_bonus_players_valid(players) ||
        !native_arcade_silly_bonus_effects_valid(effects) ||
        !pool_registry_coherent(pool, registry) ||
        memcmp(pool, &prepared->pool_before, sizeof(*pool)) != 0 ||
        memcmp(registry, &prepared->registry_before, sizeof(*registry)) != 0 ||
        memcmp(players, &prepared->players_before, sizeof(*players)) != 0 ||
        memcmp(effects, &prepared->effects_before, sizeof(*effects)) != 0 ||
        memcmp(result, &prepared->result_before, sizeof(*result)) != 0 ||
        !native_arcade_silly_bonus_pool_valid(&prepared->next_pool) ||
        !native_arcade_silly_bonus_registry_valid(&prepared->next_registry) ||
        !native_arcade_silly_bonus_players_valid(&prepared->next_players) ||
        !native_arcade_silly_bonus_effects_valid(&prepared->next_effects) ||
        !pool_registry_coherent(&prepared->next_pool,
                                &prepared->next_registry)) {
        return false;
    }
    *pool = prepared->next_pool;
    *registry = prepared->next_registry;
    *players = prepared->next_players;
    *effects = prepared->next_effects;
    *result = prepared->next_result;
    memset(plan, 0, sizeof(*plan));
    return true;
}
