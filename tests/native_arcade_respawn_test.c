/*
 * Tests for native_arcade_respawn. The live vectors are committed fixtures from
 * unmodified MAME runs (work/respawn_rule/RULE.md); nothing here reads ROM. Vectors
 * marked synthetic have no live run behind them.
 */
#include "native_arcade_respawn.h"
#include "native_arcade_respawn_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static int failures;

#define CHECK(condition, ...)                                               \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "FAIL %s:%d: ", __func__, __LINE__);            \
            fprintf(stderr, __VA_ARGS__);                                   \
            fputc('\n', stderr);                                            \
            ++failures;                                                     \
        }                                                                   \
    } while (0)

/* FIPS 180-4, so identity needs no library. */
static uint32_t rotate(uint32_t v, unsigned n)
{
    return (v >> n) | (v << (32u - n));
}

static void sha256_hex(const uint8_t *data, size_t size, char out[65])
{
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
        0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
        0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
        0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
        0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    size_t padded = ((size + 9 + 63) / 64) * 64;
    uint8_t *m = calloc(padded, 1);
    size_t block;
    int i;
    if (m == NULL) abort();
    memcpy(m, data, size);
    m[size] = 0x80;
    for (i = 0; i < 8; ++i) {
        m[padded - 1 - (size_t)i] = (uint8_t)(((uint64_t)size * 8u) >> (8 * i));
    }
    for (block = 0; block < padded; block += 64) {
        uint32_t w[64];
        uint32_t s[8];
        for (i = 0; i < 16; ++i) {
            const uint8_t *p = m + block + (size_t)i * 4;
            w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                   ((uint32_t)p[2] << 8) | p[3];
        }
        for (i = 16; i < 64; ++i) {
            uint32_t a = rotate(w[i - 15], 7) ^ rotate(w[i - 15], 18) ^
                         (w[i - 15] >> 3);
            uint32_t b = rotate(w[i - 2], 17) ^ rotate(w[i - 2], 19) ^
                         (w[i - 2] >> 10);
            w[i] = w[i - 16] + a + w[i - 7] + b;
        }
        memcpy(s, h, sizeof(s));
        for (i = 0; i < 64; ++i) {
            uint32_t t1 = s[7] +
                          (rotate(s[4], 6) ^ rotate(s[4], 11) ^ rotate(s[4], 25)) +
                          ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
            uint32_t t2 = (rotate(s[0], 2) ^ rotate(s[0], 13) ^ rotate(s[0], 22)) +
                          ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            memmove(s + 1, s, sizeof(uint32_t) * 7);
            s[4] += t1;
            s[0] = t1 + t2;
        }
        for (i = 0; i < 8; ++i) h[i] += s[i];
    }
    free(m);
    for (i = 0; i < 8; ++i) sprintf(out + i * 8, "%08x", (unsigned)h[i]);
}

/* Single player, nothing else live: every Practice single-player run. */
static NativeArcadeRespawnOccupancy alone(void)
{
    NativeArcadeRespawnOccupancy occupancy;
    memset(&occupancy, 0, sizeof(occupancy));
    occupancy.player_count = 1;
    return occupancy;
}

static NativeArcadeRespawnTarget select_in(const uint8_t *table, size_t size,
                                           int x, int y, int layer,
                                           const NativeArcadeRespawnOccupancy *o)
{
    NativeArcadeRespawnQuery query;
    NativeArcadeRespawnTarget target;
    memset(&target, 0xA5, sizeof(target));
    query.saved_cell_x = (int16_t)x;
    query.saved_cell_y = (int16_t)y;
    query.saved_layer = (uint8_t)layer;
    if (!native_arcade_respawn_select(table, size, &query, o, &target)) {
        CHECK(false, "select refused %d,%d L%d", x, y, layer);
    }
    return target;
}

static void expect_record(NativeArcadeRespawnTarget t,
                          NativeArcadeRespawnSource source, int cell_x,
                          int cell_y, int layer, const char *what)
{
    CHECK(t.source == source, "%s: source %d", what, (int)t.source);
    CHECK(t.word_x == cell_x * 8 + 4 && t.word_y == cell_y * 8 + 4,
          "%s: words %d,%d, wanted cell %d,%d", what, t.word_x, t.word_y, cell_x,
          cell_y);
    CHECK(t.position_x == (cell_x * 8 + 4) * 65536 &&
              t.position_y == (cell_y * 8 + 4) * 65536,
          "%s: position", what);
    CHECK(t.layer == layer, "%s: layer %d", what, t.layer);
}

