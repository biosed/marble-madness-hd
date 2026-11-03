#include "native_arcade_silly_bonus_pool.h"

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

typedef struct Fixture {
    NativeArcadeSillyBonusPool pool;
    NativeArcadeSillyBonusRegistry registry;
    NativeArcadeSillyBonusPlayers players;
    NativeArcadeSillyBonusEffects effects;
    NativeArcadeSillyBonusResult result;
} Fixture;

static NativeArcadeSillyBonusRequest request_for(uint8_t action)
{
    NativeArcadeSillyBonusRequest request;
    memset(&request, 0, sizeof(request));
    request.action = action;
    request.race = NATIVE_ARCADE_SILLY_BONUS_RACE;
    return request;
}

static void fixture_init(Fixture *fixture, uint16_t seed,
                         uint8_t player_count, uint8_t effect_capacity)
{
    native_arcade_silly_bonus_pool_init(&fixture->pool, seed);
    native_arcade_silly_bonus_registry_init(&fixture->registry);
    native_arcade_silly_bonus_players_init(&fixture->players, player_count);
    native_arcade_silly_bonus_effects_init(&fixture->effects, effect_capacity, 0);
    memset(&fixture->result, 0, sizeof(fixture->result));
}

static bool transact(Fixture *fixture,
                     const NativeArcadeSillyBonusRequest *request)
{
    NativeArcadeSillyBonusPlan plan;
    native_arcade_silly_bonus_plan_init(&plan);
    return native_arcade_silly_bonus_prepare(
               &plan, &fixture->pool, &fixture->registry, &fixture->players,
               &fixture->effects, request, &fixture->result) &&
           native_arcade_silly_bonus_commit(
               &plan, &fixture->pool, &fixture->registry, &fixture->players,
               &fixture->effects, &fixture->result);
}

static bool enter(Fixture *fixture, int16_t render_origin)
{
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND);
    request.old_band = 0x1c;
    request.new_band = 0x1d;
    request.render_origin = render_origin;
    return transact(fixture, &request);
}

static bool leave(Fixture *fixture)
{
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND);
    request.old_band = 0x38;
    request.new_band = 0x39;
    return transact(fixture, &request);
}

static uint8_t expected_type(size_t slot)
{
    return (uint8_t)(slot < 3 ? 7 : slot < 6 ? 8 : 9);
}

static int16_t high_word(int32_t value)
{
    return (int16_t)((uint32_t)value >> 16);
}

/*
 * Independent instruction-shaped oracle for ROM $13A98.  Keep this separate
 * from the owner implementation: it models D0/D1/D2/D3 and the 32-bit ROL
 * directly, including the zero-seed substitution and repeated subtraction.
 */
static uint16_t reference_bounded_rng(uint16_t initial, uint16_t bound,
                                      uint16_t *next_state)
{
    uint16_t state = initial;
    uint16_t shifted_bound = bound;
    uint32_t d3 = UINT32_C(0xffff0000);
    uint16_t value;
    do {
        uint8_t d2 = (uint8_t)((state >> 8) ^ (state & UINT16_C(0x00ff)));
        if (d2 == 0) d2 = UINT8_C(0x40);
        state = (uint16_t)((uint16_t)(state << 1) |
                           (uint16_t)((d2 >> 6) & UINT8_C(1)));
        d3 = (d3 << 1) | (d3 >> 31);
        shifted_bound = (uint16_t)(shifted_bound >> 1);
    } while (shifted_bound != 0);
    *next_state = state;
    if (bound == 0) return state;
    value = (uint16_t)(state & (uint16_t)d3);
    while (value >= bound) value = (uint16_t)(value - bound);
    return value;
}

static void test_exhaustive_bounded_rng(void)
{
    static const uint16_t bounds[] = {32, 5, 2, 4};
    static const uint64_t expected_hashes[] = {
        UINT64_C(0xdcdb7fe32ec602c5), UINT64_C(0x6d5405f9bb6230a5),
        UINT64_C(0x42b39836ae60df25), UINT64_C(0x5b4a403600be3c25),
    };
    size_t bound_index;

    for (bound_index = 0; bound_index < sizeof(bounds) / sizeof(bounds[0]);
         ++bound_index) {
        uint64_t hash = UINT64_C(14695981039346656037);
        uint32_t initial;
        bool exact = true;
        for (initial = 0; initial <= UINT16_MAX; ++initial) {
            uint16_t expected_state;
            uint16_t actual_state = (uint16_t)initial;
            uint16_t expected = reference_bounded_rng(
                (uint16_t)initial, bounds[bound_index], &expected_state);
            uint16_t actual = native_arcade_silly_bonus_bounded_rng(
                &actual_state, bounds[bound_index]);
            if (actual_state != expected_state || actual != expected) {
                exact = false;
                break;
            }
            hash ^= actual_state;
            hash *= UINT64_C(1099511628211);
            hash ^= actual;
            hash *= UINT64_C(1099511628211);
        }
        CHECK(exact, "bounded RNG matches the independent exhaustive vector");
        CHECK(hash == expected_hashes[bound_index],
              "bounded RNG exhaustive vector hash is pinned");
    }
    {
        uint16_t state = UINT16_C(0x1234);
        CHECK(native_arcade_silly_bonus_bounded_rng(&state, 32) == 19 &&
                  state == UINT16_C(0x8d13),
              "bounded RNG pins the nontrivial review witness");
        state = 0;
        CHECK(native_arcade_silly_bonus_bounded_rng(&state, 32) == 0 &&
                  state == UINT16_C(0x0020),
              "bounded RNG pins the zero-seed review witness");
    }
}

