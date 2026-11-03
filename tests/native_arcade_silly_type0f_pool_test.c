#include "native_arcade_silly_type0f_pool.h"

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define COUNT(values) (sizeof(values) / sizeof((values)[0]))

static int failures;

#define CHECK(condition, ...)                                                \
    do {                                                                     \
        if (!(condition)) {                                                  \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);            \
            fprintf(stderr, __VA_ARGS__);                                    \
            fputc('\n', stderr);                                             \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

typedef struct Sha256 {
    uint32_t state[8];
    uint64_t byte_count;
    uint8_t block[64];
    size_t used;
} Sha256;

static const uint32_t sha256_constants[64] = {
    UINT32_C(0x428a2f98), UINT32_C(0x71374491), UINT32_C(0xb5c0fbcf),
    UINT32_C(0xe9b5dba5), UINT32_C(0x3956c25b), UINT32_C(0x59f111f1),
    UINT32_C(0x923f82a4), UINT32_C(0xab1c5ed5), UINT32_C(0xd807aa98),
    UINT32_C(0x12835b01), UINT32_C(0x243185be), UINT32_C(0x550c7dc3),
    UINT32_C(0x72be5d74), UINT32_C(0x80deb1fe), UINT32_C(0x9bdc06a7),
    UINT32_C(0xc19bf174), UINT32_C(0xe49b69c1), UINT32_C(0xefbe4786),
    UINT32_C(0x0fc19dc6), UINT32_C(0x240ca1cc), UINT32_C(0x2de92c6f),
    UINT32_C(0x4a7484aa), UINT32_C(0x5cb0a9dc), UINT32_C(0x76f988da),
    UINT32_C(0x983e5152), UINT32_C(0xa831c66d), UINT32_C(0xb00327c8),
    UINT32_C(0xbf597fc7), UINT32_C(0xc6e00bf3), UINT32_C(0xd5a79147),
    UINT32_C(0x06ca6351), UINT32_C(0x14292967), UINT32_C(0x27b70a85),
    UINT32_C(0x2e1b2138), UINT32_C(0x4d2c6dfc), UINT32_C(0x53380d13),
    UINT32_C(0x650a7354), UINT32_C(0x766a0abb), UINT32_C(0x81c2c92e),
    UINT32_C(0x92722c85), UINT32_C(0xa2bfe8a1), UINT32_C(0xa81a664b),
    UINT32_C(0xc24b8b70), UINT32_C(0xc76c51a3), UINT32_C(0xd192e819),
    UINT32_C(0xd6990624), UINT32_C(0xf40e3585), UINT32_C(0x106aa070),
    UINT32_C(0x19a4c116), UINT32_C(0x1e376c08), UINT32_C(0x2748774c),
    UINT32_C(0x34b0bcb5), UINT32_C(0x391c0cb3), UINT32_C(0x4ed8aa4a),
    UINT32_C(0x5b9cca4f), UINT32_C(0x682e6ff3), UINT32_C(0x748f82ee),
    UINT32_C(0x78a5636f), UINT32_C(0x84c87814), UINT32_C(0x8cc70208),
    UINT32_C(0x90befffa), UINT32_C(0xa4506ceb), UINT32_C(0xbef9a3f7),
    UINT32_C(0xc67178f2),
};

static uint32_t rotate_right(uint32_t value, unsigned count)
{
    return (value >> count) | (value << (32u - count));
}

static void sha256_transform(Sha256 *hash, const uint8_t block[64])
{
    uint32_t words[64];
    uint32_t a;
    uint32_t b;
    uint32_t c;
    uint32_t d;
    uint32_t e;
    uint32_t f;
    uint32_t g;
    uint32_t h;
    size_t index;
    for (index = 0; index < 16; ++index) {
        size_t offset = index * 4;
        words[index] = ((uint32_t)block[offset] << 24) |
                       ((uint32_t)block[offset + 1] << 16) |
                       ((uint32_t)block[offset + 2] << 8) |
                       block[offset + 3];
    }
    for (index = 16; index < COUNT(words); ++index) {
        uint32_t s0 = rotate_right(words[index - 15], 7) ^
                      rotate_right(words[index - 15], 18) ^
                      (words[index - 15] >> 3);
        uint32_t s1 = rotate_right(words[index - 2], 17) ^
                      rotate_right(words[index - 2], 19) ^
                      (words[index - 2] >> 10);
        words[index] = words[index - 16] + s0 + words[index - 7] + s1;
    }
    a = hash->state[0]; b = hash->state[1]; c = hash->state[2];
    d = hash->state[3]; e = hash->state[4]; f = hash->state[5];
    g = hash->state[6]; h = hash->state[7];
    for (index = 0; index < COUNT(words); ++index) {
        uint32_t sum1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^
                        rotate_right(e, 25);
        uint32_t choose = (e & f) ^ ((~e) & g);
        uint32_t first =
            h + sum1 + choose + sha256_constants[index] + words[index];
        uint32_t sum0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^
                        rotate_right(a, 22);
        uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        uint32_t second = sum0 + majority;
        h = g; g = f; f = e; e = d + first;
        d = c; c = b; b = a; a = first + second;
    }
    hash->state[0] += a; hash->state[1] += b;
    hash->state[2] += c; hash->state[3] += d;
    hash->state[4] += e; hash->state[5] += f;
    hash->state[6] += g; hash->state[7] += h;
}

static void sha256_init(Sha256 *hash)
{
    *hash = (Sha256){
        {UINT32_C(0x6a09e667), UINT32_C(0xbb67ae85),
         UINT32_C(0x3c6ef372), UINT32_C(0xa54ff53a),
         UINT32_C(0x510e527f), UINT32_C(0x9b05688c),
         UINT32_C(0x1f83d9ab), UINT32_C(0x5be0cd19)},
        0, {0}, 0,
    };
}

static void sha256_update(Sha256 *hash, const uint8_t *bytes, size_t count)
{
    size_t offset = 0;
    hash->byte_count += count;
    while (offset < count) {
        size_t available = sizeof(hash->block) - hash->used;
        size_t take = count - offset < available ? count - offset : available;
        memcpy(hash->block + hash->used, bytes + offset, take);
        hash->used += take;
        offset += take;
        if (hash->used == sizeof(hash->block)) {
            sha256_transform(hash, hash->block);
            hash->used = 0;
        }
    }
}

static void sha256_final(Sha256 *hash, uint8_t digest[32])
{
    uint64_t bit_count = hash->byte_count * UINT64_C(8);
    size_t index;
    hash->block[hash->used++] = UINT8_C(0x80);
    if (hash->used > 56) {
        memset(hash->block + hash->used, 0, sizeof(hash->block) - hash->used);
        sha256_transform(hash, hash->block);
        hash->used = 0;
    }
    memset(hash->block + hash->used, 0, 56 - hash->used);
    for (index = 0; index < 8; ++index) {
        hash->block[63 - index] = (uint8_t)(bit_count >> (index * 8));
    }
    sha256_transform(hash, hash->block);
    for (index = 0; index < 8; ++index) {
        digest[index * 4] = (uint8_t)(hash->state[index] >> 24);
        digest[index * 4 + 1] = (uint8_t)(hash->state[index] >> 16);
        digest[index * 4 + 2] = (uint8_t)(hash->state[index] >> 8);
        digest[index * 4 + 3] = (uint8_t)hash->state[index];
    }
}

static void sha256_hex(const uint8_t *bytes, size_t count, char output[65])
{
    static const char digits[] = "0123456789abcdef";
    Sha256 hash;
    uint8_t digest[32];
    size_t index;
    sha256_init(&hash);
    sha256_update(&hash, bytes, count);
    sha256_final(&hash, digest);
    for (index = 0; index < COUNT(digest); ++index) {
        output[index * 2] = digits[digest[index] >> 4];
        output[index * 2 + 1] = digits[digest[index] & UINT8_C(0x0f)];
    }
    output[64] = '\0';
}

typedef struct Fixture {
    int32_t terrain_height[NATIVE_ARCADE_SILLY_TYPE0F_SLOTS];
    uint8_t terrain_calls[NATIVE_ARCADE_SILLY_TYPE0F_SLOTS];
    uint8_t projection_calls[NATIVE_ARCADE_SILLY_TYPE0F_SLOTS];
    uint8_t fail_terrain;
    uint8_t fail_projection;
    uint8_t mutate_projection_record;
} Fixture;

static void fixture_init(Fixture *fixture)
{
    size_t index;
    memset(fixture, 0, sizeof(*fixture));
    for (index = 0; index < COUNT(fixture->terrain_height); ++index) {
        fixture->terrain_height[index] = INT32_MIN;
    }
}

static bool sample_terrain(void *context, uint8_t slot, int32_t x,
                           int32_t y, int32_t *height)
{
    Fixture *fixture = context;
    (void)x;
    (void)y;
    fixture->terrain_calls[slot]++;
    if (fixture->fail_terrain != 0) return false;
    *height = fixture->terrain_height[slot];
    return true;
}

static bool project_aux(void *context, uint8_t slot,
                        const NativeArcadeSillyType0fRecord *record,
                        NativeArcadeSillyType0fAux output[3])
{
    Fixture *fixture = context;
    size_t index;
    fixture->projection_calls[slot]++;
    if (fixture->fail_projection != 0) return false;
    if (fixture->mutate_projection_record != 0) {
        NativeArcadeSillyType0fRecord *mutable_record =
            (NativeArcadeSillyType0fRecord *)(uintptr_t)record;
        mutable_record->x++;
    }
    for (index = 0; index < 3; ++index) {
        output[index].leading =
            (uint16_t)(UINT16_C(0x1000) + slot * 3u + index);
        output[index].retained[0] = (uint8_t)(UINT8_C(0xa0) + index);
    }
    return true;
}

static void players_init(NativeArcadeSillyType0fPlayer players[2])
{
    memset(players, 0, sizeof(*players) * 2);
    players[0].index = 0;
    players[1].index = 1;
}

static NativeArcadeSillyType0fInput body_input(Fixture *fixture)
{
    NativeArcadeSillyType0fInput input;
    memset(&input, 0, sizeof(input));
    input.race = NATIVE_ARCADE_SILLY_RACE;
    input.operation = NATIVE_ARCADE_SILLY_TYPE0F_STEP_BODY;
    input.player_count = 2;
    input.terrain_sampler = sample_terrain;
    input.terrain_context = fixture;
    input.aux_projector = project_aux;
    input.aux_context = fixture;
    return input;
}

static NativeArcadeSillyType0fInput collision_input(uint8_t player_slot)
{
    NativeArcadeSillyType0fInput input;
    memset(&input, 0, sizeof(input));
    input.race = NATIVE_ARCADE_SILLY_RACE;
    input.operation = NATIVE_ARCADE_SILLY_TYPE0F_COLLIDE_PLAYER;
    input.player_count = 2;
    input.player_slot = player_slot;
    return input;
}

static bool transact(NativeArcadeSillyType0fState *state,
                     NativeArcadeSillyType0fPlayer players[2],
                     NativeArcadeSillyType0fEventBuffer *events,
                     NativeArcadeSillyType0fInput *input,
                     NativeArcadeSillyType0fResult *result)
{
    NativeArcadeSillyType0fPlan plan;
    native_arcade_silly_type0f_plan_init(&plan);
    return native_arcade_silly_type0f_prepare(
               &plan, state, players, events, input, result) &&
           native_arcade_silly_type0f_commit(
               &plan, state, players, events, result);
}

static void register_slot(NativeArcadeSillyType0fState *state, uint8_t slot)
{
    size_t index;
    for (index = 0; index < COUNT(state->registry); ++index) {
        if (state->registry[index] == UINT8_MAX) {
            state->registry[index] = slot;
            return;
        }
    }
    CHECK(false, "fixture registry has no free entry");
}

static void activate_record(NativeArcadeSillyType0fState *state,
                            uint8_t slot, uint8_t actor_state,
                            int16_t x, int16_t y, int16_t z)
{
    NativeArcadeSillyType0fRecord *record = &state->records[slot];
    uint8_t index = record->index;
    memset(record, 0, sizeof(*record));
    record->index = index;
    record->active = 1;
    record->state = actor_state;
    record->x = (int32_t)((uint32_t)(uint16_t)x << 16);
    record->y = (int32_t)((uint32_t)(uint16_t)y << 16);
    record->z = (int32_t)((uint32_t)(uint16_t)z << 16);
    if (actor_state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO) {
        record->animation_cursor = NATIVE_ARCADE_SILLY_TYPE0F_ANIM_INTRO;
        record->animation_divisor = 8;
        record->velocity_y = -INT32_C(0x40000);
    } else if (actor_state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING) {
        record->animation_cursor = NATIVE_ARCADE_SILLY_TYPE0F_ANIM_MOVING;
        record->animation_divisor = 4;
        record->velocity_y = -INT32_C(0x20000);
        record->dwell = 1;
    } else {
        record->animation_cursor = NATIVE_ARCADE_SILLY_TYPE0F_ANIM_TERRAIN;
        record->animation_divisor = 1;
    }
    register_slot(state, slot);
}

static uint16_t expected_rng_step(uint16_t seed)
{
    uint8_t mixed = (uint8_t)((seed >> 8) ^ (seed & UINT16_C(0xff)));
    uint16_t bit;
    if (mixed == 0) mixed = UINT8_C(0x40);
    bit = (mixed & UINT8_C(0x40)) != 0 ? 1u : 0u;
    return (uint16_t)((uint16_t)(seed << 1) | bit);
}

static void test_layout_and_provenance(void)
{
    static const uint32_t addresses[10] = {
        UINT32_C(0x4019f8), UINT32_C(0x401a30), UINT32_C(0x401a68),
        UINT32_C(0x401aa0), UINT32_C(0x401ad8), UINT32_C(0x401b10),
        UINT32_C(0x401b48), UINT32_C(0x401b80), UINT32_C(0x401bb8),
        UINT32_C(0x401bf0),
    };
    static const uint8_t source_x[5] = {0x39, 0x37, 0x31, 0x2f, 0x29};
    static const uint8_t source_y[5] = {0x3f, 0x3f, 0x3a, 0x3a, 0x3a};
    char hash[65];
    size_t index;
    CHECK(sizeof(NativeArcadeSillyType0fRecord) == 0x38,
          "record stride is exact");
    CHECK(offsetof(NativeArcadeSillyType0fRecord, retained_velocity_x) == 0 &&
              offsetof(NativeArcadeSillyType0fRecord, velocity_y) == 4 &&
              offsetof(NativeArcadeSillyType0fRecord, retained_velocity_z) == 8 &&
              offsetof(NativeArcadeSillyType0fRecord, x) == 0x0c &&
              offsetof(NativeArcadeSillyType0fRecord, y) == 0x10 &&
              offsetof(NativeArcadeSillyType0fRecord, z) == 0x14 &&
              offsetof(NativeArcadeSillyType0fRecord, active) == 0x18 &&
              offsetof(NativeArcadeSillyType0fRecord, index) == 0x19 &&
              offsetof(NativeArcadeSillyType0fRecord, state) == 0x1a &&
              offsetof(NativeArcadeSillyType0fRecord, dwell) == 0x1b &&
              offsetof(NativeArcadeSillyType0fRecord, animation_cursor) == 0x1c &&
              offsetof(NativeArcadeSillyType0fRecord, packed_screen) == 0x20 &&
              offsetof(NativeArcadeSillyType0fRecord, animation_tick) == 0x24 &&
              offsetof(NativeArcadeSillyType0fRecord, animation_divisor) == 0x25 &&
              offsetof(NativeArcadeSillyType0fRecord, aux) == 0x26,
          "every decoded record offset is exact");
    CHECK(sizeof(NativeArcadeSillyType0fAux) == 6 &&
              NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY == 31 &&
              NATIVE_ARCADE_SILLY_TYPE0F_EVENT_CAPACITY == 19,
          "auxiliary stride and certified capacities are exact");
    for (index = 0; index < 10; ++index) {
        size_t offset = index * 4;
        uint32_t decoded =
            ((uint32_t)native_arcade_silly_type0f_pointer_rom_bytes[offset]
             << 24) |
            ((uint32_t)native_arcade_silly_type0f_pointer_rom_bytes[offset + 1]
             << 16) |
            ((uint32_t)native_arcade_silly_type0f_pointer_rom_bytes[offset + 2]
             << 8) |
            native_arcade_silly_type0f_pointer_rom_bytes[offset + 3];
        CHECK(decoded == addresses[index], "slot %zu address %08x", index,
              decoded);
    }
    for (index = 0; index < 5; ++index) {
        CHECK(native_arcade_silly_type0f_sources[index].cell_x == source_x[index] &&
                  native_arcade_silly_type0f_sources[index].cell_y == source_y[index] &&
                  native_arcade_silly_type0f_sources[index].raw_command ==
                      UINT8_C(0x54) + index,
              "source %zu exact coordinate/command", index);
    }
    sha256_hex(native_arcade_silly_type0f_pointer_rom_bytes, 40, hash);
    CHECK(strcmp(hash,
          "e27fac8a2e588cc424c804a75a41262f94a9ce193151e3675cfed0f2c9050220") == 0,
          "pointer directory SHA-256 %s", hash);
    sha256_hex(native_arcade_silly_type0f_source_rom_bytes, 30, hash);
    CHECK(strcmp(hash,
          "0568f3a73fd249a8deda67bc3aa055650a84c078d6d88164c954418b4f8db94c") == 0,
          "source/command span SHA-256 %s", hash);
    sha256_hex(native_arcade_silly_type0f_animation_rom_bytes, 144, hash);
    CHECK(strcmp(hash,
          "88f3131fbce4a774c502a0037d776048552107648700b44ce480c9683781f158") == 0,
          "animation span SHA-256 %s", hash);
}

static void test_gate_tick_spawn_and_external_band_sequence(void)
{
    NativeArcadeSillyType0fState state;
    NativeArcadeSillyType0fState before;
    NativeArcadeSillyType0fPlayer players[2];
    NativeArcadeSillyType0fEventBuffer events;
    NativeArcadeSillyType0fInput input;
    NativeArcadeSillyType0fResult result;
    Fixture fixture;
    fixture_init(&fixture);
    players_init(players);
    native_arcade_silly_type0f_state_init(&state, UINT16_C(0x1234));
    native_arcade_silly_type0f_event_buffer_init(&events, 19, 40);
    input = body_input(&fixture);
    memset(&result, 0, sizeof(result));

    input.spawn_gate = 0;
    input.body_counter = 0;
    before = state;
    CHECK(transact(&state, players, &events, &input, &result),
          "external pre-band gate-off body succeeds");
    CHECK(memcmp(&state, &before, sizeof(state)) == 0 && result.spawned == 0,
          "gate-off body does not spawn");

    input.spawn_gate = 1;
    input.body_counter = 7;
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result) &&
              result.spawned == 0,
          "gate-on non-eighth tick does not spawn");

    input.body_counter = 8;
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result),
          "external band-entry gate-on aligned body succeeds");
    CHECK(result.spawned == 2 && result.events_appended == 2 &&
              state.rng == UINT16_C(0x1234),
          "aligned gate spawns twice without RNG");
    CHECK(state.records[0].active == 1 && state.records[0].index == 0 &&
              state.records[0].state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO &&
              state.records[0].x == INT32_C(0x01cc0000) &&
              state.records[0].y == INT32_C(0x01fc0000) &&
              state.records[0].z == INT32_C(0x3fd80000) &&
              state.records[0].animation_cursor == UINT32_C(0x224ca) &&
              state.records[0].animation_tick == 1 &&
              state.records[0].animation_divisor == 8 &&
              state.records[0].velocity_y == -INT32_C(0x40000),
          "slot 0 receives exact source-0 spawn record");
    CHECK(state.records[0].packed_screen == UINT32_C(0x00b83e48),
          "spawn projection uses exact 16-bit arcade formula");
    CHECK(state.records[1].x == INT32_C(0x01bc0000) &&
              state.records[1].y == INT32_C(0x01fc0000) &&
              events.items[0].command == UINT8_C(0x54) &&
              events.items[0].slot == 0 && events.items[0].source == 0 &&
              events.items[1].command == UINT8_C(0x55) &&
              events.items[1].slot == 1 && events.items[1].source == 1 &&
              events.items[0].sequence == 41 && events.items[1].sequence == 42,
          "two-pass selection emits first sources/slots in exact order");
    CHECK(fixture.projection_calls[0] == 2 &&
              fixture.projection_calls[1] == 0,
          "qualified source 0 decomposes at spawn and body projection only");

    input.spawn_gate = 0;
    input.body_counter = 16;
    before = state;
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result),
          "external band-exit gate-off body succeeds");
    CHECK(result.spawned == 0 && state.records[0].active == 1 &&
              state.records[1].active == 1 &&
              state.records[0].animation_tick ==
                  (uint8_t)(before.records[0].animation_tick + 1),
          "band exit suppresses spawn but never despawns existing actors");

    input.spawn_gate = 2;
    {
        NativeArcadeSillyType0fPlan plan;
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result),
              "non-Boolean external gate byte fails closed");
    }
}

