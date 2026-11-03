/*
 * Pure logical-layer/progress tests. The table fixtures are audited decoded
 * values; this test reads no ROM and exercises no game/course/actor code.
 */
#include "native_arcade_progress.h"
#include "native_arcade_progress_fixture.h"

#include <stdint.h>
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

static bool progress_equal(const NativeArcadeProgress *a,
                           const NativeArcadeProgress *b)
{
    return a->live_layer == b->live_layer &&
           a->saved_layer == b->saved_layer &&
           a->saved_cell_x == b->saved_cell_x &&
           a->saved_cell_y == b->saved_cell_y &&
           a->saved_z_q16 == b->saved_z_q16;
}

/* FIPS 180-4, kept test-local so no crypto library enters production. */
static uint32_t rotate(uint32_t value, unsigned count)
{
    return (value >> count) | (value << (32u - count));
}

static void sha256_hex(const uint8_t *data, size_t size, char output[65])
{
    static const uint32_t constants[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
        0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
        0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
        0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
        0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    };
    static const char digits[] = "0123456789abcdef";
    uint32_t hash[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };
    size_t padded = ((size + 9u + 63u) / 64u) * 64u;
    uint8_t *message = calloc(padded, 1);
    size_t block;
    size_t i;
    if (message == NULL) abort();
    memcpy(message, data, size);
    message[size] = 0x80;
    for (i = 0; i < 8; ++i) {
        message[padded - 1u - i] =
            (uint8_t)(((uint64_t)size * UINT64_C(8)) >> (8u * (unsigned)i));
    }
    for (block = 0; block < padded; block += 64) {
        uint32_t words[64];
        uint32_t state[8];
        for (i = 0; i < 16; ++i) {
            const uint8_t *p = message + block + i * 4u;
            words[i] = ((uint32_t)p[0] << 24) |
                       ((uint32_t)p[1] << 16) |
                       ((uint32_t)p[2] << 8) | (uint32_t)p[3];
        }
        for (i = 16; i < 64; ++i) {
            uint32_t a = rotate(words[i - 15], 7) ^
                         rotate(words[i - 15], 18) ^
                         (words[i - 15] >> 3);
            uint32_t b = rotate(words[i - 2], 17) ^
                         rotate(words[i - 2], 19) ^
                         (words[i - 2] >> 10);
            words[i] = words[i - 16] + a + words[i - 7] + b;
        }
        memcpy(state, hash, sizeof(state));
        for (i = 0; i < 64; ++i) {
            uint32_t first = state[7] +
                (rotate(state[4], 6) ^ rotate(state[4], 11) ^
                 rotate(state[4], 25)) +
                ((state[4] & state[5]) ^ (~state[4] & state[6])) +
                constants[i] + words[i];
            uint32_t second =
                (rotate(state[0], 2) ^ rotate(state[0], 13) ^
                 rotate(state[0], 22)) +
                ((state[0] & state[1]) ^ (state[0] & state[2]) ^
                 (state[1] & state[2]));
            memmove(state + 1, state, sizeof(uint32_t) * 7u);
            state[4] += first;
            state[0] = first + second;
        }
        for (i = 0; i < 8; ++i) hash[i] += state[i];
    }
    free(message);
    for (i = 0; i < 8; ++i) {
        unsigned nibble;
        for (nibble = 0; nibble < 8; ++nibble) {
            unsigned shift = 28u - nibble * 4u;
            output[i * 8u + nibble] =
                digits[(hash[i] >> shift) & UINT32_C(0xF)];
        }
    }
    output[64] = '\0';
}

static NativeArcadeProgress sample_progress(void)
{
    NativeArcadeProgress progress;
    progress.live_layer = 9;
    progress.saved_layer = 5;
    progress.saved_cell_x = -123;
    progress.saved_cell_y = 456;
    progress.saved_z_q16 = INT32_C(0x12345678);
    return progress;
}