static void test_table_identity(void)
{
    char hex[65];
    size_t i;
    sha256_hex(practice_table, sizeof(practice_table), hex);
    CHECK(strcmp(hex, PRACTICE_TABLE_SHA256) == 0, "practice %s", hex);
    /* Pinned independently of the generator, by the Ghidra audit. */
    CHECK(strcmp(hex, "db649631df6c25aac6910f77ac2d8c9927ef0455cc5f586d3e23dcd3fb3f"
                      "26f8") == 0, "practice audit hash %s", hex);
    sha256_hex(beginner_table, sizeof(beginner_table), hex);
    CHECK(strcmp(hex, BEGINNER_TABLE_SHA256) == 0, "beginner %s", hex);
    CHECK(strcmp(hex, "f94267e6d813727dc25868d2abc3f02afb0dea7803693125561dbf810054ad3c") ==
              0,
          "beginner audit hash %s", hex);
    CHECK(sizeof(practice_table) == (59 + 1) * 4, "practice size");
    CHECK(sizeof(beginner_table) == (79 + 1) * 4, "beginner size");
    CHECK(native_arcade_respawn_table_valid(practice_table,
                                            sizeof(practice_table)), "practice");
    CHECK(native_arcade_respawn_table_valid(beginner_table,
                                            sizeof(beginner_table)), "beginner");
    CHECK(native_arcade_respawn_descriptor_valid(
              &native_arcade_respawn_practice),
          "promoted practice descriptor");
    CHECK(native_arcade_respawn_descriptor_valid(
              &native_arcade_respawn_beginner),
          "promoted beginner descriptor");
    CHECK(native_arcade_respawn_practice.byte_count == sizeof(practice_table),
          "promoted practice size");
    CHECK(native_arcade_respawn_beginner.byte_count == sizeof(beginner_table),
          "promoted beginner size");
    CHECK(memcmp(native_arcade_respawn_practice.bytes, practice_table,
                 sizeof(practice_table)) == 0,
          "promoted practice bytes");
    CHECK(memcmp(native_arcade_respawn_beginner.bytes, beginner_table,
                 sizeof(beginner_table)) == 0,
          "promoted beginner bytes");
    CHECK(native_arcade_respawn_practice.identity ==
              native_arcade_respawn_table_identity(
                  practice_table, sizeof(practice_table)),
          "promoted practice identity");
    CHECK(native_arcade_respawn_beginner.identity ==
              native_arcade_respawn_table_identity(
                  beginner_table, sizeof(beginner_table)),
          "promoted beginner identity");
    {
        int repeats = 0;
        for (i = 4; i + 4 < sizeof(beginner_table); i += 4) {
            if (memcmp(beginner_table + i, beginner_table + i - 4, 4) == 0) {
                ++repeats;
            }
        }
        CHECK(repeats == 1, "beginner repeated records %d", repeats);
    }
}

static void test_table_validator(void)
{
    uint8_t t[12] = {10, 20, 3, 0, 11, 21, 3, 0, 0xFF, 0xFF, 0xFF, 0};
    static uint8_t big[(NATIVE_ARCADE_RESPAWN_MAX_RECORDS + 2) * 4];
    size_t i;
    uint8_t c[12];
    CHECK(native_arcade_respawn_table_valid(t, sizeof(t)), "good");
    CHECK(!native_arcade_respawn_table_valid(NULL, 12), "null");
    CHECK(!native_arcade_respawn_table_valid(t, 0), "empty");
    CHECK(!native_arcade_respawn_table_valid(t, 11), "not whole records");
    CHECK(!native_arcade_respawn_table_valid(t, 8), "no sentinel");
    CHECK(!native_arcade_respawn_table_valid(t + 8, 4), "sentinel only");
    for (i = 0; i < sizeof(t); ++i) {
        bool expect;
        memcpy(c, t, sizeof(t));
        c[i] = (i == 11 || i == 3 || i == 7) ? 1 : (i == 2 || i == 6) ? 0x80
             : (i < 8) ? 0xFF : 0;
        /* A record's cell y may be FF; its x may not. */
        expect = i == 1 || i == 5;
        CHECK(native_arcade_respawn_table_valid(c, sizeof(c)) == expect,
              "mutated byte %zu", i);
    }
    for (i = 0; i + 4 < sizeof(big); i += 4) {
        big[i] = 1;
    }
    big[sizeof(big) - 4] = big[sizeof(big) - 3] = big[sizeof(big) - 2] = 0xFF;
    CHECK(!native_arcade_respawn_table_valid(big, sizeof(big)), "too long");
    CHECK(native_arcade_respawn_table_valid(big + 4, sizeof(big) - 4), "longest");
}