static void set_player_position(Fixture *fixture, size_t player,
                                int16_t x, int16_t y)
{
    fixture->players.items[player].x = (int32_t)((uint32_t)(uint16_t)x << 16);
    fixture->players.items[player].y = (int32_t)((uint32_t)(uint16_t)y << 16);
    fixture->players.items[player].layer = 1;
    CHECK(native_arcade_silly_bonus_players_reseal(&fixture->players),
          "player position reseals");
}

static void overlap_all(Fixture *fixture, int16_t x, int16_t y)
{
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_SILLY_BONUS_RECORDS; ++index) {
        fixture->pool.records[index].x =
            (int32_t)((uint32_t)(uint16_t)x << 16);
        fixture->pool.records[index].y =
            (int32_t)((uint32_t)(uint16_t)y << 16);
        fixture->pool.records[index].state = 0;
    }
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture->pool),
          "overlap pool reseals");
}

static void set_state_2(NativeArcadeSillyBonusRecord *record)
{
    record->state = 2;
    record->velocity_x = 0;
    record->velocity_y = 0;
    record->animation_cursor = record->type == 7   ? UINT32_C(0x21f7a)
                               : record->type == 8 ? UINT32_C(0x21a62)
                                                   : UINT32_C(0x21efe);
}

static void set_state_0(NativeArcadeSillyBonusRecord *record)
{
    record->state = 0;
    record->velocity_x = 0;
    record->velocity_y = 0;
    record->animation_cursor = record->type == 7   ? UINT32_C(0x21f72)
                               : record->type == 8 ? UINT32_C(0x2194e)
                                                   : UINT32_C(0x21f06);
}

static void test_source_pins_and_layout(void)
{
    CHECK(sizeof(NativeArcadeSillyBonusRecord) == 0x28,
          "record stride is exact");
    CHECK(offsetof(NativeArcadeSillyBonusRecord, active) == 0x18 &&
              offsetof(NativeArcadeSillyBonusRecord, slot) == 0x19 &&
              offsetof(NativeArcadeSillyBonusRecord, state) == 0x1a &&
              offsetof(NativeArcadeSillyBonusRecord, four_step_counter) == 0x1b &&
              offsetof(NativeArcadeSillyBonusRecord, animation_cursor) == 0x1c &&
              offsetof(NativeArcadeSillyBonusRecord, packed_screen) == 0x20 &&
              offsetof(NativeArcadeSillyBonusRecord, animation_tick) == 0x24 &&
              offsetof(NativeArcadeSillyBonusRecord, type) == 0x25 &&
              offsetof(NativeArcadeSillyBonusRecord, direction) == 0x26 &&
              offsetof(NativeArcadeSillyBonusRecord, retained_27) == 0x27,
          "record offsets are exact");
    CHECK(NATIVE_ARCADE_SILLY_BONUS_RAM_LAST -
                  NATIVE_ARCADE_SILLY_BONUS_RAM_FIRST ==
              9 * 0x28,
          "RAM span pins exactly nine records");
    CHECK(NATIVE_ARCADE_SILLY_BONUS_MASK_DIRECTION_LAST -
                  NATIVE_ARCADE_SILLY_BONUS_MASK_DIRECTION_FIRST ==
              96 &&
              NATIVE_ARCADE_SILLY_BONUS_ANIMATION_BYTES == 360 &&
              NATIVE_ARCADE_SILLY_BONUS_SCORE_TABLE_LAST -
                      NATIVE_ARCADE_SILLY_BONUS_SCORE_TABLE_FIRST ==
                  34,
          "table spans are exact");
    CHECK(NATIVE_ARCADE_SILLY_BONUS_BOUNDED_RNG_LAST -
                  NATIVE_ARCADE_SILLY_BONUS_BOUNDED_RNG_FIRST ==
              0x46 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_BOUNDED_RNG_SHA256,
                     "29f9d02bf60a6d23417b71d35af9a3384dd603484b0ab0e7b44f08aa6e8a59ac") ==
                  0,
          "bounded RNG routine span and full hash are exact");
    CHECK(strcmp(NATIVE_ARCADE_SILLY_BONUS_MAIN68K_SHA256,
                 "847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684") == 0 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_ANIMATION_SHA256,
                     "f1bec96323cd4891d73b798d8ceb8940a9c68843cac167e2261fa658e13cbe1a") == 0 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_MASK_DIRECTION_SHA256,
                     "0833040aa73160fd599968061b7e8043e4eff73c6f65ce58e5698aea1860077e") == 0 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_SCORE_TABLE_SHA256,
                     "20cbcd2df526fa56b383923d1b4e670fc6c244209459f3af1448d5c4ed0253b6") == 0,
          "authoritative ROM and table hashes are exact");
    CHECK(strcmp(NATIVE_ARCADE_SILLY_BONUS_INIT_SHA256,
                 "8cb4e78e3d9fd7d85c23219897af817f735f33a8a1d37c29577b29b097b28e75") == 0 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_CLEANUP_SHA256,
                     "d8b1d448484fe0f7ada1d66fafa90bb5bd180b9a421cfcab8ffc855504f4a8cd") == 0 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_BODY_SHA256,
                     "3c567be0b13ca6dafc24b230604be4a44eb8f4e463f062abb8f9a2ba40749770") == 0 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_COLLISION_SHA256,
                     "36aee5edf07cf35b76deae4327dc63101c3519ae185e4b8851582abc09b112e9") == 0 &&
              strcmp(NATIVE_ARCADE_SILLY_BONUS_PROJECTION_SHA256,
                     "826d55f9712239a392ca972fc20e61025cc2104f8d1c1d95a56d061403e2043a") == 0,
          "routine hashes are exact and full-width");
}