static void test_power_setup_and_place(void)
{
    NativeArcadeProgress progress = sample_progress();
    NativeArcadeProgress saved = progress;
    native_arcade_progress_setup(&progress);
    CHECK(progress.live_layer == 0, "setup live %u", progress.live_layer);
    saved.live_layer = 0;
    CHECK(progress_equal(&progress, &saved), "setup changed saved quartet");

    native_arcade_progress_place(&progress, 0xFE);
    saved.live_layer = 0xFE;
    CHECK(progress_equal(&progress, &saved), "place changed saved quartet");

    native_arcade_progress_power_on(&progress);
    CHECK(progress_equal(&progress, &(NativeArcadeProgress){0}), "power on");
    native_arcade_progress_power_on(NULL);
    native_arcade_progress_setup(NULL);
    native_arcade_progress_place(NULL, 7);
}

static void test_safe_save_rule(void)
{
    uint8_t state;
    for (state = 0; state < 12; ++state) {
        NativeArcadeProgress progress = sample_progress();
        NativeArcadeProgress before = progress;
        bool expected = state == 0 || state == 1 || state == 5 || state == 7;
        bool saved = native_arcade_progress_save_if_safe(
            &progress, state, 0, INT32_C(66) << 19,
            (INT32_C(67) << 19) + 17, -INT32_C(0x2468));
        CHECK(saved == expected, "state %u returned %d", state, (int)saved);
        if (expected) {
            CHECK(progress.live_layer == before.live_layer &&
                      progress.saved_layer == before.live_layer &&
                      progress.saved_cell_x == 66 &&
                      progress.saved_cell_y == 67 &&
                      progress.saved_z_q16 == -INT32_C(0x2468),
                  "state %u saved wrong quartet", state);
        } else {
            CHECK(progress_equal(&progress, &before),
                  "state %u changed rejected state", state);
        }
    }
    {
        NativeArcadeProgress progress = sample_progress();
        NativeArcadeProgress before = progress;
        CHECK(!native_arcade_progress_save_if_safe(
                  &progress, UINT8_MAX, 0, 1, 2, 3),
              "state FF accepted");
        CHECK(progress_equal(&progress, &before),
              "state FF changed rejected state");
    }

    for (uint8_t support = 1; support <= 2; ++support) {
        NativeArcadeProgress progress = sample_progress();
        NativeArcadeProgress before = progress;
        CHECK(!native_arcade_progress_save_if_safe(
                  &progress, 0, support, 1, 2, 3),
              "support %u accepted", support);
        CHECK(progress_equal(&progress, &before),
              "support %u changed state", support);
    }
    {
        NativeArcadeProgress progress = sample_progress();
        NativeArcadeProgress before = progress;
        CHECK(!native_arcade_progress_save_if_safe(
                  &progress, 0, UINT8_MAX, 1, 2, 3),
              "support FF accepted");
        CHECK(progress_equal(&progress, &before),
              "support FF changed state");
    }

    {
        NativeArcadeProgress progress = sample_progress();
        CHECK(native_arcade_progress_save_if_safe(
                  &progress, 7, 0, -1, -(INT32_C(1) << 19) - 1,
                  INT32_MIN),
              "negative save refused");
        CHECK(progress.saved_cell_x == -1 && progress.saved_cell_y == -2 &&
                  progress.saved_z_q16 == INT32_MIN &&
                  progress.saved_layer == 9,
              "negative arithmetic shift %d,%d", progress.saved_cell_x,
              progress.saved_cell_y);
        CHECK(native_arcade_progress_save_if_safe(
                  &progress, 1, 0, INT32_MIN, INT32_MAX, INT32_MAX),
              "extreme save refused");
        CHECK(progress.saved_cell_x == -4096 &&
                  progress.saved_cell_y == 4095,
              "extreme cells %d,%d", progress.saved_cell_x,
              progress.saved_cell_y);
    }
    CHECK(!native_arcade_progress_save_if_safe(NULL, 0, 0, 0, 0, 0),
          "null save accepted");
}