static void test_live_falls(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    int triplets[256][3];
    int triplet_count = 0;
    unsigned layers = 0;
    size_t i;
    CHECK(COUNT(live_falls) == 243, "falls %zu", COUNT(live_falls));
    for (i = 0; i < COUNT(live_falls); ++i) {
        const LiveFall *f = &live_falls[i];
        NativeArcadeRespawnTarget t = select_in(practice_table,
                                                sizeof(practice_table), f->saved_x,
                                                f->saved_y, f->saved_layer, &o);
        int j;
        CHECK(t.source == NATIVE_ARCADE_RESPAWN_NEAREST && t.word_x == f->word_x &&
                  t.word_y == f->word_y && t.layer == f->layer,
              "%s f%d: got %d,%d L%d, arcade %d,%d L%d", f->run, f->frame, t.word_x,
              t.word_y, t.layer, f->word_x, f->word_y, f->layer);
        layers |= 1u << f->saved_layer;
        for (j = 0; j < triplet_count; ++j) {
            if (triplets[j][0] == f->saved_x && triplets[j][1] == f->saved_y &&
                triplets[j][2] == f->saved_layer) {
                break;
            }
        }
        if (j == triplet_count) {
            triplets[j][0] = f->saved_x;
            triplets[j][1] = f->saved_y;
            triplets[j][2] = f->saved_layer;
            ++triplet_count;
        }
    }
    /* What the live evidence does and doesn't cover. */
    CHECK(triplet_count == 15, "distinct saved triplets %d", triplet_count);
    CHECK(layers == ((1u << 0) | (1u << 3) | (1u << 5)), "layers %x", layers);
}

static void test_occupied_falls(void)
{
    size_t i;
    int rows = 0;
    CHECK(COUNT(occupied_falls) == 5, "vectors %zu", COUNT(occupied_falls));
    for (i = 0; i < COUNT(occupied_falls); ++i) {
        const OccupiedFall *f = &occupied_falls[i];
        NativeArcadeRespawnOccupancy o = alone();
        NativeArcadeRespawnOccupancy free_of = alone();
        NativeArcadeRespawnTarget t;
        NativeArcadeRespawnTarget without;
        rows += f->rows;
        o.player_count = 2;
        o.players[1].present = true;
        o.players[1].word_x = f->other_word_x;
        o.players[1].word_y = f->other_word_y;
        t = select_in(practice_table, sizeof(practice_table), f->saved_x, f->saved_y,
                      f->saved_layer, &o);
        without = select_in(practice_table, sizeof(practice_table), f->saved_x,
                            f->saved_y, f->saved_layer, &free_of);
        CHECK(t.word_x == f->word_x && t.word_y == f->word_y && t.layer == f->layer,
              "%s f%d: got %d,%d, arcade %d,%d", f->run, f->frame, t.word_x, t.word_y,
              f->word_x, f->word_y);
        CHECK(t.word_x != without.word_x || t.word_y != without.word_y,
              "%s f%d: occupancy changed nothing", f->run, f->frame);
    }
    CHECK(rows == 24, "rows %d", rows);
}

/* p2_c1, then the same search from the old saved cell, as FUN_2591A repeats it. */
static void test_hold_end_live(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    NativeArcadeRespawnTarget t;
    o.player_count = 2;
    o.players[1].present = true;
    o.players[1].word_x = hold_end_occupied[2];
    o.players[1].word_y = hold_end_occupied[3];
    CHECK(native_arcade_respawn_occupied(
              &o, hold_end_occupied[0], hold_end_occupied[1],
              NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS), "f1622 occupied");
    t = select_in(practice_table, sizeof(practice_table), 30, 39, 0, &o);
    expect_record(t, NATIVE_ARCADE_RESPAWN_NEAREST, 31, 36, 0, "f1624 re-search");
    o.players[1].word_x = hold_end_free[2];
    o.players[1].word_y = hold_end_free[3];
    CHECK(!native_arcade_respawn_occupied(
              &o, hold_end_free[0], hold_end_free[1],
              NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS), "f1670 free");
}