static void test_startup_enter_layout_and_grid(void)
{
    Fixture fixture;
    size_t index;
    fixture_init(&fixture, UINT16_C(0x1234), 2, 36);
    CHECK(native_arcade_silly_bonus_pool_valid(&fixture.pool) &&
              native_arcade_silly_bonus_registry_valid(&fixture.registry),
          "power-on owner and registry are valid");
    for (index = 0; index < 9; ++index) {
        CHECK(fixture.pool.records[index].slot == index &&
                  fixture.pool.records[index].active == 0,
              "startup assigns immutable slot ids and clears active");
    }
    CHECK(enter(&fixture, INT16_C(0x1234)), "band entry succeeds");
    CHECK(fixture.result.entered == 1 && fixture.registry.count == 9,
          "entry publishes nine registrations atomically");
    for (index = 0; index < 9; ++index) {
        NativeArcadeSillyBonusRecord *record = &fixture.pool.records[index];
        int16_t x = high_word(record->x);
        int16_t y = high_word(record->y);
        CHECK(record->active == 1 && record->slot == index &&
                  record->type == expected_type(index) && record->state == 0 &&
                  record->retained_velocity_z == 0 &&
                  record->z == INT32_C(0x3f6e0000) &&
                  record->four_step_counter == 0,
              "entry initializes every exact record field");
        CHECK(x >= 0x2ca && x <= 0x346 && ((x - 0x2ca) & 3) == 0 &&
                  y >= 0x2d2 && y <= 0x34e && ((y - 0x2d2) & 3) == 0,
              "entry placement lies on the exact RNG grid");
        CHECK(fixture.registry.entries[index].type == expected_type(index) &&
                  fixture.registry.entries[index].slot == index,
              "registry publication preserves exact type/slot order");
    }
    for (index = 0; index < 9; ++index) {
        size_t other;
        for (other = index + 1; other < 9; ++other) {
            int dx = high_word(fixture.pool.records[index].x) -
                     high_word(fixture.pool.records[other].x);
            int dy = high_word(fixture.pool.records[index].y) -
                     high_word(fixture.pool.records[other].y);
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            CHECK(dx >= 12 || dy >= 12,
                  "entry enforces strict active-record avoidance");
        }
    }
    CHECK(native_arcade_silly_bonus_pool_valid(&fixture.pool) &&
              native_arcade_silly_bonus_registry_valid(&fixture.registry),
          "entered owner remains sealed and valid");
}

static void test_band_boundaries_cleanup_and_retention(void)
{
    Fixture fixture;
    Fixture retained_a;
    Fixture retained_b;
    NativeArcadeSillyBonusPool before;
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND);
    size_t index;
    fixture_init(&fixture, 7, 1, 0);
    request.old_band = 0x1c;
    request.new_band = 0x1c;
    CHECK(transact(&fixture, &request) && fixture.registry.count == 0,
          "outside-to-outside boundary is a no-op");
    request.old_band = 0x1d;
    request.new_band = 0x38;
    CHECK(transact(&fixture, &request) && fixture.registry.count == 0,
          "inside-to-inside boundary is a no-op");
    request.old_band = 0x39;
    request.new_band = 0x38;
    CHECK(transact(&fixture, &request) && fixture.result.entered == 1,
          "upper inclusive boundary enters");
    fixture.pool.records[0].animation_tick = UINT8_C(0xa5);
    fixture.pool.records[0].retained_27 = UINT8_C(0x6c);
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "retention witness reseals");
    before = fixture.pool;
    CHECK(leave(&fixture), "upper boundary leave succeeds");
    CHECK(fixture.result.cleaned == 1 && fixture.registry.count == 0,
          "leave unregisters the complete pool");
    for (index = 0; index < 9; ++index) {
        NativeArcadeSillyBonusRecord expected = before.records[index];
        expected.active = 0;
        CHECK(memcmp(&fixture.pool.records[index], &expected,
                     sizeof(expected)) == 0,
              "cleanup changes only active in each record");
    }
    CHECK(fixture.pool.records[0].animation_tick == UINT8_C(0xa5) &&
              fixture.pool.records[0].retained_27 == UINT8_C(0x6c),
          "cleanup preserves retained tail fields");
    retained_a = fixture;
    retained_b = fixture;
    retained_a.pool.records[0].direction = 0;
    retained_b.pool.records[0].direction = 8;
    CHECK(native_arcade_silly_bonus_pool_reseal(&retained_a.pool) &&
              native_arcade_silly_bonus_pool_reseal(&retained_b.pool) &&
              enter(&retained_a, 0) && enter(&retained_b, 0),
          "retained-direction comparison re-enters");
    CHECK(retained_a.pool.records[0].direction !=
                  retained_b.pool.records[0].direction ||
              retained_a.pool.records[0].velocity_x !=
                  retained_b.pool.records[0].velocity_x ||
              retained_a.pool.records[0].velocity_y !=
                  retained_b.pool.records[0].velocity_y,
          "type-7 re-entry planner consumes retained direction instead of clearing it");
    CHECK(enter(&fixture, 0), "re-entry succeeds");
    CHECK(fixture.pool.records[0].animation_tick == UINT8_C(0xa5) &&
              fixture.pool.records[0].retained_27 == UINT8_C(0x6c),
          "re-entry does not clear animation tick or byte 27");
    request.old_band = 0x1c;
    request.new_band = 0x1d;
    before = fixture.pool;
    CHECK(transact(&fixture, &request) &&
              memcmp(&fixture.pool, &before, sizeof(before)) == 0,
          "entry routine returns early when any record is active");
}