static void test_all_sources_slots_and_pass_gap(void)
{
    size_t target;
    for (target = 0; target < NATIVE_ARCADE_SILLY_TYPE0F_SOURCES; ++target) {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        Fixture fixture;
        size_t prior;
        fixture_init(&fixture);
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, UINT16_C(0x55aa));
        for (prior = 0; prior < target; ++prior) {
            activate_record(
                &state, (uint8_t)prior,
                NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                (int16_t)(native_arcade_silly_type0f_sources[prior].cell_x *
                              8 + 4),
                (int16_t)(native_arcade_silly_type0f_sources[prior].cell_y *
                              8 + 4),
                500);
        }
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "source-%zu fixture reseals", target);
        native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
        input = body_input(&fixture);
        input.spawn_gate = 1;
        CHECK(transact(&state, players, &events, &input, &result),
              "source-%zu first-source transaction", target);
        CHECK(result.spawned >= 1 && events.items[0].source == target &&
                  events.items[0].command == UINT8_C(0x54) + target &&
                  events.items[0].slot == target,
              "source %zu is first after all earlier X sources are occupied",
              target);
        CHECK(state.records[target].x ==
                  (int32_t)((uint32_t)native_arcade_silly_type0f_sources[target]
                                           .cell_x << 19) + INT32_C(0x40000) &&
                  state.records[target].y ==
                  (int32_t)((uint32_t)native_arcade_silly_type0f_sources[target]
                                           .cell_y << 19) + INT32_C(0x40000),
              "source %zu writes exact high-resolution position", target);
    }

    for (target = 0; target < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++target) {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        Fixture fixture;
        size_t occupied;
        fixture_init(&fixture);
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, 7);
        for (occupied = 0; occupied < target; ++occupied) {
            activate_record(&state, (uint8_t)occupied,
                            NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                            (int16_t)(8 + occupied),
                            (int16_t)(16 + occupied), 500);
        }
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "slot-%zu fixture reseals", target);
        native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
        input = body_input(&fixture);
        input.spawn_gate = 1;
        CHECK(transact(&state, players, &events, &input, &result),
              "slot-%zu first-free transaction", target);
        CHECK(events.count >= 1 && events.items[0].slot == target &&
                  state.records[target].active == 1 &&
                  state.records[target].index == target,
              "physical slot %zu is selected as first free slot", target);
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        Fixture fixture;
        size_t source;
        fixture_init(&fixture);
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, 9);
        for (source = 0; source < 5; ++source) {
            int16_t cell_y =
                native_arcade_silly_type0f_sources[source].cell_y;
            if (source == 0) cell_y = (int16_t)(cell_y - 4);
            activate_record(
                &state, (uint8_t)source,
                NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                (int16_t)(native_arcade_silly_type0f_sources[source].cell_x *
                              8 + 4),
                (int16_t)(cell_y * 8 + 4), 500);
        }
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "pass-one exact-gap fixture reseals");
        native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
        input = body_input(&fixture);
        input.spawn_gate = 1;
        CHECK(transact(&state, players, &events, &input, &result) &&
                  result.spawned == 1 && events.items[0].source == 0 &&
                  events.items[0].slot == 5,
              "second pass accepts first source at exact four-cell gap");

        native_arcade_silly_type0f_state_init(&state, 9);
        for (source = 0; source < 5; ++source) {
            int16_t cell_y =
                native_arcade_silly_type0f_sources[source].cell_y;
            if (source == 0) cell_y = (int16_t)(cell_y - 3);
            activate_record(
                &state, (uint8_t)source,
                NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                (int16_t)(native_arcade_silly_type0f_sources[source].cell_x *
                              8 + 4),
                (int16_t)(cell_y * 8 + 4), 500);
        }
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "pass-one short-gap fixture reseals");
        native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
        memset(&result, 0, sizeof(result));
        fixture_init(&fixture);
        input = body_input(&fixture);
        input.spawn_gate = 1;
        CHECK(transact(&state, players, &events, &input, &result) &&
                  result.spawned == 0 && events.count == 0,
              "second pass rejects three-cell gap and all occupied sources");
    }
}