/* Synthetic from here on. */
static void test_ties_take_the_earlier_record(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    const uint8_t forward[] = {10, 22, 0, 0, 22, 10, 0, 0, 0xFF, 0xFF, 0xFF, 0};
    const uint8_t backward[] = {22, 10, 0, 0, 10, 22, 0, 0, 0xFF, 0xFF, 0xFF, 0};
    NativeArcadeRespawnTarget t;
    t = select_in(practice_table, sizeof(practice_table), 0, 0, 0, &o);
    expect_record(t, NATIVE_ARCADE_RESPAWN_NEAREST, 10, 22, 0, "0,0");
    t = select_in(practice_table, sizeof(practice_table), 0, 55, 0, &o);
    expect_record(t, NATIVE_ARCADE_RESPAWN_NEAREST, 12, 28, 0, "0,55");
    t = select_in(forward, sizeof(forward), 0, 0, 0, &o);
    CHECK(t.record_index == 0 && t.word_x == 10 * 8 + 4, "forward");
    t = select_in(backward, sizeof(backward), 0, 0, 0, &o);
    CHECK(t.record_index == 0 && t.word_x == 22 * 8 + 4, "backward");
}

static void test_threshold_is_strict(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    /* Layer 1, with a layer-0 record to fall back to. */
    const uint8_t t1[] = {100, 100, 1, 0, 200, 200, 0, 0, 0xFF, 0xFF, 0xFF, 0};
    NativeArcadeRespawnTarget t;
    t = select_in(t1, sizeof(t1), 52, 100, 1, &o); /* 48 cells: exactly 0x300 */
    expect_record(t, NATIVE_ARCADE_RESPAWN_FALLBACK, 200, 200, 0, "0x300");
    t = select_in(t1, sizeof(t1), 53, 98, 1, &o); /* 752 + 12 = 0x2FC */
    expect_record(t, NATIVE_ARCADE_RESPAWN_NEAREST, 100, 100, 1, "0x2FC");
    t = select_in(t1, sizeof(t1), 53, 97, 1, &o); /* 752 + 18 = 0x302 */
    expect_record(t, NATIVE_ARCADE_RESPAWN_FALLBACK, 200, 200, 0, "0x302");
}

static void test_fallback(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    const uint8_t two[] = {10, 10, 2, 0, 20, 20, 2, 0, 30, 30, 1, 0, 40, 40, 2, 0,
                           0xFF, 0xFF, 0xFF, 0};
    const uint8_t zero[] = {10, 10, 0, 0, 90, 90, 0, 0, 0xFF, 0xFF, 0xFF, 0};
    NativeArcadeRespawnTarget t;
    t = select_in(practice_table, sizeof(practice_table), 0, 0, 1, &o);
    /* No layer 1 record in reach: the last layer-0 record, however far. */
    expect_record(t, NATIVE_ARCADE_RESPAWN_FALLBACK, 60, 57, 0, "practice L1");
    t = select_in(two, sizeof(two), 200, 200, 3, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_FALLBACK && t.record_index == 3,
          "the last of layer 2, not the nearest: %d", t.record_index);
    t = select_in(two, sizeof(two), 200, 200, 2, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_FALLBACK && t.record_index == 2,
          "one layer down only: %d", t.record_index);
    /* Layer 0 has nothing lower and retries itself, from the end of the table. */
    t = select_in(zero, sizeof(zero), 1000, 1000, 0, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_FALLBACK && t.record_index == 1,
          "layer 0 fallback: %d", t.record_index);
}