static void test_animation_state_semantics_and_target_tie(void)
{
    Fixture fixture;
    Fixture reversed;
    NativeArcadeSillyBonusRequest body =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BODY);
    int32_t type8_x;
    int32_t type9_x;
    size_t index;
    fixture_init(&fixture, 0, 2, 0);
    CHECK(enter(&fixture, 0), "animation fixture enters");
    for (index = 0; index < 9; ++index) set_state_2(&fixture.pool.records[index]);
    fixture.pool.records[0].animation_cursor = UINT32_C(0x21f82);
    fixture.pool.records[0].animation_tick = 2;
    set_state_0(&fixture.pool.records[3]);
    fixture.pool.records[3].animation_tick = 2;
    fixture.pool.records[3].velocity_x = INT32_C(0x00040000);
    fixture.pool.records[3].animation_cursor = UINT32_C(0x2194e);
    set_state_0(&fixture.pool.records[6]);
    fixture.pool.records[6].animation_tick = 2;
    fixture.pool.records[6].velocity_x = -INT32_C(0x00040000);
    fixture.pool.records[6].animation_cursor = UINT32_C(0x21f2e);
    type8_x = fixture.pool.records[3].x;
    type9_x = fixture.pool.records[6].x;
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "animation witnesses reseal");
    CHECK(transact(&fixture, &body), "animation witness body succeeds");
    CHECK(fixture.pool.records[0].animation_cursor == UINT32_C(0x21f8a) &&
              fixture.pool.records[0].velocity_x == 0,
          "type 7 state 2 advances then loops through dispatcher");
    CHECK((uint32_t)fixture.pool.records[3].x ==
                  (uint32_t)type8_x + UINT32_C(0x00040000) &&
              fixture.pool.records[3].animation_tick == 0,
          "type 8 advances cursor and moves exactly at terminator");
    CHECK((uint32_t)fixture.pool.records[6].x ==
                  (uint32_t)type9_x - UINT32_C(0x00040000) &&
              fixture.pool.records[6].animation_tick == 0,
          "type 9 advances cursor and moves exactly at terminator");

    fixture_init(&fixture, 0, 2, 0);
    CHECK(enter(&fixture, 0), "target-tie fixture enters");
    for (index = 0; index < 9; ++index) set_state_2(&fixture.pool.records[index]);
    set_state_0(&fixture.pool.records[3]);
    fixture.pool.records[3].x = INT32_C(724) << 16;
    fixture.pool.records[3].y = INT32_C(780) << 16;
    fixture.pool.records[3].animation_tick = 0;
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "target-tie pool reseals");
    fixture.players.items[0].active = 1;
    fixture.players.items[0].layer = 1;
    fixture.players.items[0].z = INT32_C(0x3f6e0000);
    fixture.players.items[0].x = INT32_C(692) << 16;
    fixture.players.items[0].y = INT32_C(780) << 16;
    fixture.players.items[1] = fixture.players.items[0];
    fixture.players.items[1].x = INT32_C(756) << 16;
    CHECK(native_arcade_silly_bonus_players_reseal(&fixture.players),
          "target-tie players reseal");
    reversed = fixture;
    reversed.players.items[0].x = INT32_C(756) << 16;
    reversed.players.items[1].x = INT32_C(692) << 16;
    CHECK(native_arcade_silly_bonus_players_reseal(&reversed.players),
          "reversed tie players reseal");
    CHECK(transact(&fixture, &body) && transact(&reversed, &body),
          "both target-tie orders run");
    CHECK(fixture.pool.records[3].direction == 0 &&
              fixture.pool.records[3].velocity_x == INT32_C(0x00040000) &&
              reversed.pool.records[3].direction == 8 &&
              reversed.pool.records[3].velocity_x == -INT32_C(0x00040000),
          "nearest-player ties select the first active player exactly");

    reversed.pool.records[3].x = INT32_C(720) << 16;
    reversed.pool.records[3].y = INT32_C(776) << 16;
    set_state_0(&reversed.pool.records[3]);
    reversed.pool.records[3].animation_tick = 0;
    reversed.players.items[0].x = INT32_C(752) << 16;
    reversed.players.items[0].y = INT32_C(776) << 16;
    reversed.players.items[1].x = INT32_C(688) << 16;
    reversed.players.items[1].y = INT32_C(776) << 16;
    CHECK(native_arcade_silly_bonus_pool_reseal(&reversed.pool) &&
              native_arcade_silly_bonus_players_reseal(&reversed.players) &&
              transact(&reversed, &body),
          "forbidden-grid fallback witness runs");
    CHECK(reversed.pool.records[3].direction == 0 &&
              reversed.pool.records[3].velocity_x == INT32_C(0x00040000),
          "forbidden cardinal target is searched in exact deterministic order");
}