static void fill_foreign_registry(NativeArcadeSillyType0fState *state,
                                  size_t count)
{
    size_t index;
    for (index = 0; index < count; ++index) {
        state->registry[index] = (uint8_t)(UINT8_C(0x80) + index);
    }
    for (; index < COUNT(state->registry); ++index) {
        state->registry[index] = UINT8_MAX;
    }
}

static void test_registry_and_event_preflight(void)
{
    static const size_t foreign_counts[] = {31, 30};
    size_t case_index;
    for (case_index = 0; case_index < COUNT(foreign_counts); ++case_index) {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fState state_before;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fPlayer players_before[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fEventBuffer events_before;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        NativeArcadeSillyType0fResult result_before;
        NativeArcadeSillyType0fPlan plan;
        Fixture fixture;
        fixture_init(&fixture);
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, 1);
        fill_foreign_registry(&state, foreign_counts[case_index]);
        CHECK(native_arcade_silly_type0f_state_reseal(&state) &&
                  native_arcade_silly_type0f_state_valid(&state),
              "%zu-entry foreign registry is canonical",
              foreign_counts[case_index]);
        native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
        input = body_input(&fixture);
        input.spawn_gate = 1;
        state_before = state;
        memcpy(players_before, players, sizeof(players));
        events_before = events;
        result_before = result;
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result),
              "%zu-entry registry rejects atomic two-spawn publication",
              foreign_counts[case_index]);
        CHECK(memcmp(&state, &state_before, sizeof(state)) == 0 &&
                  memcmp(players, players_before, sizeof(players)) == 0 &&
                  memcmp(&events, &events_before, sizeof(events)) == 0 &&
                  memcmp(&result, &result_before, sizeof(result)) == 0 &&
                  fixture.projection_calls[0] == 0,
              "registry rejection is preflighted before callbacks and rolls back");
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        Fixture fixture;
        fixture_init(&fixture);
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, 1);
        fill_foreign_registry(&state, 29);
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "29-entry registry fixture reseals");
        native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
        input = body_input(&fixture);
        input.spawn_gate = 1;
        CHECK(transact(&state, players, &events, &input, &result) &&
                  result.spawned == 2 &&
                  native_arcade_silly_type0f_state_valid(&state),
              "exactly two registry entries permit atomic two-spawn publication");
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fState before;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        NativeArcadeSillyType0fPlan plan;
        Fixture fixture;
        fixture_init(&fixture);
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, 1);
        before = state;
        native_arcade_silly_type0f_event_buffer_init(&events, 1, 0);
        input = body_input(&fixture);
        input.spawn_gate = 1;
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result) &&
                  memcmp(&state, &before, sizeof(state)) == 0 &&
                  fixture.projection_calls[0] == 0,
              "two-spawn raw-event shortage is preflighted before callbacks");

        native_arcade_silly_type0f_event_buffer_init(
            &events, 2, UINT64_MAX - UINT64_C(1));
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result),
              "two-spawn sequence exhaustion fails closed");
        native_arcade_silly_type0f_event_buffer_init(
            &events, 2, UINT64_MAX - UINT64_C(2));
        CHECK(transact(&state, players, &events, &input, &result) &&
                  events.items[0].sequence == UINT64_MAX - UINT64_C(1) &&
                  events.items[1].sequence == UINT64_MAX,
              "last two representable raw-event sequences publish in order");
    }
}