static void test_table_identity(void)
{
    char hash[65];
    uint8_t copy[102];
    CHECK(native_arcade_region_descriptor_valid(
              &native_arcade_region_practice),
          "Practice descriptor");
    CHECK(native_arcade_region_descriptor_valid(
              &native_arcade_region_beginner),
          "Beginner descriptor");
    CHECK(native_arcade_region_practice.byte_count == (10u + 1u) * 6u,
          "Practice bytes %zu", native_arcade_region_practice.byte_count);
    CHECK(native_arcade_region_beginner.byte_count == (16u + 1u) * 6u,
          "Beginner bytes %zu", native_arcade_region_beginner.byte_count);
    CHECK(native_arcade_region_practice.identity ==
              PRACTICE_REGION_IDENTITY &&
              native_arcade_region_table_identity(
                  native_arcade_region_practice.bytes,
                  native_arcade_region_practice.byte_count) ==
                  PRACTICE_REGION_IDENTITY,
          "Practice identity");
    CHECK(native_arcade_region_beginner.identity ==
              BEGINNER_REGION_IDENTITY &&
              native_arcade_region_table_identity(
                  native_arcade_region_beginner.bytes,
                  native_arcade_region_beginner.byte_count) ==
                  BEGINNER_REGION_IDENTITY,
          "Beginner identity");
    memcpy(copy, native_arcade_region_beginner.bytes, sizeof(copy));
    CHECK(native_arcade_region_table_identity(copy, sizeof(copy)) ==
              native_arcade_region_beginner.identity &&
              copy != native_arcade_region_beginner.bytes,
          "identity depended on pointer or descriptor layout");
    sha256_hex(native_arcade_region_practice.bytes,
               native_arcade_region_practice.byte_count, hash);
    CHECK(strcmp(hash, PRACTICE_REGION_SHA256) == 0,
          "Practice SHA-256 %s", hash);
    sha256_hex(native_arcade_region_beginner.bytes,
               native_arcade_region_beginner.byte_count, hash);
    CHECK(strcmp(hash, BEGINNER_REGION_SHA256) == 0,
          "Beginner SHA-256 %s", hash);
    CHECK(native_arcade_region_table_identity(NULL, 1) == 0,
          "null identity");
}

static bool expected_cell_on_line(const ExpectedRegionLine *line,
                                  int16_t x, int16_t y)
{
    int16_t across = line->horizontal != 0 ? y : x;
    int16_t tangent = line->horizontal != 0 ? x : y;
    return across == line->coordinate && tangent >= line->tangent_min &&
           tangent <= line->tangent_max;
}

static int16_t unique_start_tangent(const ExpectedRegionLine *lines,
                                    size_t index)
{
    int tangent;
    for (tangent = lines[index].tangent_min;
         tangent <= lines[index].tangent_max; ++tangent) {
        int16_t x = lines[index].horizontal != 0
                        ? (int16_t)tangent : lines[index].coordinate;
        int16_t y = lines[index].horizontal != 0
                        ? lines[index].coordinate : (int16_t)tangent;
        size_t prior;
        for (prior = 0; prior < index; ++prior) {
            if (expected_cell_on_line(&lines[prior], x, y)) break;
        }
        if (prior == index) return (int16_t)tangent;
    }
    return INT16_MIN;
}