static void test_all_hits_effect_order_and_wrap(void)
{
    Fixture fixture;
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_COLLIDE_PLAYER);
    static const uint8_t raw_by_type[3] = {0x5b, 0x5a, 0x5c};
    size_t slot;
    fixture_init(&fixture, 0, 1, 36);
    CHECK(enter(&fixture, 0), "all-hit fixture enters");
    overlap_all(&fixture, 700, 710);
    set_player_position(&fixture, 0, 700, 710);
    fixture.players.items[0].timer_seconds = UINT16_C(0xfff0);
    fixture.players.items[0].score = UINT32_C(0xfffffff0);
    CHECK(native_arcade_silly_bonus_players_reseal(&fixture.players),
          "wrap player reseals");
    CHECK(transact(&fixture, &request), "nine-hit collision succeeds");
    CHECK(fixture.result.hit_count == 9 && fixture.result.effect_count == 36 &&
              fixture.result.first_effect_sequence == 1 &&
              fixture.effects.count == 36 && fixture.effects.last_sequence == 36,
          "nine hits reserve and publish exactly 36 ordered effects");
    CHECK(fixture.players.items[0].timer_seconds == UINT16_C(0x000b) &&
              fixture.players.items[0].score == UINT32_C(0x00001184) &&
              fixture.players.items[0].popup_code == 0x0e &&
              fixture.players.items[0].score_dirty == 1,
          "timer and score use uncapped 16/32-bit wrap with popup dirty writes");
    for (slot = 0; slot < 9; ++slot) {
        size_t base = slot * 4;
        uint8_t type = expected_type(slot);
        CHECK(fixture.pool.records[slot].state == 2 &&
                  fixture.pool.records[slot].velocity_x == 0 &&
                  fixture.pool.records[slot].velocity_y == 0,
              "every overlapping slot enters consumed state in slot order");
        CHECK(fixture.effects.items[base].effect_type ==
                      NATIVE_ARCADE_SILLY_BONUS_EFFECT_RAW_COMMAND &&
                  fixture.effects.items[base].raw_command ==
                      raw_by_type[type - 7] &&
                  fixture.effects.items[base + 1].effect_type ==
                      NATIVE_ARCADE_SILLY_BONUS_EFFECT_TIME_ADD &&
                  fixture.effects.items[base + 1].value == 3 &&
                  fixture.effects.items[base + 2].effect_type ==
                      NATIVE_ARCADE_SILLY_BONUS_EFFECT_POPUP &&
                  fixture.effects.items[base + 2].value == 0x0e &&
                  fixture.effects.items[base + 3].effect_type ==
                      NATIVE_ARCADE_SILLY_BONUS_EFFECT_SCORE_ADD &&
                  fixture.effects.items[base + 3].value == 500,
              "each hit preserves raw,time,popup,score event order");
        CHECK(fixture.effects.items[base].slot == slot &&
                  fixture.effects.items[base].record_type == type &&
                  fixture.effects.items[base].sequence == base + 1,
              "effect metadata pins ascending slots and sequence");
    }
    CHECK(fixture.pool.records[0].animation_cursor == UINT32_C(0x21f7a) &&
              fixture.pool.records[3].animation_cursor == UINT32_C(0x21a62) &&
              fixture.pool.records[6].animation_cursor == UINT32_C(0x21efe),
          "collision chooses exact state-2 animation cursors by numeric type");
}

static bool one_collision_at_delta(uint8_t slot, int16_t dx, int16_t dy)
{
    Fixture fixture;
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_COLLIDE_PLAYER);
    size_t index;
    fixture_init(&fixture, 0, 1, 4);
    if (!enter(&fixture, 0)) return false;
    for (index = 0; index < 9; ++index) set_state_2(&fixture.pool.records[index]);
    set_state_0(&fixture.pool.records[slot]);
    fixture.pool.records[slot].x = INT32_C(700) << 16;
    fixture.pool.records[slot].y = INT32_C(710) << 16;
    if (!native_arcade_silly_bonus_pool_reseal(&fixture.pool)) return false;
    set_player_position(&fixture, 0, (int16_t)(700 + dx), (int16_t)(710 + dy));
    if (!transact(&fixture, &request)) return false;
    return fixture.result.hit_count == 1;
}

static void test_strict_hitbox_boundaries(void)
{
    CHECK(one_collision_at_delta(0, 4, 4),
          "type 7 accepts strict interior +4/+4");
    CHECK(!one_collision_at_delta(0, 5, 0),
          "type 7 rejects exact X boundary 5");
    CHECK(!one_collision_at_delta(0, 0, -5),
          "type 7 rejects exact negative Y boundary -5");
    CHECK(one_collision_at_delta(3, -3, 3),
          "type 8 accepts strict interior -3/+3");
    CHECK(!one_collision_at_delta(3, -4, 0),
          "type 8 rejects exact X boundary -4");
    CHECK(one_collision_at_delta(6, 3, -3),
          "type 9 uses the same strict four-cell box");
    CHECK(!one_collision_at_delta(6, 0, 4),
          "type 9 rejects exact Y boundary 4");
}