static void test_animation_motion_same_x_and_rng(void)
{
    NativeArcadeSillyType0fState state;
    NativeArcadeSillyType0fPlayer players[2];
    NativeArcadeSillyType0fEventBuffer events;
    NativeArcadeSillyType0fInput input;
    NativeArcadeSillyType0fResult result;
    Fixture fixture;
    uint16_t expected;
    fixture_init(&fixture);
    players_init(players);
    input = body_input(&fixture);

    native_arcade_silly_type0f_state_init(&state, 0);
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO,
                    100, 200, 500);
    state.records[0].animation_cursor = UINT32_C(0x224ce);
    state.records[0].animation_tick = 7;
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "intro terminator fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    expected = expected_rng_step(0);
    CHECK(transact(&state, players, &events, &input, &result),
          "intro terminator body succeeds");
    CHECK(state.records[0].state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING &&
              state.records[0].animation_cursor == UINT32_C(0x224d6) &&
              state.records[0].animation_divisor == 4 &&
              state.records[0].velocity_y == -INT32_C(0x20000) &&
              state.records[0].dwell == (uint8_t)((expected & 1u) + 1u) &&
              state.records[0].y ==
                  (int32_t)((uint32_t)(UINT32_C(200) << 16) -
                            UINT32_C(0x20000)) &&
              state.rng == expected && result.rng_advanced == 1,
          "intro terminator becomes slow state 0, draws dwell, then integrates Y");

    native_arcade_silly_type0f_state_init(&state, UINT16_C(0x1234));
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    100, 200, 500);
    state.records[0].animation_cursor = UINT32_C(0x224da);
    state.records[0].animation_tick = 3;
    state.records[0].dwell = 1;
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "fast-transition fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    expected = expected_rng_step(UINT16_C(0x1234));
    CHECK(transact(&state, players, &events, &input, &result),
          "no-smaller-same-X body succeeds");
    CHECK(state.records[0].animation_divisor == 1 &&
              state.records[0].velocity_y == -INT32_C(0x40000) &&
              state.records[0].dwell == (uint8_t)((expected & 1u) + 4u) &&
              state.records[0].y ==
                  (int32_t)((uint32_t)(UINT32_C(200) << 16) -
                            UINT32_C(0x40000)) &&
              state.rng == expected,
          "slow actor with no smaller same-X actor enters exact fast dwell");

    native_arcade_silly_type0f_state_init(&state, 0);
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    100, 200, 500);
    activate_record(&state, 1, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    100, 190, 500);
    state.records[0].animation_cursor = UINT32_C(0x224da);
    state.records[0].animation_tick = 3;
    state.records[0].dwell = 1;
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "same-X smaller-Y fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    expected = expected_rng_step(0);
    CHECK(transact(&state, players, &events, &input, &result),
          "same-X smaller-Y body succeeds");
    CHECK(state.records[0].animation_divisor == 4 &&
              state.records[0].velocity_y == -INT32_C(0x20000) &&
              state.records[0].dwell == (uint8_t)((expected & 1u) + 1u),
          "numerically smaller same-X Y forces exact slow dwell");

    native_arcade_silly_type0f_state_init(&state, UINT16_C(0x7777));
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    100, 200, 500);
    state.records[0].animation_cursor = UINT32_C(0x224da);
    state.records[0].animation_tick = 3;
    state.records[0].dwell = 2;
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "nonzero dwell fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result),
          "nonzero dwell body succeeds");
    CHECK(state.records[0].dwell == 1 &&
              state.records[0].animation_cursor == UINT32_C(0x224d6) &&
              state.rng == UINT16_C(0x7777) && result.rng_advanced == 0,
          "terminator decrements nonzero dwell without RNG or speed change");

    native_arcade_silly_type0f_state_init(&state, 1);
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    0, 0, 500);
    state.records[0].y = (int32_t)UINT32_C(0x80010000);
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "Y-wrap fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result) &&
              (uint32_t)state.records[0].y == UINT32_C(0x7fff0000),
          "Y integration has exact 32-bit wrap semantics");
}