static void expect_departure(const NativeArcadeRegionTable *table,
                             const ExpectedRegionLine *line,
                             size_t record_index, int16_t tangent,
                             bool high_side)
{
    NativeArcadeProgress progress = sample_progress();
    NativeArcadeRegionResult result;
    uint8_t expected_layer = high_side ? line->high_layer : line->low_layer;
    int16_t start_x = line->horizontal != 0 ? tangent : line->coordinate;
    int16_t start_y = line->horizontal != 0 ? line->coordinate : tangent;
    int16_t current_x = start_x;
    int16_t current_y = start_y;
    progress.live_layer = 0xFE;
    if (line->horizontal != 0) {
        current_y = (int16_t)(line->coordinate + (high_side ? 1 : -1));
    } else {
        current_x = (int16_t)(line->coordinate + (high_side ? 1 : -1));
    }
    CHECK(native_arcade_region_departure(
              table, progress.live_layer, start_x, start_y,
              current_x, current_y, &result),
          "record %zu refused", record_index);
    CHECK(result.record_index == (int)record_index &&
              result.old_layer == 0xFE &&
              result.new_layer == expected_layer &&
              progress.live_layer == 0xFE,
          "record %zu side %d: index %d layers %u/%u input %u",
          record_index, (int)high_side, result.record_index,
          result.old_layer, result.new_layer, progress.live_layer);
    CHECK(result.event ==
              (expected_layer == NATIVE_ARCADE_REGION_FINISH_LAYER
                   ? NATIVE_ARCADE_REGION_EVENT_FINISH
                   : NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED),
          "record %zu side %d event %d", record_index, (int)high_side,
          (int)result.event);
    CHECK(progress.saved_layer == 5 && progress.saved_cell_x == -123 &&
              progress.saved_cell_y == 456 &&
              progress.saved_z_q16 == INT32_C(0x12345678),
          "record %zu changed saved quartet", record_index);
}

static void test_every_audited_record(void)
{
    struct TableCase {
        const NativeArcadeRegionTable *table;
        const ExpectedRegionLine *lines;
        size_t count;
    } cases[] = {
        {&native_arcade_region_practice, expected_practice_regions,
         COUNT(expected_practice_regions)},
        {&native_arcade_region_beginner, expected_beginner_regions,
         COUNT(expected_beginner_regions)},
    };
    for (size_t c = 0; c < COUNT(cases); ++c) {
        for (size_t i = 0; i < cases[c].count; ++i) {
            int16_t tangent = unique_start_tangent(cases[c].lines, i);
            CHECK(tangent != INT16_MIN, "table %zu record %zu shadowed", c, i);
            if (tangent == INT16_MIN) continue;
            expect_departure(cases[c].table, &cases[c].lines[i], i,
                             tangent, false);
            expect_departure(cases[c].table, &cases[c].lines[i], i,
                             tangent, true);
        }
    }
}

static NativeArcadeRegionTable local_table(const uint8_t *bytes, size_t size)
{
    NativeArcadeRegionTable table;
    table.bytes = bytes;
    table.byte_count = size;
    table.identity = native_arcade_region_table_identity(bytes, size);
    return table;
}