static void test_two_player_first_consumption(void)
{
    Fixture fixture;
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_COLLIDE_PLAYER);
    size_t index;
    fixture_init(&fixture, 1, 2, 8);
    CHECK(enter(&fixture, 0), "two-player fixture enters");
    for (index = 0; index < 9; ++index) set_state_2(&fixture.pool.records[index]);
    set_state_0(&fixture.pool.records[4]);
    fixture.pool.records[4].x = INT32_C(720) << 16;
    fixture.pool.records[4].y = INT32_C(730) << 16;
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "two-player pool reseals");
    set_player_position(&fixture, 0, 720, 730);
    set_player_position(&fixture, 1, 720, 730);
    request.player_index = 0;
    CHECK(transact(&fixture, &request) && fixture.result.hit_count == 1,
          "ascending first player consumes overlap");
    request.player_index = 1;
    CHECK(transact(&fixture, &request) && fixture.result.hit_count == 0,
          "later player cannot collect consumed state-2 record");
    CHECK(fixture.players.items[0].timer_seconds == 3 &&
              fixture.players.items[0].score == 500 &&
              fixture.players.items[1].timer_seconds == 0 &&
              fixture.players.items[1].score == 0,
          "reward belongs only to the first collision pass");
}

static void test_body_animation_motion_projection_and_wrap(void)
{
    Fixture fixture;
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BODY);
    NativeArcadeSillyBonusRecord before;
    uint16_t expected_cross;
    uint16_t expected_down;
    size_t index;
    fixture_init(&fixture, 2, 1, 0);
    CHECK(enter(&fixture, 0), "body fixture enters");
    for (index = 1; index < 9; ++index) set_state_2(&fixture.pool.records[index]);
    fixture.pool.records[0].state = 0;
    fixture.pool.records[0].animation_tick = 0;
    fixture.pool.records[0].four_step_counter = 0;
    fixture.pool.records[0].x = INT32_MAX - 10;
    fixture.pool.records[0].y = INT32_MIN + 10;
    fixture.pool.records[0].velocity_x = 100;
    fixture.pool.records[0].velocity_y = -100;
    fixture.pool.records[0].animation_cursor = UINT32_C(0x21f72);
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "body wrap witness reseals");
    before = fixture.pool.records[0];
    CHECK(transact(&fixture, &request), "body one succeeds");
    CHECK(fixture.pool.records[0].x == before.x &&
              fixture.pool.records[0].animation_tick == 1,
          "state 0 waits until its third body");
    CHECK(transact(&fixture, &request), "body two succeeds");
    CHECK(fixture.pool.records[0].x == before.x &&
              fixture.pool.records[0].animation_tick == 2,
          "state 0 still waits on its second body");
    CHECK(transact(&fixture, &request), "body three succeeds");
    CHECK((uint32_t)fixture.pool.records[0].x ==
                  (uint32_t)before.x + UINT32_C(100) &&
              (uint32_t)fixture.pool.records[0].y ==
                  (uint32_t)before.y - UINT32_C(100) &&
              fixture.pool.records[0].four_step_counter == 1 &&
              fixture.pool.records[0].animation_cursor == UINT32_C(0x21f72),
          "type 7 moves with exact 32-bit wrap and no cursor advance");

    fixture.players.items[0].active = 1;
    fixture.players.items[0].layer = 1;
    fixture.players.items[0].z = INT32_C(0x3f6e0000);
    fixture.players.items[0].x = fixture.pool.records[0].x;
    fixture.players.items[0].y = fixture.pool.records[0].y;
    CHECK(native_arcade_silly_bonus_players_reseal(&fixture.players),
          "state-1 player reseals");
    CHECK(transact(&fixture, &request) && fixture.pool.records[0].state == 1 &&
              fixture.pool.records[0].animation_tick == 0,
          "matching active player switches every nonconsumed slot to state 1");

    fixture.pool.records[0].x = (int32_t)(UINT32_C(0x80000000));
    fixture.pool.records[0].y = INT32_C(0x7fff0000);
    fixture.pool.records[0].z = INT32_C(0x3f6e0000);
    fixture.pool.records[0].state = 2;
    fixture.pool.records[0].animation_cursor = UINT32_C(0x21f7a);
    fixture.pool.records[0].animation_tick = 0;
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "projection boundary pool reseals");
    request.render_origin = (int16_t)UINT16_C(0xfff0);
    CHECK(transact(&fixture, &request), "projection boundary body succeeds");
    expected_cross = (uint16_t)(UINT16_C(0x7fff) - UINT16_C(0x8000) +
                                UINT16_C(0x88));
    expected_down = (uint16_t)(UINT16_C(0x3f6e) + UINT16_C(0xfff0) +
                               UINT16_C(0x54));
    expected_down = (uint16_t)(expected_down - UINT16_C(0xffff));
    CHECK(fixture.pool.records[0].packed_screen ==
              ((uint32_t)expected_cross << 16 | expected_down),
          "projection preserves signed average and exact word wrapping");
}