static void test_all_rng_seeds(void)
{
    NativeArcadeSillyType0fPlayer players[2];
    NativeArcadeSillyType0fInput input;
    Fixture fixture;
    uint32_t seed;
    fixture_init(&fixture);
    players_init(players);
    input = body_input(&fixture);
    for (seed = 0; seed <= UINT16_MAX; ++seed) {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fResult result = {0};
        uint16_t expected = expected_rng_step((uint16_t)seed);
        native_arcade_silly_type0f_state_init(&state, (uint16_t)seed);
        activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO,
                        0, 200, 500);
        state.records[0].animation_cursor = UINT32_C(0x224ce);
        state.records[0].animation_tick = 7;
        if (!native_arcade_silly_type0f_state_reseal(&state)) {
            fprintf(stderr, "FAIL RNG fixture reseal seed %u\n", seed);
            ++failures;
            break;
        }
        native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
        if (!transact(&state, players, &events, &input, &result) ||
            state.rng != expected || result.rng_advanced != 1 ||
            state.records[0].dwell != (uint8_t)((expected & 1u) + 1u)) {
            fprintf(stderr, "FAIL exact RNG recurrence seed %u\n", seed);
            ++failures;
            break;
        }
    }
    CHECK(seed == UINT32_C(65536),
          "all 65,536 seeds match exact 16-bit dwell recurrence");
}

static void test_terrain_projection_aux_and_sticky_suffix(void)
{
    NativeArcadeSillyType0fState state;
    NativeArcadeSillyType0fPlayer players[2];
    NativeArcadeSillyType0fEventBuffer events;
    NativeArcadeSillyType0fInput input;
    NativeArcadeSillyType0fResult result = {0};
    Fixture fixture;
    size_t aux;
    fixture_init(&fixture);
    players_init(players);
    native_arcade_silly_type0f_state_init(&state, 3);
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    460, 508, 500);
    activate_record(&state, 1, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    396, 468, 550);
    activate_record(&state, 2, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    332, 468, 500);
    activate_record(&state, 3, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    444, 508, 500);
    for (aux = 0; aux < 3; ++aux) {
        state.records[3].aux[aux].leading = (uint16_t)(0x2200 + aux);
        memset(state.records[3].aux[aux].retained, UINT8_C(0x5a), 4);
    }
    fixture.terrain_height[0] = INT32_C(501) << 16;
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "terrain suffix fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 19, 100);
    input = body_input(&fixture);
    CHECK(transact(&state, players, &events, &input, &result),
          "terrain suffix transaction succeeds");
    CHECK(result.impacts == 1 && result.events_appended == 2 &&
              state.records[0].state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING &&
              state.records[0].animation_cursor == UINT32_C(0x224e2) &&
              state.records[0].animation_divisor == 1 &&
              state.records[0].animation_tick == 0 &&
              state.records[0].y == (INT32_C(508) << 16),
          "strict terrain penetration restores masked old Y and enters state 2");
    CHECK(events.count == 2 &&
              events.items[0].command == UINT8_C(0x59) &&
              events.items[0].kind == NATIVE_ARCADE_SILLY_TYPE0F_EVENT_TERRAIN &&
              events.items[0].slot == 1 &&
              events.items[1].command == UINT8_C(0x59) &&
              events.items[1].slot == 2 &&
              events.items[0].sequence == 101 &&
              events.items[1].sequence == 102,
          "sticky D3 emits raw 59 only for qualifying current/later suffix slots");
    CHECK(state.records[0].packed_screen == UINT32_C(0x00b80064) &&
              (uint16_t)state.records[1].packed_screen == UINT16_C(203) &&
              (uint16_t)state.records[2].packed_screen == UINT16_C(185),
          "projection uses exact wrapped cross/down decomposition after movement");
    for (aux = 0; aux < 3; ++aux) {
        CHECK(state.records[0].aux[aux].leading ==
                  (uint16_t)(0x1000 + aux) &&
                  state.records[1].aux[aux].leading ==
                  (uint16_t)(0x1003 + aux) &&
                  state.records[2].aux[aux].leading ==
                  (uint16_t)(0x1006 + aux),
              "qualified x/y cells receive injected aux decomposition %zu", aux);
        CHECK(state.records[3].aux[aux].leading == 0 &&
                  state.records[3].aux[aux].retained[0] == UINT8_C(0x5a),
              "unqualified projection clears aux leading word only %zu", aux);
    }

    fixture_init(&fixture);
    native_arcade_silly_type0f_state_init(&state, 4);
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    396, 468, 500);
    fixture.terrain_height[0] = INT32_C(500) << 16;
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "equal-terrain fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
    input = body_input(&fixture);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result) &&
              state.records[0].state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING &&
              result.impacts == 0 && events.count == 0,
          "terrain equality is not an impact; comparison is strictly greater");

    fixture_init(&fixture);
    native_arcade_silly_type0f_state_init(&state, 5);
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    396, 468, 500);
    activate_record(&state, 1, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    332, 468, 500);
    fixture.terrain_height[1] = INT32_C(501) << 16;
    CHECK(native_arcade_silly_type0f_state_reseal(&state),
          "suffix direction fixture reseals");
    native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
    input = body_input(&fixture);
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result) &&
              events.count == 1 && events.items[0].slot == 1,
          "impact at slot 1 cannot retroactively emit raw 59 for slot 0");
}