static void test_total_failure(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    const uint8_t t1[] = {10, 10, 5, 0, 0xFF, 0xFF, 0xFF, 0};
    const uint8_t high[] = {10, 10, 0x7F, 0, 20, 20, 0x7E, 0,
                            0xFF, 0xFF, 0xFF, 0};
    NativeArcadeRespawnTarget t;
    int layer;

    /* No record of the layer or the one below. */
    t = select_in(t1, sizeof(t1), 10, 10, 2, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE && t.record_index == -1 &&
              t.word_x == 0 && t.word_y == 0 && t.position_x == 0 &&
              t.position_y == 0 && t.layer == 0xFF, "no layer");
    /* Saved layers of 0x80 and up sign-extend, so they can never match. */
    for (layer = 0x80; layer <= 0xFF; ++layer) {
        t = select_in(practice_table, sizeof(practice_table), 40, 40, layer, &o);
        CHECK(t.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE, "layer %d", layer);
    }
    /* A conforming implementation cannot saturate 0x80 to signed 0x7F. */
    t = select_in(high, sizeof(high), 10, 10, 0x80, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE,
          "0x80 sign extension cannot match 0x7F or fall back to 0x7E");
    /* Everything occupied: one body on the only record of each layer. */
    o.steelies[0].present = true;
    o.steelies[0].word_x = 10 * 8 + 4;
    o.steelies[0].word_y = 10 * 8 + 4;
    t = select_in(t1, sizeof(t1), 10, 10, 5, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE, "occupied");
    /* Layer 6 falls back to the same occupied layer 5. */
    t = select_in(t1, sizeof(t1), 10, 10, 6, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE, "occupied fallback");
}

static void test_occupancy_radius(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    enum { HOLD = NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS,
           SEARCH = NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS };
    int16_t qx = 400;
    int16_t qy = 400;
    o.player_count = 2;
    o.players[1].present = true;
#define AT(dx, dy) (o.players[1].word_x = (int16_t)(qx + (dx)), \
                    o.players[1].word_y = (int16_t)(qy + (dy)))
    /* Strict at 0x70: 7 words is 112, and 6,2 is 96 + 12 = 108, 6,3 is 114. */
    AT(7, 0);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, HOLD), "7,0 is exactly 0x70");
    AT(-7, 0);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, HOLD), "-7,0");
    AT(0, 7);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, HOLD), "0,7");
    AT(6, 0);
    CHECK(native_arcade_respawn_occupied(&o, qx, qy, HOLD), "6,0");
    AT(6, 2);
    CHECK(native_arcade_respawn_occupied(&o, qx, qy, HOLD), "6,2 = 108");
    AT(6, -3);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, HOLD), "6,-3 = 114");
    /* Strict at 0x180: 24 words. */
    AT(24, 0);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, SEARCH), "24,0 is exactly 0x180");
    AT(23, 0);
    CHECK(native_arcade_respawn_occupied(&o, qx, qy, SEARCH), "23,0");
    AT(0, -23);
    CHECK(native_arcade_respawn_occupied(&o, qx, qy, SEARCH), "0,-23");
    /* The quick reject beats any radius: 32 words is out, 31 isn't. */
    AT(31, 0);
    CHECK(native_arcade_respawn_occupied(&o, qx, qy, 0x7000), "31,0");
    AT(32, 0);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, 0x7000), "32,0");
    AT(0, 32);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, 0x7000), "0,32");
    /* ext.l then an unsigned compare: a negative radius is enormous. */
    AT(31, 31);
    CHECK(native_arcade_respawn_occupied(&o, qx, qy, -1), "negative radius");
    AT(0, 0);
    CHECK(!native_arcade_respawn_occupied(&o, qx, qy, 0), "zero radius");
#undef AT
}