static void test_capacity_registry_and_sequence_fail_closed(void)
{
    Fixture fixture;
    Fixture fresh_retry;
    Fixture ordered_cleanup;
    Fixture before;
    NativeArcadeSillyBonusRequest band =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND);
    NativeArcadeSillyBonusRequest collision =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_COLLIDE_PLAYER);
    NativeArcadeSillyBonusPlan plan;
    size_t index;
    fixture_init(&fixture, 1, 1, 35);
    fixture_init(&fresh_retry, 1, 1, 35);
    CHECK(enter(&fresh_retry, 0), "fresh RNG retry reference enters");
    for (index = 0; index < 23; ++index) {
        fixture.registry.entries[index].type = UINT8_C(0x80);
        fixture.registry.entries[index].slot = (uint8_t)index;
    }
    fixture.registry.count = 23;
    CHECK(native_arcade_silly_bonus_registry_reseal(&fixture.registry),
          "full shared registry witness reseals");
    band.old_band = 0x1c;
    band.new_band = 0x1d;
    before = fixture;
    native_arcade_silly_bonus_plan_init(&plan);
    CHECK(!native_arcade_silly_bonus_prepare(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &band, &fixture.result),
          "eight free registry slots reject nine-record publication");
    CHECK(memcmp(&fixture, &before, sizeof(fixture)) == 0 &&
              memcmp(&plan, &(NativeArcadeSillyBonusPlan){0}, sizeof(plan)) == 0,
          "registry exhaustion leaves every source/result/plan byte unchanged");
    memset(&fixture.registry.entries[22], 0,
           sizeof(fixture.registry.entries[22]));
    fixture.registry.count = 22;
    CHECK(native_arcade_silly_bonus_registry_reseal(&fixture.registry) &&
              transact(&fixture, &band) && fixture.registry.count == 31,
          "exactly nine free shared slots retry successfully");
    CHECK(memcmp(&fixture.pool, &fresh_retry.pool, sizeof(fixture.pool)) == 0,
          "failed preflight consumes no RNG before the exact retry");
    ordered_cleanup = fixture;
    CHECK(leave(&ordered_cleanup) && ordered_cleanup.registry.count == 22,
          "cleanup removes all nine exact owner pairs from a full registry");
    for (index = 0; index < 22; ++index) {
        CHECK(ordered_cleanup.registry.entries[index].type == UINT8_C(0x80) &&
                  ordered_cleanup.registry.entries[index].slot == index,
              "cleanup preserves unrelated shared-registry order");
    }
    overlap_all(&fixture, 700, 700);
    set_player_position(&fixture, 0, 700, 700);
    before = fixture;
    native_arcade_silly_bonus_plan_init(&plan);
    CHECK(!native_arcade_silly_bonus_prepare(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &collision, &fixture.result),
          "35 effect slots reject the 36-effect worst case");
    CHECK(memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "effect-capacity failure is fully atomic");

    native_arcade_silly_bonus_effects_init(&fixture.effects, 36,
                                           UINT64_MAX - 35U);
    before = fixture;
    native_arcade_silly_bonus_plan_init(&plan);
    CHECK(!native_arcade_silly_bonus_prepare(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &collision, &fixture.result),
          "effect sequence exhaustion rejects before reward writes");
    CHECK(memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "sequence exhaustion leaves all authorities unchanged");
}

static void test_selected_rng_plans(void)
{
    static const uint16_t seeds[] = {0, 1, 2, 7, UINT16_C(0x1234)};
    uint64_t aggregate = UINT64_C(14695981039346656037);
    size_t seed_index;
    for (seed_index = 0; seed_index < sizeof(seeds) / sizeof(seeds[0]);
         ++seed_index) {
        Fixture fixture;
        size_t index;
        fixture_init(&fixture, seeds[seed_index], 1, 0);
        if (!enter(&fixture, 0)) {
            CHECK(false, "selected placement/planner seed enters");
            return;
        }
        aggregate ^= fixture.pool.rng;
        aggregate *= UINT64_C(1099511628211);
        for (index = 0; index < 9; ++index) {
            aggregate ^= (uint32_t)fixture.pool.records[index].x;
            aggregate *= UINT64_C(1099511628211);
            aggregate ^= (uint32_t)fixture.pool.records[index].y;
            aggregate *= UINT64_C(1099511628211);
            aggregate ^= fixture.pool.records[index].direction;
            aggregate *= UINT64_C(1099511628211);
        }
    }
    CHECK(aggregate == UINT64_C(0x48b3e60495b6e2a6),
          "selected exact placement/planner aggregate is pinned");
    {
        Fixture fixture;
        uint64_t seed3 = UINT64_C(14695981039346656037);
        size_t index;
        fixture_init(&fixture, 3, 1, 0);
        CHECK(enter(&fixture, 0), "seed 3 places all nine records");
        seed3 ^= fixture.pool.rng;
        seed3 *= UINT64_C(1099511628211);
        for (index = 0; index < 9; ++index) {
            seed3 ^= (uint32_t)fixture.pool.records[index].x;
            seed3 *= UINT64_C(1099511628211);
            seed3 ^= (uint32_t)fixture.pool.records[index].y;
            seed3 *= UINT64_C(1099511628211);
            seed3 ^= fixture.pool.records[index].direction;
            seed3 *= UINT64_C(1099511628211);
        }
        CHECK(seed3 == UINT64_C(0x73ba6834490dd2dd),
              "seed 3 placement/planner aggregate is pinned");
    }
}