static void test_despawn_registry_and_callback_failures(void)
{
    static const uint32_t ending_cursors[] = {
        UINT32_C(0x2253e), UINT32_C(0x22552),
    };
    size_t case_index;
    for (case_index = 0; case_index < COUNT(ending_cursors); ++case_index) {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        Fixture fixture;
        fixture_init(&fixture);
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, 1);
        activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING,
                        396, 468, 500);
        state.records[0].animation_cursor = ending_cursors[case_index];
        state.records[0].animation_divisor = case_index == 0 ? 1 : 4;
        state.records[0].animation_tick = case_index == 0 ? 0 : 3;
        state.registry[0] = UINT8_C(0x80);
        state.registry[1] = 0;
        state.registry[2] = UINT8_C(0x81);
        state.registry[3] = UINT8_MAX;
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "ending case %zu reseals", case_index);
        native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
        input = body_input(&fixture);
        CHECK(transact(&state, players, &events, &input, &result),
              "ending case %zu transaction", case_index);
        CHECK(state.records[0].active == 0 && result.despawned == 1 &&
                  state.registry[0] == UINT8_C(0x80) &&
                  state.registry[1] == UINT8_C(0x81) &&
                  state.registry[2] == UINT8_MAX,
              "ending case %zu unregisters and shifts exact registry suffix",
              case_index);
        CHECK(fixture.projection_calls[0] == 1,
              "ending case %zu still projects on its terminal body", case_index);
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fState before;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        NativeArcadeSillyType0fPlan plan;
        Fixture fixture;
        fixture_init(&fixture);
        fixture.fail_projection = 1;
        players_init(players);
        native_arcade_silly_type0f_state_init(&state, 1);
        activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                        396, 468, 500);
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "projection-failure fixture reseals");
        before = state;
        native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
        input = body_input(&fixture);
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result) &&
                  memcmp(&state, &before, sizeof(state)) == 0,
              "projection callback failure leaves certified state unchanged");

        fixture_init(&fixture);
        fixture.mutate_projection_record = 1;
        input = body_input(&fixture);
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result) &&
                  memcmp(&state, &before, sizeof(state)) == 0,
              "projector cannot mutate its const local record authority");

        fixture_init(&fixture);
        fixture.fail_terrain = 1;
        input = body_input(&fixture);
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result) &&
                  memcmp(&state, &before, sizeof(state)) == 0,
              "terrain callback failure leaves certified state unchanged");
    }
}

static void test_collision_boundaries_multihit_and_two_players(void)
{
    static const struct BoundaryCase {
        int16_t x;
        int16_t y;
        uint8_t hit;
    } cases[] = {
        {94, 196, 1}, {105, 207, 1}, {93, 200, 0},
        {106, 200, 0}, {100, 195, 0}, {100, 208, 0},
    };
    size_t case_index;
    for (case_index = 0; case_index < COUNT(cases); ++case_index) {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input = collision_input(0);
        NativeArcadeSillyType0fResult result = {0};
        players_init(players);
        players[0].x = (int32_t)((uint32_t)(uint16_t)cases[case_index].x << 16);
        players[0].y = (int32_t)((uint32_t)(uint16_t)cases[case_index].y << 16);
        native_arcade_silly_type0f_state_init(&state, 1);
        activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                        100, 200, 500);
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "collision boundary case %zu reseals", case_index);
        native_arcade_silly_type0f_event_buffer_init(
            &events, cases[case_index].hit, 20);
        CHECK(transact(&state, players, &events, &input, &result),
              "collision boundary case %zu transaction", case_index);
        CHECK(result.hits == cases[case_index].hit &&
                  events.count == cases[case_index].hit,
              "collision boundary case %zu exact strict rectangle",
              case_index);
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input = collision_input(0);
        NativeArcadeSillyType0fResult result = {0};
        players_init(players);
        players[0].x = INT32_C(100) << 16;
        players[0].y = INT32_C(200) << 16;
        players[1].x = players[0].x;
        players[1].y = players[0].y;
        players[1].state = 7;
        players[1].counter_57 = 9;
        native_arcade_silly_type0f_state_init(&state, 1);
        for (case_index = 0; case_index < 10; ++case_index) {
            activate_record(&state, (uint8_t)case_index,
                            NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                            100, 200, 500);
        }
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "ten-way collision fixture reseals");
        native_arcade_silly_type0f_event_buffer_init(&events, 10, 30);
        CHECK(transact(&state, players, &events, &input, &result),
              "ten-way collision transaction succeeds");
        CHECK(result.hits == 10 && result.events_appended == 10 &&
                  players[0].state == UINT8_C(0x0b) &&
                  players[0].counter_57 == UINT8_C(0x66) &&
                  players[1].state == 7 && players[1].counter_57 == 9,
              "multi-hit sets only target player fields and reports all hits");
        for (case_index = 0; case_index < 10; ++case_index) {
            CHECK(state.records[case_index].state ==
                      NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING &&
                      state.records[case_index].animation_cursor ==
                          UINT32_C(0x22546) &&
                      state.records[case_index].animation_divisor == 4 &&
                      state.records[case_index].animation_tick == 0,
                  "multi-hit slot %zu enters exact hit ending", case_index);
            CHECK(events.items[case_index].slot == case_index &&
                      events.items[case_index].command == UINT8_C(0x3e) &&
                      events.items[case_index].kind ==
                          NATIVE_ARCADE_SILLY_TYPE0F_EVENT_PLAYER_HIT &&
                      events.items[case_index].sequence == 31 + case_index,
                  "multi-hit raw 3E event %zu is ascending and sequenced",
                  case_index);
        }
        input.player_slot = 1;
        memset(&result, 0, sizeof(result));
        CHECK(transact(&state, players, &events, &input, &result) &&
                  result.hits == 0 && players[1].state == 7 &&
                  players[1].counter_57 == 9,
              "second player sees no hit after first player changed all actors to state 2");
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fState before;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fPlayer players_before[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fEventBuffer events_before;
        NativeArcadeSillyType0fInput input = collision_input(0);
        NativeArcadeSillyType0fResult result = {0};
        NativeArcadeSillyType0fPlan plan;
        players_init(players);
        players[0].x = INT32_C(100) << 16;
        players[0].y = INT32_C(200) << 16;
        native_arcade_silly_type0f_state_init(&state, 1);
        for (case_index = 0; case_index < 10; ++case_index) {
            activate_record(&state, (uint8_t)case_index,
                            NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                            100, 200, 500);
        }
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "collision capacity fixture reseals");
        native_arcade_silly_type0f_event_buffer_init(&events, 9, 0);
        before = state;
        memcpy(players_before, players, sizeof(players));
        events_before = events;
        native_arcade_silly_type0f_plan_init(&plan);
        CHECK(!native_arcade_silly_type0f_prepare(
                  &plan, &state, players, &events, &input, &result) &&
                  memcmp(&state, &before, sizeof(state)) == 0 &&
                  memcmp(players, players_before, sizeof(players)) == 0 &&
                  memcmp(&events, &events_before, sizeof(events)) == 0,
              "multi-hit raw-event shortage preflights with full rollback");
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input = collision_input(0);
        NativeArcadeSillyType0fResult result = {0};
        players_init(players);
        players[0].x = (int32_t)(UINT32_C(0x8000) << 16);
        players[0].y = 0;
        native_arcade_silly_type0f_state_init(&state, 1);
        activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                        INT16_MIN, 0, 500);
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "wrapped collision bound fixture reseals");
        native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
        CHECK(transact(&state, players, &events, &input, &result) &&
                  result.hits == 0,
              "collision lower/upper arithmetic preserves 68000 word wrapping");
    }

    {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fInput input = collision_input(0);
        NativeArcadeSillyType0fResult result = {0};
        players_init(players);
        players[0].x = INT32_C(100) << 16;
        players[0].y = INT32_C(200) << 16;
        native_arcade_silly_type0f_state_init(&state, 1);
        activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO,
                        100, 200, 500);
        activate_record(&state, 1, NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING,
                        100, 200, 500);
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "nonmoving collision fixture reseals");
        native_arcade_silly_type0f_event_buffer_init(&events, 0, 0);
        CHECK(transact(&state, players, &events, &input, &result) &&
                  result.hits == 0 && players[0].state == 0,
              "collision accepts active state 0 only");
    }
}