static void test_actor_occupancy(void)
{
    const uint8_t t1[] = {50, 50, 0, 0, 60, 60, 0, 0, 0xFF, 0xFF, 0xFF, 0};
    const NativeArcadeRespawnBody on = {true, 50 * 8 + 4, 50 * 8 + 4};
    const NativeArcadeRespawnBody off = {false, 50 * 8 + 4, 50 * 8 + 4};
    NativeArcadeRespawnOccupancy o;
    NativeArcadeRespawnTarget t;
    size_t i;

#define EXPECT_BLOCKED(what)                                                  \
    do {                                                                      \
        t = select_in(t1, sizeof(t1), 50, 50, 0, &o);                         \
        CHECK(t.record_index == 1, what " %zu: record %d", i, t.record_index);\
    } while (0)
#define EXPECT_FREE(what)                                                     \
    do {                                                                      \
        t = select_in(t1, sizeof(t1), 50, 50, 0, &o);                         \
        CHECK(t.record_index == 0, what " %zu: record %d", i, t.record_index);\
    } while (0)

    for (i = 0; i < NATIVE_ARCADE_RESPAWN_STEELIE_SLOTS; ++i) {
        o = alone();
        o.steelies[i] = on;
        EXPECT_BLOCKED("steelie");
        o.steelies[i] = off;
        EXPECT_FREE("absent steelie");
    }
    for (i = 0; i < NATIVE_ARCADE_RESPAWN_SLINKY_SLOTS; ++i) {
        o = alone();
        o.slinkies[i] = on;
        EXPECT_BLOCKED("slinky");
        o.slinkies[i] = off;
        EXPECT_FREE("absent slinky");
    }
    /* Self is skipped, in either seat; the other player isn't. */
    i = 0;
    o = alone();
    o.players[0] = on;
    EXPECT_FREE("self alone");
    o.player_count = 2;
    o.players[1] = on;
    EXPECT_BLOCKED("other player");
    o.self_index = 1;
    EXPECT_BLOCKED("other player, seat 0");
    o.players[0] = off;
    EXPECT_FREE("self in seat 1");
    /* A second player past the count isn't looked at. */
    o = alone();
    o.players[1] = on;
    EXPECT_FREE("past player count");
    /* A record only just out of reach of a body stays usable: 24 words off. */
    o = alone();
    o.slinkies[0].present = true;
    o.slinkies[0].word_x = 50 * 8 + 4 + 24;
    o.slinkies[0].word_y = 50 * 8 + 4;
    EXPECT_FREE("0x180 away");
    o.slinkies[0].word_x = 50 * 8 + 4 + 23;
    EXPECT_BLOCKED("under 0x180");
#undef EXPECT_BLOCKED
#undef EXPECT_FREE
}

static void test_16_bit_arithmetic(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    const uint8_t t1[] = {0, 0, 1, 0, 5, 5, 0, 0, 0xFF, 0xFF, 0xFF, 0};
    NativeArcadeRespawnTarget t;

    /* lsl.w #4 drops the top: 0x1000 cells away is distance 0. */
    t = select_in(t1, sizeof(t1), 0x1000, 0, 1, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_NEAREST && t.record_index == 0, "0x1000");
    t = select_in(t1, sizeof(t1), 0, -0x1000, 1, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_NEAREST && t.record_index == 0, "-0x1000");
    /* 0x8000 negates to itself, and shifts to 0. */
    t = select_in(t1, sizeof(t1), INT16_MIN, 0, 1, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_NEAREST && t.record_index == 0, "0x8000");
    /* 0x0FFF * 16 = 0xFFF0 stays large, and the sum is taken as a long. */
    t = select_in(t1, sizeof(t1), 0x0FFF, 0x0FFF, 1, &o);
    CHECK(t.source == NATIVE_ARCADE_RESPAWN_FALLBACK, "large");
    /* The occupant word wraps too: a word just past -32768 is close to +32767. */
    o.player_count = 2;
    o.players[1].present = true;
    o.players[1].word_x = INT16_MIN;
    o.players[1].word_y = 0;
    CHECK(native_arcade_respawn_occupied(&o, INT16_MAX, 0,
                                         NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS),
          "wrapped occupant");
    o.players[1].word_x = 0;
    CHECK(!native_arcade_respawn_occupied(&o, INT16_MIN, 0,
                                          NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS),
          "0x8000 apart");
}