static void test_departure_boundaries(void)
{
    /* Horizontal x=3..7 at y=5, layers 1/2. */
    static const uint8_t horizontal[] = {
        0xFD, 0x05, 0x07, 0x01, 0x02, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    };
    static const uint8_t vertical[] = {
        0x05, 0xFD, 0x07, 0x03, 0x04, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    };
    NativeArcadeRegionTable table = local_table(horizontal, sizeof(horizontal));
    NativeArcadeRegionTable vertical_table = local_table(vertical, sizeof(vertical));
    NativeArcadeProgress progress = sample_progress();
    NativeArcadeRegionResult result;

    CHECK(native_arcade_region_departure(
              &table, progress.live_layer, 3, 5, 7, 5, &result) &&
              result.record_index == -1 && progress.live_layer == 9,
          "still on inclusive line");
    CHECK(native_arcade_region_departure(
              &table, progress.live_layer, 3, 4, 3, 6, &result) &&
              result.record_index == -1 && progress.live_layer == 9,
          "start-off swept crossing fired");
    CHECK(native_arcade_region_departure(
              &table, progress.live_layer, 7, 5, 7, 6, &result) &&
              result.record_index == 0 && result.new_layer == 2,
          "inclusive endpoint departure");

    progress.live_layer = 9;
    CHECK(native_arcade_region_departure(
              &table, progress.live_layer, 7, 5, 8, 5, &result) &&
              result.record_index == 0 && result.new_layer == 1,
          "sideways departure must choose low side");

    progress.live_layer = 1;
    CHECK(native_arcade_region_departure(
              &table, progress.live_layer, 3, 5, 3, 4, &result) &&
              result.record_index == 0 &&
              result.event == NATIVE_ARCADE_REGION_EVENT_NONE &&
              result.old_layer == 1 && result.new_layer == 1,
          "matched same-layer result");

    progress.live_layer = 9;
    CHECK(native_arcade_region_departure(
              &table, progress.live_layer, 3, 5, 3, 5, &result) &&
              result.record_index == -1,
          "stationary body");

    progress.live_layer = 9;
    CHECK(native_arcade_region_departure(
              &vertical_table, progress.live_layer, 5, 7, 5, 8, &result) &&
              result.record_index == 0 && result.new_layer == 3,
          "vertical sideways departure must choose low side");
}

static void test_first_match_and_airborne_finish(void)
{
    static const uint8_t duplicate[] = {
        0xFD, 0x05, 0x07, 0x01, 0x02, 0x00,
        0xFD, 0x05, 0x07, 0x03, 0x04, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    };
    static const uint8_t finish[] = {
        0xFD, 0x05, 0x07, 0x01, 0xFF, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    };
    NativeArcadeRegionTable duplicate_table =
        local_table(duplicate, sizeof(duplicate));
    NativeArcadeRegionTable finish_table = local_table(finish, sizeof(finish));
    NativeArcadeProgress progress = sample_progress();
    NativeArcadeRegionResult result;

    CHECK(native_arcade_region_departure(
              &duplicate_table, progress.live_layer, 4, 5, 4, 6, &result) &&
              result.record_index == 0 && result.new_layer == 2,
          "first matching record");

    /* No support/grounded argument exists: this is the airborne ROM rule. */
    progress.live_layer = 3;
    CHECK(native_arcade_region_departure(
              &finish_table, progress.live_layer, 4, 5, 4, 6, &result) &&
              result.event == NATIVE_ARCADE_REGION_EVENT_FINISH &&
              result.old_layer == 3 && result.new_layer == 0xFF &&
              progress.live_layer == 3,
          "airborne finish result");
}

static void test_saved_live_lifecycle(void)
{
    NativeArcadeProgress progress;
    NativeArcadeRegionResult result;
    native_arcade_progress_power_on(&progress);
    progress.live_layer = 5;
    CHECK(native_arcade_progress_save_if_safe(
              &progress, 0, 0, INT32_C(66) << 19, INT32_C(67) << 19,
              INT32_C(0x3fe00000)),
          "initial safe save");

    /* s_b1 f2024 semantics: an airborne crossing changes live 5 -> 4 only. */
    CHECK(native_arcade_region_departure(
              &native_arcade_region_practice, progress.live_layer,
              72, 68, 72, 69, &result) &&
              result.record_index == 8 && result.old_layer == 5 &&
              result.new_layer == 4 && progress.live_layer == 5 &&
              progress.saved_layer == 5,
          "pure region evaluation changed progress");
    native_arcade_progress_place(&progress, result.new_layer);
    CHECK(progress.live_layer == 4 && progress.saved_layer == 5 &&
              progress.saved_cell_x == 66 && progress.saved_cell_y == 67,
          "saved/live divergence");

    native_arcade_progress_place(&progress, 5);
    CHECK(progress.live_layer == 5 && progress.saved_layer == 5 &&
              progress.saved_cell_x == 66 && progress.saved_cell_y == 67,
          "placement changed saved query");
    CHECK(!native_arcade_progress_save_if_safe(
              &progress, 4, 0, INT32_C(62) << 19, INT32_C(65) << 19, 7),
          "state-4 hold saved");
    CHECK(!native_arcade_progress_save_if_safe(
              &progress, 0, 2, INT32_C(62) << 19, INT32_C(65) << 19, 7),
          "airborne hold saved");
    CHECK(progress.saved_cell_x == 66 && progress.saved_cell_y == 67,
          "hold changed old query");
    CHECK(native_arcade_progress_save_if_safe(
              &progress, 0, 0, INT32_C(62) << 19, INT32_C(65) << 19,
              INT32_C(0x3fd00000)),
          "post-hold normal body refused");
    CHECK(progress.saved_cell_x == 62 && progress.saved_cell_y == 65 &&
              progress.saved_layer == 5 &&
              progress.saved_z_q16 == INT32_C(0x3fd00000),
          "post-hold save");

    native_arcade_progress_setup(&progress);
    CHECK(progress.live_layer == 0 && progress.saved_layer == 5 &&
              progress.saved_cell_x == 62 && progress.saved_cell_y == 65,
          "race setup did not preserve save");
}