static void test_raw_event_capacity_19_and_order(void)
{
    static const uint8_t capacities[] = {19, 18};
    size_t capacity_case;
    for (capacity_case = 0; capacity_case < COUNT(capacities);
         ++capacity_case) {
        NativeArcadeSillyType0fState state;
        NativeArcadeSillyType0fState before;
        NativeArcadeSillyType0fPlayer players[2];
        NativeArcadeSillyType0fEventBuffer events;
        NativeArcadeSillyType0fEventBuffer events_before;
        NativeArcadeSillyType0fInput input;
        NativeArcadeSillyType0fResult result = {0};
        Fixture fixture;
        size_t slot;
        fixture_init(&fixture);
        players_init(players);
        players[0].x = INT32_C(100) << 16;
        players[0].y = INT32_C(200) << 16;
        native_arcade_silly_type0f_state_init(&state, 1);
        for (slot = 0; slot < 9; ++slot) {
            activate_record(&state, (uint8_t)slot,
                            NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                            100, 200, 500);
        }
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "capacity-%u collision prefix reseals", capacities[capacity_case]);
        native_arcade_silly_type0f_event_buffer_init(
            &events, capacities[capacity_case], 1000);
        input = collision_input(0);
        CHECK(transact(&state, players, &events, &input, &result) &&
                  events.count == 9,
              "capacity-%u creates exact nine-event collision prefix",
              capacities[capacity_case]);

        for (slot = 0; slot < 9; ++slot) {
            NativeArcadeSillyType0fRecord *record = &state.records[slot];
            record->state = NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING;
            record->animation_cursor = NATIVE_ARCADE_SILLY_TYPE0F_ANIM_MOVING;
            record->animation_tick = 0;
            record->animation_divisor = 4;
            record->velocity_y = -INT32_C(0x20000);
            record->dwell = 1;
            record->x = INT32_C(332) << 16;
            record->y = INT32_C(468) << 16;
            record->z = INT32_C(500) << 16;
        }
        activate_record(&state, 9, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                        332, 468, 500);
        fixture.terrain_height[0] = INT32_C(501) << 16;
        CHECK(native_arcade_silly_type0f_state_reseal(&state),
              "capacity-%u ten-event terrain suffix reseals",
              capacities[capacity_case]);
        before = state;
        events_before = events;
        input = body_input(&fixture);
        memset(&result, 0, sizeof(result));
        if (capacities[capacity_case] == 19) {
            CHECK(transact(&state, players, &events, &input, &result),
                  "certified 19-event transaction succeeds");
            CHECK(events.count == 19 && result.impacts == 1 &&
                      result.events_appended == 10,
                  "nine collision plus ten sticky terrain events fill capacity 19");
            for (slot = 0; slot < 9; ++slot) {
                CHECK(events.items[slot].command == UINT8_C(0x3e) &&
                          events.items[slot].slot == slot,
                      "capacity prefix collision event %zu order", slot);
            }
            for (slot = 0; slot < 10; ++slot) {
                CHECK(events.items[9 + slot].command == UINT8_C(0x59) &&
                          events.items[9 + slot].slot == slot &&
                          events.items[9 + slot].sequence == 1010 + slot,
                      "capacity suffix terrain event %zu order", slot);
            }
        } else {
            NativeArcadeSillyType0fPlan plan;
            native_arcade_silly_type0f_plan_init(&plan);
            CHECK(!native_arcade_silly_type0f_prepare(
                      &plan, &state, players, &events, &input, &result) &&
                      memcmp(&state, &before, sizeof(state)) == 0 &&
                      memcmp(&events, &events_before, sizeof(events)) == 0,
                  "capacity 18 rejects tenth suffix event with full rollback");
        }
    }
}