/* A second, plain implementation, valid where nothing overflows. */
static void test_against_plain_model(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    const uint8_t *tables[2] = {practice_table, beginner_table};
    const size_t sizes[2] = {sizeof(practice_table), sizeof(beginner_table)};
    long checked = 0;
    int table;
    for (table = 0; table < 2; ++table) {
        int records = (int)(sizes[table] / 4) - 1;
        int layer;
        for (layer = 0; layer < 14; ++layer) {
            int x;
            for (x = -8; x < 128; ++x) {
                int y;
                for (y = -8; y < 128; ++y) {
                    NativeArcadeRespawnTarget t = select_in(
                        tables[table], sizes[table], x, y, layer, &o);
                    long best = 0x300;
                    int want = -1;
                    int r;
                    for (r = 0; r < records; ++r) {
                        const uint8_t *rec = tables[table] + r * 4;
                        long dx = labs((long)x - rec[0]) * 16;
                        long dy = labs((long)y - rec[1]) * 16;
                        long d = dx > dy ? dx + (dy >> 3) * 3 : dy + (dx >> 3) * 3;
                        if (rec[2] == layer && d < best) {
                            best = d;
                            want = r;
                        }
                    }
                    if (want < 0) {
                        int low = layer != 0 ? layer - 1 : 0;
                        for (r = records - 1; r >= 0 && want < 0; --r) {
                            if (tables[table][r * 4 + 2] == low) want = r;
                        }
                    }
                    CHECK(t.record_index == want, "table %d %d,%d L%d: %d, model %d",
                          table, x, y, layer, t.record_index, want);
                    ++checked;
                }
            }
        }
    }
    CHECK(checked == 2L * 14 * 136 * 136, "checked %ld", checked);
}

static void test_fail_closed(void)
{
    NativeArcadeRespawnOccupancy o = alone();
    NativeArcadeRespawnOccupancy bad = alone();
    NativeArcadeRespawnQuery q = {10, 22, 0};
    NativeArcadeRespawnTarget t;
    NativeArcadeRespawnTarget before;
    const uint8_t broken[] = {1, 1, 1, 1, 0xFF, 0xFF, 0xFF, 0};
    memset(&t, 0x5A, sizeof(t));
    before = t;
#define REFUSES(table, size, query, occ, target)                               \
    do {                                                                       \
        CHECK(!native_arcade_respawn_select(table, size, query, occ, target),  \
              "line accepted");                                                \
        CHECK(memcmp(&t, &before, sizeof(t)) == 0, "target written");          \
    } while (0)
    REFUSES(NULL, 240, &q, &o, &t);
    REFUSES(practice_table, 239, &q, &o, &t);
    REFUSES(broken, sizeof(broken), &q, &o, &t);
    REFUSES(practice_table, sizeof(practice_table), NULL, &o, &t);
    REFUSES(practice_table, sizeof(practice_table), &q, NULL, &t);
    REFUSES(practice_table, sizeof(practice_table), &q, &o, NULL);
    bad.player_count = 0;
    REFUSES(practice_table, sizeof(practice_table), &q, &bad, &t);
    bad.player_count = 3;
    REFUSES(practice_table, sizeof(practice_table), &q, &bad, &t);
    bad.player_count = 1;
    bad.self_index = 1;
    REFUSES(practice_table, sizeof(practice_table), &q, &bad, &t);
#undef REFUSES
    CHECK(!native_arcade_respawn_occupancy_valid(NULL), "null occupancy");
    CHECK(!native_arcade_respawn_occupied(NULL, 0, 0, 0x7000), "null is free");
    CHECK(!native_arcade_respawn_occupied(&bad, 0, 0, 0x7000), "bad is free");
    /* Same answer twice, and the inputs left alone. */
    {
        NativeArcadeRespawnOccupancy copy = o;
        NativeArcadeRespawnQuery qcopy = q;
        NativeArcadeRespawnTarget a = select_in(practice_table,
                                                sizeof(practice_table), 40, 40, 0, &o);
        NativeArcadeRespawnTarget b = select_in(practice_table,
                                                sizeof(practice_table), 40, 40, 0, &o);
        CHECK(a.record_index == b.record_index && a.word_x == b.word_x, "repeat");
        CHECK(memcmp(&copy, &o, sizeof(o)) == 0, "occupancy changed");
        CHECK(memcmp(&qcopy, &q, sizeof(q)) == 0, "query changed");
    }
}

int main(void)
{
    test_table_identity();
    test_table_validator();
    test_live_falls();
    test_occupied_falls();
    test_hold_end_live();
    test_ties_take_the_earlier_record();
    test_threshold_is_strict();
    test_fallback();
    test_total_failure();
    test_occupancy_radius();
    test_actor_occupancy();
    test_16_bit_arithmetic();
    test_against_plain_model();
    test_fail_closed();
    if (failures != 0) {
        fprintf(stderr, "%d respawn check(s) failed\n", failures);
        return 1;
    }
    puts("arcade respawn selector tests passed");
    return 0;
}