static void expect_invalid_table(const uint8_t *bytes, size_t size,
                                 const char *name)
{
    NativeArcadeRegionTable table = local_table(bytes, size);
    NativeArcadeProgress progress = sample_progress();
    NativeArcadeProgress before = progress;
    NativeArcadeRegionResult result = {
        NATIVE_ARCADE_REGION_EVENT_FINISH, 77, 88, 99,
    };
    NativeArcadeRegionResult before_result = result;
    CHECK(!native_arcade_region_table_valid(bytes, size), "%s valid", name);
    CHECK(!native_arcade_region_descriptor_valid(&table),
          "%s descriptor valid", name);
    CHECK(!native_arcade_region_departure(
              &table, progress.live_layer, 3, 5, 3, 6, &result),
          "%s evaluation accepted", name);
    CHECK(progress_equal(&progress, &before), "%s changed progress", name);
    CHECK(result.event == before_result.event &&
              result.record_index == before_result.record_index &&
              result.old_layer == before_result.old_layer &&
              result.new_layer == before_result.new_layer,
          "%s changed result", name);
}

static void test_validation_and_fail_closed(void)
{
    static const uint8_t good[] = {
        0xFD, 0x05, 0x07, 0x01, 0xFF, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    };
    uint8_t bad[sizeof(good)];
    uint8_t too_long[(NATIVE_ARCADE_REGION_MAX_RECORDS + 2u) * 6u];
    NativeArcadeRegionTable table = local_table(good, sizeof(good));
    NativeArcadeProgress progress = sample_progress();

    CHECK(native_arcade_region_table_valid(good, sizeof(good)), "good table");
    CHECK(native_arcade_region_descriptor_valid(&table), "good descriptor");
    CHECK(!native_arcade_region_table_valid(NULL, sizeof(good)), "null table");
    CHECK(!native_arcade_region_table_valid(good, 0), "empty table");
    CHECK(!native_arcade_region_table_valid(good, sizeof(good) - 1),
          "partial record");
    CHECK(!native_arcade_region_table_valid(good + 6, 6), "sentinel only");
    CHECK(!native_arcade_region_table_valid(good, 6), "no sentinel");
    CHECK(!native_arcade_region_descriptor_valid(NULL), "null descriptor");
    {
        NativeArcadeRegionTable null_bytes = {NULL, sizeof(good), 1};
        NativeArcadeRegionTable zero_identity = {
            good, sizeof(good), 0,
        };
        CHECK(!native_arcade_region_descriptor_valid(&null_bytes),
              "null descriptor bytes");
        CHECK(!native_arcade_region_descriptor_valid(&zero_identity),
              "zero descriptor identity");
    }
    CHECK(!native_arcade_region_departure(
              &table, progress.live_layer, 3, 5, 3, 6, NULL),
          "null result");

    table.identity ^= 1u;
    {
        NativeArcadeProgress before = progress;
        NativeArcadeRegionResult sentinel = {
            NATIVE_ARCADE_REGION_EVENT_FINISH, 7, 8, 9,
        };
        NativeArcadeRegionResult before_result = sentinel;
        CHECK(!native_arcade_region_descriptor_valid(&table),
              "wrong identity valid");
        CHECK(!native_arcade_region_departure(
                  &table, progress.live_layer, 3, 5, 3, 6, &sentinel),
              "wrong identity evaluated");
        CHECK(progress_equal(&progress, &before) &&
                  sentinel.record_index == before_result.record_index &&
                  sentinel.event == before_result.event &&
                  sentinel.old_layer == before_result.old_layer &&
                  sentinel.new_layer == before_result.new_layer,
              "wrong identity did not fail closed");
    }

    memcpy(bad, good, sizeof(bad));
    bad[3] = bad[4] = 0xFF;
    expect_invalid_table(bad, sizeof(bad), "early sentinel layers");
    memcpy(bad, good, sizeof(bad)); bad[5] = 1;
    expect_invalid_table(bad, sizeof(bad), "record reserved");
    memcpy(bad, good, sizeof(bad)); bad[0] = 0x80;
    expect_invalid_table(bad, sizeof(bad), "negative-128 first");
    memcpy(bad, good, sizeof(bad)); bad[1] = 0xFF;
    expect_invalid_table(bad, sizeof(bad), "horizontal negative coordinate");
    memcpy(bad, good, sizeof(bad)); bad[2] = 0x80;
    expect_invalid_table(bad, sizeof(bad), "negative endpoint");
    memcpy(bad, good, sizeof(bad)); bad[2] = 2;
    expect_invalid_table(bad, sizeof(bad), "reversed horizontal range");
    memcpy(bad, good, sizeof(bad)); bad[0] = 5; bad[1] = 3;
    expect_invalid_table(bad, sizeof(bad), "vertical positive start");
    memcpy(bad, good, sizeof(bad)); bad[0] = 5; bad[1] = 0x80;
    expect_invalid_table(bad, sizeof(bad), "negative-128 second");
    memcpy(bad, good, sizeof(bad)); bad[0] = 5; bad[1] = 0xFD; bad[2] = 2;
    expect_invalid_table(bad, sizeof(bad), "reversed vertical range");

    for (size_t i = 0; i < NATIVE_ARCADE_REGION_MAX_RECORDS + 1u; ++i) {
        size_t offset = i * 6u;
        too_long[offset] = 0xFD;
        too_long[offset + 1u] = 5;
        too_long[offset + 2u] = 7;
        too_long[offset + 3u] = 1;
        too_long[offset + 4u] = 2;
        too_long[offset + 5u] = 0;
    }
    memset(too_long +
               (NATIVE_ARCADE_REGION_MAX_RECORDS + 1u) * 6u,
           0xFF, 5);
    too_long[sizeof(too_long) - 1u] = 0;
    expect_invalid_table(too_long, sizeof(too_long), "too many records");

    for (size_t i = 6; i < sizeof(bad); ++i) {
        memcpy(bad, good, sizeof(bad));
        bad[i] = i == 11 ? 1 : 0;
        expect_invalid_table(bad, sizeof(bad), "noncanonical sentinel");
    }
}

int main(void)
{
    test_power_setup_and_place();
    test_safe_save_rule();
    test_table_identity();
    test_every_audited_record();
    test_departure_boundaries();
    test_first_match_and_airborne_finish();
    test_saved_live_lifecycle();
    test_validation_and_fail_closed();
    if (failures != 0) {
        fprintf(stderr, "%d progress check(s) failed\n", failures);
        return 1;
    }
    puts("native arcade progress tests passed");
    return 0;
}