static void test_plan_snapshot_alias_copy_tamper_and_retry(void)
{
    NativeArcadeSillyType0fState state;
    NativeArcadeSillyType0fState state_before;
    NativeArcadeSillyType0fState wrong_state;
    NativeArcadeSillyType0fPlayer players[2];
    NativeArcadeSillyType0fPlayer players_before[2];
    NativeArcadeSillyType0fEventBuffer events;
    NativeArcadeSillyType0fEventBuffer events_before;
    NativeArcadeSillyType0fInput input;
    NativeArcadeSillyType0fInput input_before;
    NativeArcadeSillyType0fResult result = {0};
    NativeArcadeSillyType0fResult result_before;
    NativeArcadeSillyType0fPlan plan;
    NativeArcadeSillyType0fPlan plan_before;
    NativeArcadeSillyType0fPlan copied;
    Fixture fixture;
    fixture_init(&fixture);
    players_init(players);
    native_arcade_silly_type0f_state_init(&state, 1);
    native_arcade_silly_type0f_event_buffer_init(&events, 2, 0);
    input = body_input(&fixture);
    input.spawn_gate = 1;
    state_before = state;
    memcpy(players_before, players, sizeof(players));
    events_before = events;
    input_before = input;
    result_before = result;
    native_arcade_silly_type0f_plan_init(&plan);
    CHECK(native_arcade_silly_type0f_prepare(
              &plan, &state, players, &events, &input, &result),
          "adversary base prepare succeeds");
    plan_before = plan;
    CHECK(!native_arcade_silly_type0f_prepare(
              &plan, &state, players, &events, &input, &result) &&
              memcmp(&plan, &plan_before, sizeof(plan)) == 0,
          "pending plan cannot be replaced by a second prepare");

    copied = plan;
    CHECK(!native_arcade_silly_type0f_commit(
              &copied, &state, players, &events, &result),
          "byte-copied address-bound plan cannot commit");
    wrong_state = state;
    CHECK(!native_arcade_silly_type0f_commit(
              &plan, &wrong_state, players, &events, &result),
          "copied output state address cannot receive publication");

    state.rng ^= UINT16_C(1);
    CHECK(native_arcade_silly_type0f_state_reseal(&state) &&
              !native_arcade_silly_type0f_commit(
                  &plan, &state, players, &events, &result),
          "stale resealed state rejects commit");
    state = state_before;
    players[0].state = 1;
    CHECK(!native_arcade_silly_type0f_commit(
              &plan, &state, players, &events, &result),
          "stale player snapshot rejects commit");
    memcpy(players, players_before, sizeof(players));
    native_arcade_silly_type0f_event_buffer_init(&events, 2, 1);
    CHECK(!native_arcade_silly_type0f_commit(
              &plan, &state, players, &events, &result),
          "stale event sink rejects commit");
    events = events_before;
    input.body_counter = 1;
    CHECK(!native_arcade_silly_type0f_commit(
              &plan, &state, players, &events, &result),
          "stale input authority rejects commit");
    input = input_before;
    result.reserved = 1;
    CHECK(!native_arcade_silly_type0f_commit(
              &plan, &state, players, &events, &result),
          "stale result slot rejects commit");
    result = result_before;

    plan.opaque[100] ^= UINT8_C(1);
    CHECK(!native_arcade_silly_type0f_commit(
              &plan, &state, players, &events, &result),
          "sealed staged-byte tamper rejects commit");
    plan = plan_before;
    plan.opaque[sizeof(plan.opaque) - 1] = 1;
    CHECK(!native_arcade_silly_type0f_commit(
              &plan, &state, players, &events, &result),
          "nonzero opaque tail rejects commit");
    plan = plan_before;

    CHECK(memcmp(&state, &state_before, sizeof(state)) == 0 &&
              memcmp(players, players_before, sizeof(players)) == 0 &&
              memcmp(&events, &events_before, sizeof(events)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0,
          "all stale/copy/tamper attempts leave outputs byte-identical");
    CHECK(native_arcade_silly_type0f_commit(
              &plan, &state, players, &events, &result),
          "original exact plan remains retryable and commits once");
    CHECK(result.spawned == 2 && events.count == 2 &&
              !native_arcade_silly_type0f_commit(
                  &plan, &state, players, &events, &result),
          "successful commit clears plan and rejects double use");

    native_arcade_silly_type0f_state_init(&state, 1);
    native_arcade_silly_type0f_event_buffer_init(&events, 2, 0);
    memset(&result, 0, sizeof(result));
    input = body_input(&fixture);
    native_arcade_silly_type0f_plan_init(&plan);
    CHECK(!native_arcade_silly_type0f_prepare(
              &plan, &state, players, &events, &input,
              (NativeArcadeSillyType0fResult *)(void *)&state.records[0]),
          "result alias over source state rejects prepare");
    CHECK(!native_arcade_silly_type0f_prepare(
              (NativeArcadeSillyType0fPlan *)(void *)&state,
              &state, players, &events, &input, &result),
          "plan alias over source state rejects prepare");
    CHECK(!native_arcade_silly_type0f_prepare(
              &plan, &state,
              (NativeArcadeSillyType0fPlayer *)(void *)&state.records[0],
              &events, &input, &result),
          "player alias over source state rejects prepare");
    input = body_input(&fixture);
    input.terrain_context = &state;
    native_arcade_silly_type0f_plan_init(&plan);
    CHECK(!native_arcade_silly_type0f_prepare(
              &plan, &state, players, &events, &input, &result),
          "callback context pointing into source state rejects before callback");
    input = body_input(&fixture);
    input.aux_context = &plan;
    CHECK(!native_arcade_silly_type0f_prepare(
              &plan, &state, players, &events, &input, &result),
          "callback context pointing into plan storage rejects before callback");
}

static void test_validation_and_no_effect_races(void)
{
    NativeArcadeSillyType0fState state;
    NativeArcadeSillyType0fState before;
    NativeArcadeSillyType0fPlayer players[2];
    NativeArcadeSillyType0fEventBuffer events;
    NativeArcadeSillyType0fEventBuffer events_before;
    NativeArcadeSillyType0fInput input;
    NativeArcadeSillyType0fResult result = {0};
    Fixture fixture;
    fixture_init(&fixture);
    players_init(players);
    native_arcade_silly_type0f_state_init(&state, 1);
    native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
    before = state;
    events_before = events;
    input = body_input(&fixture);
    input.race = 3;
    input.spawn_gate = 1;
    CHECK(transact(&state, players, &events, &input, &result) &&
              memcmp(&state, &before, sizeof(state)) == 0 &&
              memcmp(&events, &events_before, sizeof(events)) == 0 &&
              fixture.terrain_calls[0] == 0 &&
              fixture.projection_calls[0] == 0,
          "non-Silly body is exact no-effect and invokes no callbacks");

    input = collision_input(0);
    input.race = 5;
    memset(&result, 0, sizeof(result));
    CHECK(transact(&state, players, &events, &input, &result) &&
              result.hits == 0,
          "non-Silly collision is exact no-effect");

    native_arcade_silly_type0f_state_init(&state, 1);
    state.records[0].index = 1;
    CHECK(!native_arcade_silly_type0f_state_reseal(&state),
          "mutable slot id cannot reseal");
    native_arcade_silly_type0f_state_init(&state, 1);
    state.reserved[0] = 1;
    CHECK(!native_arcade_silly_type0f_state_reseal(&state),
          "nonzero state reserved byte cannot reseal");
    native_arcade_silly_type0f_state_init(&state, 1);
    activate_record(&state, 0, NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING,
                    0, 0, 0);
    state.records[0].animation_tick = 4;
    CHECK(!native_arcade_silly_type0f_state_reseal(&state),
          "unreachable tick/divisor pair cannot reseal");
    native_arcade_silly_type0f_state_init(&state, 1);
    state.registry[0] = 0;
    CHECK(!native_arcade_silly_type0f_state_reseal(&state),
          "registry/local-active mismatch cannot reseal");

    native_arcade_silly_type0f_event_buffer_init(&events, 19, 0);
    events.count = 1;
    CHECK(!native_arcade_silly_type0f_event_buffer_valid(&events),
          "event count cannot underflow last-sequence history");
    native_arcade_silly_type0f_event_buffer_init(&events, 20, 0);
    CHECK(!native_arcade_silly_type0f_event_buffer_valid(&events),
          "oversized event capacity is invalid");
}

int main(void)
{
    test_layout_and_provenance();
    test_gate_tick_spawn_and_external_band_sequence();
    test_all_sources_slots_and_pass_gap();
    test_registry_and_event_preflight();
    test_animation_motion_same_x_and_rng();
    test_all_rng_seeds();
    test_terrain_projection_aux_and_sticky_suffix();
    test_despawn_registry_and_callback_failures();
    test_collision_boundaries_multihit_and_two_players();
    test_raw_event_capacity_19_and_order();
    test_plan_snapshot_alias_copy_tamper_and_retry();
    test_validation_and_no_effect_races();
    if (failures != 0) {
        fprintf(stderr, "%d native arcade Silly type-0F pool test(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade Silly type-0F pool tests passed");
    return 0;
}