static void test_copy_stale_alias_tamper_retry_and_double_use(void)
{
    Fixture fixture;
    Fixture expected;
    Fixture before;
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND);
    NativeArcadeSillyBonusPlan plan;
    NativeArcadeSillyBonusPlan copied;
    NativeArcadeSillyBonusPool pool_copy;
    NativeArcadeSillyBonusResult result_before;
    request.old_band = 0x1c;
    request.new_band = 0x1d;
    fixture_init(&fixture, 88, 1, 0);
    fixture_init(&expected, 88, 1, 0);
    CHECK(enter(&expected, 0), "stale retry RNG reference enters");
    native_arcade_silly_bonus_plan_init(&plan);
    CHECK(native_arcade_silly_bonus_prepare(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &request, &fixture.result),
          "transaction prepares");
    copied = plan;
    before = fixture;
    CHECK(!native_arcade_silly_bonus_commit(
              &copied, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &fixture.result) &&
              memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "byte-copied plan cannot commit or change destinations");
    pool_copy = fixture.pool;
    fixture.pool.rng ^= UINT16_C(1);
    CHECK(native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "stale pool mutation reseals");
    before = fixture;
    CHECK(!native_arcade_silly_bonus_commit(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &fixture.result) &&
              memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "freshly resealed stale source is rejected atomically");
    fixture.pool = pool_copy;
    result_before = fixture.result;
    fixture.result.hit_count = 9;
    before = fixture;
    CHECK(!native_arcade_silly_bonus_commit(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &fixture.result) &&
              memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "stale result slot is rejected atomically");
    fixture.result = result_before;
    CHECK(!native_arcade_silly_bonus_commit(
              &plan, &fixture.pool, &fixture.registry,
              (NativeArcadeSillyBonusPlayers *)(void *)&fixture.pool,
              &fixture.effects, &fixture.result),
          "overlapping commit aliases fail closed before dereference");
    CHECK(native_arcade_silly_bonus_commit(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &fixture.result),
          "restored exact sources retry with the original plan");
    CHECK(memcmp(&fixture, &expected, sizeof(fixture)) == 0,
          "retried plan publishes the exact prepared RNG consumption once");
    before = fixture;
    CHECK(!native_arcade_silly_bonus_commit(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &fixture.result) &&
              memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "successful plan is single-use");

    fixture_init(&fixture, 99, 1, 0);
    native_arcade_silly_bonus_plan_init(&plan);
    CHECK(native_arcade_silly_bonus_prepare(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &request, &fixture.result),
          "tamper fixture prepares");
    plan.opaque[sizeof(plan.opaque) - 1] ^= UINT8_C(1);
    before = fixture;
    CHECK(!native_arcade_silly_bonus_commit(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &fixture.result) &&
              memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "trailing opaque-plan tamper is rejected with full rollback");

    fixture_init(&fixture, 100, 1, 0);
    native_arcade_silly_bonus_plan_init(&plan);
    CHECK(native_arcade_silly_bonus_prepare(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &request, &fixture.result),
          "rebind fixture prepares");
    pool_copy = fixture.pool;
    CHECK(!native_arcade_silly_bonus_commit(
              &plan, &pool_copy, &fixture.registry, &fixture.players,
              &fixture.effects, &fixture.result),
          "equal copied source cannot rebind exact storage authority");
}

static void test_validation_and_non_silly_noop(void)
{
    Fixture fixture;
    Fixture before;
    NativeArcadeSillyBonusRequest request =
        request_for(NATIVE_ARCADE_SILLY_BONUS_ACTION_BAND);
    NativeArcadeSillyBonusPlan plan;
    fixture_init(&fixture, 5, 1, 0);
    request.race = 3;
    request.old_band = 0x1c;
    request.new_band = 0x1d;
    before = fixture;
    CHECK(transact(&fixture, &request) && fixture.registry.count == 0 &&
              memcmp(&fixture.pool, &before.pool, sizeof(fixture.pool)) == 0,
          "non-race-4 request is an exact state no-op");
    fixture.pool.records[0].active = 2;
    native_arcade_silly_bonus_plan_init(&plan);
    before = fixture;
    CHECK(!native_arcade_silly_bonus_prepare(
              &plan, &fixture.pool, &fixture.registry, &fixture.players,
              &fixture.effects, &request, &fixture.result) &&
              memcmp(&fixture, &before, sizeof(fixture)) == 0,
          "malformed active byte fails closed without reading unsafe state");
    fixture_init(&fixture, 6, 1, 0);
    fixture.pool.records[0].slot = 8;
    CHECK(!native_arcade_silly_bonus_pool_reseal(&fixture.pool),
          "immutable slot-id mutation cannot be resealed");
    fixture_init(&fixture, 7, 1, 0);
    fixture.players.items[0].active = 2;
    CHECK(!native_arcade_silly_bonus_players_reseal(&fixture.players),
          "malformed player boolean cannot be resealed");
}

int main(void)
{
    test_exhaustive_bounded_rng();
    test_source_pins_and_layout();
    test_startup_enter_layout_and_grid();
    test_band_boundaries_cleanup_and_retention();
    test_animation_state_semantics_and_target_tie();
    test_all_hits_effect_order_and_wrap();
    test_strict_hitbox_boundaries();
    test_two_player_first_consumption();
    test_body_animation_motion_projection_and_wrap();
    test_capacity_registry_and_sequence_fail_closed();
    test_selected_rng_plans();
    test_copy_stale_alias_tamper_retry_and_double_use();
    test_validation_and_non_silly_noop();
    if (failures != 0) {
        fprintf(stderr, "%d native arcade numeric bonus-pool test(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade numeric bonus-pool tests passed");
    return 0;
}
