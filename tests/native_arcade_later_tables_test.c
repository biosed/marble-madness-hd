#include "native_arcade_later_tables.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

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
                       (uint32_t)block[offset + 3];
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

    a = hash->state[0];
    b = hash->state[1];
    c = hash->state[2];
    d = hash->state[3];
    e = hash->state[4];
    f = hash->state[5];
    g = hash->state[6];
    h = hash->state[7];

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
        h = g;
        g = f;
        f = e;
        e = d + first;
        d = c;
        c = b;
        b = a;
        a = first + second;
    }

    hash->state[0] += a;
    hash->state[1] += b;
    hash->state[2] += c;
    hash->state[3] += d;
    hash->state[4] += e;
    hash->state[5] += f;
    hash->state[6] += g;
    hash->state[7] += h;
}

static void sha256_init(Sha256 *hash)
{
    *hash = (Sha256){
        {
            UINT32_C(0x6a09e667), UINT32_C(0xbb67ae85),
            UINT32_C(0x3c6ef372), UINT32_C(0xa54ff53a),
            UINT32_C(0x510e527f), UINT32_C(0x9b05688c),
            UINT32_C(0x1f83d9ab), UINT32_C(0x5be0cd19),
        },
        0,
        {0},
        0,
    };
}

static void sha256_update(Sha256 *hash, const uint8_t *bytes, size_t count)
{
    size_t offset = 0;
    hash->byte_count += (uint64_t)count;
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

    hash->block[hash->used++] = 0x80u;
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
        output[index * 2 + 1] = digits[digest[index] & 0x0fu];
    }
    output[64] = '\0';
}

typedef struct LaterTableCase {
    uint8_t race;
    const char *name;
    const NativeArcadeRegionTable *region;
    size_t region_bytes;
    size_t region_records;
    uint64_t region_identity;
    const char *region_sha256;
    const NativeArcadeRespawnTable *respawn;
    size_t respawn_bytes;
    size_t respawn_records;
    uint64_t respawn_identity;
    const char *respawn_sha256;
} LaterTableCase;

static const LaterTableCase later_cases[] = {
    {
        NATIVE_ARCADE_LATER_INTERMEDIATE,
        "Intermediate",
        &native_arcade_region_intermediate,
        96, 15, UINT64_C(0x405141b84b83e918),
        "2eed6b74db11e101aa5a486df93ffd493ff360b15017d516aab3672655a626ca",
        &native_arcade_respawn_intermediate,
        352, 87, UINT64_C(0xe4d7b52a4cd9b092),
        "02e732367eea7256aeb71ca3d4dc309eb774cced5f04877a221e07aacc6306c7",
    },
    {
        NATIVE_ARCADE_LATER_AERIAL,
        "Aerial",
        &native_arcade_region_aerial,
        138, 22, UINT64_C(0xbbc51a84ac38a652),
        "4e2bdfe6584a04454f2aa85d4375e085c70f691a4365a65e6ccc4633567bfe17",
        &native_arcade_respawn_aerial,
        640, 159, UINT64_C(0xdd3968a8a80682fe),
        "4a35287e3499f64fa75a2af739dae2bb95ca889bcc8e21a7a650b4797eb20309",
    },
    {
        NATIVE_ARCADE_LATER_SILLY,
        "Silly",
        &native_arcade_region_silly,
        78, 12, UINT64_C(0xd1af54af9a5394b0),
        "836bbbbab3e4a744611a9c5b4f998f4b145cd22327507782202afa197b51a923",
        &native_arcade_respawn_silly,
        420, 104, UINT64_C(0xca795c2143393f6a),
        "a0af1d3b56c2097ae6eaf93135f3dbdb4db702151990a7ed02e1f3d145566002",
    },
    {
        NATIVE_ARCADE_LATER_ULTIMATE,
        "Ultimate",
        &native_arcade_region_ultimate,
        108, 17, UINT64_C(0xb8e39c01c2e6b074),
        "b160edaf18786ab1e80cf49e38b488edd041319ae12411dcf9acee52b94df6e2",
        &native_arcade_respawn_ultimate,
        580, 144, UINT64_C(0xf33987df02f5a322),
        "34870ad4750571c657da4dba1747ced9d4f649c88edc12cd48d1f9d045b4167b",
    },
};

static int signed_byte(uint8_t value)
{
    return value < 0x80u ? (int)value : (int)value - 0x100;
}

static void test_exact_descriptors(void)
{
    size_t case_index;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        char hash[65];
        CHECK(native_arcade_later_region_table(table_case->race) ==
                  table_case->region,
              "%s region lookup", table_case->name);
        CHECK(native_arcade_later_respawn_table(table_case->race) ==
                  table_case->respawn,
              "%s respawn lookup", table_case->name);
        CHECK(table_case->region->byte_count == table_case->region_bytes,
              "%s region bytes %zu", table_case->name,
              table_case->region->byte_count);
        CHECK(table_case->region->byte_count /
                      NATIVE_ARCADE_REGION_RECORD_BYTES -
                      1 ==
                  table_case->region_records,
              "%s region records", table_case->name);
        CHECK(table_case->region->identity == table_case->region_identity &&
                  native_arcade_region_descriptor_valid(table_case->region),
              "%s region FNV", table_case->name);
        sha256_hex(table_case->region->bytes,
                   table_case->region->byte_count, hash);
        CHECK(strcmp(hash, table_case->region_sha256) == 0,
              "%s region SHA %s", table_case->name, hash);

        CHECK((size_t)table_case->respawn->byte_count ==
                  table_case->respawn_bytes,
              "%s respawn bytes %" PRIu32, table_case->name,
              table_case->respawn->byte_count);
        CHECK((size_t)table_case->respawn->byte_count /
                      NATIVE_ARCADE_RESPAWN_RECORD_BYTES -
                      1 ==
                  table_case->respawn_records,
              "%s respawn records", table_case->name);
        CHECK(table_case->respawn->identity ==
                      table_case->respawn_identity &&
                  native_arcade_respawn_descriptor_valid(table_case->respawn),
              "%s respawn FNV", table_case->name);
        sha256_hex(table_case->respawn->bytes,
                   table_case->respawn->byte_count, hash);
        CHECK(strcmp(hash, table_case->respawn_sha256) == 0,
              "%s respawn SHA %s", table_case->name, hash);
    }

    CHECK(native_arcade_later_region_table(0) == NULL &&
              native_arcade_later_region_table(1) == NULL &&
              native_arcade_later_region_table(6) == NULL &&
              native_arcade_later_region_table(UINT8_MAX) == NULL,
          "invalid region lookup");
    CHECK(native_arcade_later_respawn_table(0) == NULL &&
              native_arcade_later_respawn_table(1) == NULL &&
              native_arcade_later_respawn_table(6) == NULL &&
              native_arcade_later_respawn_table(UINT8_MAX) == NULL,
          "invalid respawn lookup");
}

static void test_region_lines(void)
{
    static const uint8_t sentinel[NATIVE_ARCADE_REGION_RECORD_BYTES] = {
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0,
    };
    size_t case_index;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        size_t record_index;
        for (record_index = 0; record_index < table_case->region_records;
             ++record_index) {
            const uint8_t *record =
                table_case->region->bytes +
                record_index * NATIVE_ARCADE_REGION_RECORD_BYTES;
            uint8_t local[2 * NATIVE_ARCADE_REGION_RECORD_BYTES];
            NativeArcadeRegionTable one;
            int first = signed_byte(record[0]);
            bool horizontal = first < 0;
            int coordinate = horizontal ? signed_byte(record[1]) : first;
            int tangent = horizontal ? -first : -signed_byte(record[1]);
            unsigned side;

            memcpy(local, record, NATIVE_ARCADE_REGION_RECORD_BYTES);
            memcpy(local + NATIVE_ARCADE_REGION_RECORD_BYTES, sentinel,
                   sizeof(sentinel));
            one.bytes = local;
            one.byte_count = sizeof(local);
            one.identity =
                native_arcade_region_table_identity(local, sizeof(local));
            CHECK(native_arcade_region_descriptor_valid(&one),
                  "%s region %zu one-line descriptor",
                  table_case->name, record_index);

            for (side = 0; side < 2; ++side) {
                uint8_t expected = record[side == 0 ? 3 : 4];
                uint8_t live_layer = expected == 0 ? 1u : 0u;
                int start_x = horizontal ? tangent : coordinate;
                int start_y = horizontal ? coordinate : tangent;
                int current_across = coordinate + (side == 0 ? -1 : 1);
                int current_x = horizontal ? tangent : current_across;
                int current_y = horizontal ? current_across : tangent;
                NativeArcadeRegionResult result = {
                    NATIVE_ARCADE_REGION_EVENT_NONE, -99, 0xaa, 0xbb,
                };
                NativeArcadeRegionEvent event =
                    expected == NATIVE_ARCADE_REGION_FINISH_LAYER
                        ? NATIVE_ARCADE_REGION_EVENT_FINISH
                        : NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED;
                CHECK(native_arcade_region_departure(
                          &one, live_layer, (int16_t)start_x,
                          (int16_t)start_y, (int16_t)current_x,
                          (int16_t)current_y, &result),
                      "%s region %zu side %u call",
                      table_case->name, record_index, side);
                CHECK(result.record_index == 0 &&
                          result.old_layer == live_layer &&
                          result.new_layer == expected &&
                          result.event == event,
                      "%s region %zu side %u result %d/%u/%u/%d",
                      table_case->name, record_index, side,
                      result.record_index, result.old_layer,
                      result.new_layer, result.event);
            }
        }
    }
}

static void test_region_first_match(void)
{
    static const uint8_t sentinel[NATIVE_ARCADE_REGION_RECORD_BYTES] = {
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0,
    };
    uint8_t bytes[3 * NATIVE_ARCADE_REGION_RECORD_BYTES];
    const uint8_t *record = native_arcade_region_intermediate.bytes;
    NativeArcadeRegionTable table;
    NativeArcadeRegionResult result;
    int first = signed_byte(record[0]);
    bool horizontal = first < 0;
    int coordinate = horizontal ? signed_byte(record[1]) : first;
    int tangent = horizontal ? -first : -signed_byte(record[1]);
    int start_x = horizontal ? tangent : coordinate;
    int start_y = horizontal ? coordinate : tangent;
    int current_x = horizontal ? tangent : coordinate + 1;
    int current_y = horizontal ? coordinate + 1 : tangent;

    memcpy(bytes, record, NATIVE_ARCADE_REGION_RECORD_BYTES);
    memcpy(bytes + NATIVE_ARCADE_REGION_RECORD_BYTES, record,
           NATIVE_ARCADE_REGION_RECORD_BYTES);
    bytes[NATIVE_ARCADE_REGION_RECORD_BYTES + 3] = 0x7du;
    bytes[NATIVE_ARCADE_REGION_RECORD_BYTES + 4] = 0x7eu;
    memcpy(bytes + 2 * NATIVE_ARCADE_REGION_RECORD_BYTES, sentinel,
           sizeof(sentinel));
    table.bytes = bytes;
    table.byte_count = sizeof(bytes);
    table.identity =
        native_arcade_region_table_identity(bytes, sizeof(bytes));
    CHECK(native_arcade_region_descriptor_valid(&table),
          "first-match descriptor");
    CHECK(native_arcade_region_departure(
              &table, 0x55u, (int16_t)start_x, (int16_t)start_y,
              (int16_t)current_x, (int16_t)current_y, &result) &&
              result.record_index == 0 && result.new_layer == record[4],
          "first matching region record");
}

static NativeArcadeRespawnOccupancy empty_occupancy(void)
{
    NativeArcadeRespawnOccupancy occupancy = {0};
    occupancy.player_count = 1;
    occupancy.self_index = 0;
    return occupancy;
}

static uint32_t test_distance(int16_t ax, int16_t ay,
                              uint8_t bx, uint8_t by)
{
    uint32_t dx = (uint32_t)(ax >= (int16_t)bx
                                 ? ax - (int16_t)bx
                                 : (int16_t)bx - ax) *
                  16u;
    uint32_t dy = (uint32_t)(ay >= (int16_t)by
                                 ? ay - (int16_t)by
                                 : (int16_t)by - ay) *
                  16u;
    uint32_t larger = dx > dy ? dx : dy;
    uint32_t smaller = dx > dy ? dy : dx;
    return larger + (smaller >> 3) * 3u;
}

static void test_every_respawn_record(void)
{
    size_t case_index;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        NativeArcadeRespawnOccupancy occupancy = empty_occupancy();
        size_t record_index;
        for (record_index = 0; record_index < table_case->respawn_records;
             ++record_index) {
            const uint8_t *record =
                table_case->respawn->bytes +
                record_index * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
            NativeArcadeRespawnQuery query = {
                (int16_t)record[0], (int16_t)record[1], record[2],
            };
            NativeArcadeRespawnTarget target;
            size_t first = record_index;
            size_t prior;

            for (prior = 0; prior < record_index; ++prior) {
                const uint8_t *earlier =
                    table_case->respawn->bytes +
                    prior * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
                if (memcmp(earlier, record,
                           NATIVE_ARCADE_RESPAWN_RECORD_BYTES) == 0) {
                    first = prior;
                    break;
                }
            }
            CHECK(native_arcade_respawn_select(
                      table_case->respawn->bytes,
                      table_case->respawn->byte_count,
                      &query, &occupancy, &target),
                  "%s respawn %zu call", table_case->name, record_index);
            CHECK(target.source == NATIVE_ARCADE_RESPAWN_NEAREST &&
                      target.record_index == (int)first &&
                      target.word_x == (int16_t)((unsigned)record[0] * 8u + 4u) &&
                      target.word_y == (int16_t)((unsigned)record[1] * 8u + 4u) &&
                      target.layer == record[2],
                  "%s respawn %zu nearest %d/%d",
                  table_case->name, record_index,
                  target.source, target.record_index);
        }
    }
}

static void test_respawn_fallback_failure_and_occupied(void)
{
    size_t case_index;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        NativeArcadeRespawnOccupancy occupancy = empty_occupancy();
        NativeArcadeRespawnQuery query = {0, 0, 0};
        NativeArcadeRespawnTarget target;
        uint8_t maximum_layer = 0;
        int last_maximum = -1;
        size_t record_index;

        for (record_index = 0; record_index < table_case->respawn_records;
             ++record_index) {
            const uint8_t *record =
                table_case->respawn->bytes +
                record_index * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
            if (record[2] >= maximum_layer) {
                maximum_layer = record[2];
                last_maximum = (int)record_index;
            }
        }
        CHECK(maximum_layer < 0x7eu, "%s maximum layer", table_case->name);
        query.saved_layer = (uint8_t)(maximum_layer + 1u);
        CHECK(native_arcade_respawn_select(
                  table_case->respawn->bytes,
                  table_case->respawn->byte_count,
                  &query, &occupancy, &target) &&
                  target.source == NATIVE_ARCADE_RESPAWN_FALLBACK &&
                  target.record_index == last_maximum,
              "%s fallback %d/%d", table_case->name,
              target.source, target.record_index);

        query.saved_layer = 0x7fu;
        CHECK(native_arcade_respawn_select(
                  table_case->respawn->bytes,
                  table_case->respawn->byte_count,
                  &query, &occupancy, &target) &&
                  target.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE &&
                  target.record_index == -1 && target.layer == 0xffu,
              "%s total failure", table_case->name);

        occupancy.player_count = 2;
        occupancy.players[1].present = true;
        occupancy.players[1].word_x =
            (int16_t)((unsigned)table_case->respawn->bytes[0] * 8u + 4u);
        occupancy.players[1].word_y =
            (int16_t)((unsigned)table_case->respawn->bytes[1] * 8u + 4u);
        query.saved_cell_x = (int16_t)table_case->respawn->bytes[0];
        query.saved_cell_y = (int16_t)table_case->respawn->bytes[1];
        query.saved_layer = table_case->respawn->bytes[2];
        CHECK(native_arcade_respawn_select(
                  table_case->respawn->bytes,
                  table_case->respawn->byte_count,
                  &query, &occupancy, &target),
              "%s occupied call", table_case->name);
        CHECK(!(target.word_x == occupancy.players[1].word_x &&
                target.word_y == occupancy.players[1].word_y &&
                target.layer == query.saved_layer),
              "%s occupied record reused", table_case->name);
        occupancy.players[1].present = false;
        CHECK(native_arcade_respawn_select(
                  table_case->respawn->bytes,
                  table_case->respawn->byte_count,
                  &query, &occupancy, &target) &&
                  target.source == NATIVE_ARCADE_RESPAWN_NEAREST &&
                  target.record_index == 0,
              "%s occupied retry", table_case->name);
    }
}

static void test_respawn_ties(void)
{
    size_t case_index;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        NativeArcadeRespawnOccupancy occupancy = empty_occupancy();
        bool found = false;
        size_t first_index;

        for (first_index = 0;
             first_index < table_case->respawn_records && !found;
             ++first_index) {
            const uint8_t *first =
                table_case->respawn->bytes +
                first_index * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
            size_t second_index;
            for (second_index = first_index + 1;
                 second_index < table_case->respawn_records && !found;
                 ++second_index) {
                const uint8_t *second =
                    table_case->respawn->bytes +
                    second_index * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
                int16_t candidates_x[2];
                int16_t candidates_y[2];
                size_t x_choice;
                size_t y_choice;

                if (first[2] != second[2]) continue;
                candidates_x[0] =
                    (int16_t)(((unsigned)first[0] + second[0]) / 2u);
                candidates_x[1] = (int16_t)(candidates_x[0] + 1);
                candidates_y[0] =
                    (int16_t)(((unsigned)first[1] + second[1]) / 2u);
                candidates_y[1] = (int16_t)(candidates_y[0] + 1);
                for (x_choice = 0; x_choice < COUNT(candidates_x) && !found;
                     ++x_choice) {
                    for (y_choice = 0;
                         y_choice < COUNT(candidates_y) && !found;
                         ++y_choice) {
                        uint32_t best = UINT32_C(0x300);
                        int earliest = -1;
                        unsigned ties = 0;
                        size_t record_index;

                        for (record_index = 0;
                             record_index < table_case->respawn_records;
                             ++record_index) {
                            const uint8_t *record =
                                table_case->respawn->bytes +
                                record_index *
                                    NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
                            uint32_t distance;
                            if (record[2] != first[2]) continue;
                            distance = test_distance(
                                candidates_x[x_choice],
                                candidates_y[y_choice],
                                record[0], record[1]);
                            if (distance < best) {
                                best = distance;
                                earliest = (int)record_index;
                                ties = 1;
                            } else if (distance == best) {
                                ++ties;
                            }
                        }
                        if (ties >= 2 && best < UINT32_C(0x300)) {
                            NativeArcadeRespawnQuery query = {
                                candidates_x[x_choice],
                                candidates_y[y_choice],
                                first[2],
                            };
                            NativeArcadeRespawnTarget target;
                            CHECK(native_arcade_respawn_select(
                                      table_case->respawn->bytes,
                                      table_case->respawn->byte_count,
                                      &query, &occupancy, &target) &&
                                      target.source ==
                                          NATIVE_ARCADE_RESPAWN_NEAREST &&
                                      target.record_index == earliest,
                                  "%s tie earliest %d/%d",
                                  table_case->name,
                                  target.record_index, earliest);
                            found = true;
                        }
                    }
                }
            }
        }
        CHECK(found, "%s tie vector found", table_case->name);
    }
}

static void test_repeated_records(void)
{
    size_t case_index;
    unsigned total_repeats = 0;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        uint8_t repeated[3 * NATIVE_ARCADE_RESPAWN_RECORD_BYTES];
        NativeArcadeRespawnOccupancy occupancy = empty_occupancy();
        NativeArcadeRespawnQuery query;
        NativeArcadeRespawnTarget target;
        size_t second;

        memcpy(repeated, table_case->respawn->bytes,
               NATIVE_ARCADE_RESPAWN_RECORD_BYTES);
        memcpy(repeated + NATIVE_ARCADE_RESPAWN_RECORD_BYTES,
               table_case->respawn->bytes,
               NATIVE_ARCADE_RESPAWN_RECORD_BYTES);
        repeated[8] = 0xffu;
        repeated[9] = 0xffu;
        repeated[10] = 0xffu;
        repeated[11] = 0;
        query = (NativeArcadeRespawnQuery){
            (int16_t)repeated[0], (int16_t)repeated[1], repeated[2],
        };
        CHECK(native_arcade_respawn_select(
                  repeated, sizeof(repeated), &query, &occupancy, &target) &&
                  target.source == NATIVE_ARCADE_RESPAWN_NEAREST &&
                  target.record_index == 0,
              "%s repeated-record order", table_case->name);

        for (second = 1; second < table_case->respawn_records; ++second) {
            const uint8_t *record =
                table_case->respawn->bytes +
                second * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
            size_t first;
            for (first = 0; first < second; ++first) {
                const uint8_t *earlier =
                    table_case->respawn->bytes +
                    first * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
                if (memcmp(earlier, record,
                           NATIVE_ARCADE_RESPAWN_RECORD_BYTES) == 0) {
                    NativeArcadeRespawnOccupancy decoded_occupancy =
                        empty_occupancy();
                    NativeArcadeRespawnQuery decoded_query = {
                        (int16_t)record[0], (int16_t)record[1], record[2],
                    };
                    NativeArcadeRespawnTarget decoded_target;
                    ++total_repeats;
                    CHECK(native_arcade_respawn_select(
                              table_case->respawn->bytes,
                              table_case->respawn->byte_count,
                              &decoded_query, &decoded_occupancy,
                              &decoded_target) &&
                              decoded_target.record_index == (int)first,
                          "%s repeated %zu -> %zu",
                          table_case->name, second, first);
                    break;
                }
            }
        }
    }
    CHECK(total_repeats >= 2, "decoded repeated records %u", total_repeats);
}

static void test_canonical_copies_and_cross_race(void)
{
    uint8_t region_copy[700];
    uint8_t respawn_copy[700];
    size_t case_index;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        NativeArcadeRegionTable region;
        NativeArcadeRespawnTable respawn;
        size_t other_index = (case_index + 1) % COUNT(later_cases);

        memcpy(region_copy, table_case->region->bytes,
               table_case->region->byte_count);
        region = (NativeArcadeRegionTable){
            region_copy,
            table_case->region->byte_count,
            table_case->region->identity,
        };
        memcpy(respawn_copy, table_case->respawn->bytes,
               table_case->respawn->byte_count);
        respawn = (NativeArcadeRespawnTable){
            respawn_copy,
            table_case->respawn->byte_count,
            table_case->respawn->identity,
        };
        CHECK(native_arcade_later_region_is_canonical(
                  table_case->race, &region),
              "%s copied region", table_case->name);
        CHECK(native_arcade_later_respawn_is_canonical(
                  table_case->race, &respawn),
              "%s copied respawn", table_case->name);
        CHECK(!native_arcade_later_region_is_canonical(
                  later_cases[other_index].race, &region),
              "%s cross-race region", table_case->name);
        CHECK(!native_arcade_later_respawn_is_canonical(
                  later_cases[other_index].race, &respawn),
              "%s cross-race respawn", table_case->name);
    }

    CHECK(!native_arcade_later_region_is_canonical(0, NULL),
          "null region canonical");
    CHECK(!native_arcade_later_respawn_is_canonical(0, NULL),
          "null respawn canonical");
}

static void test_malformed_tables(void)
{
    uint8_t bytes[706];
    size_t case_index;

    for (case_index = 0; case_index < COUNT(later_cases); ++case_index) {
        const LaterTableCase *table_case = &later_cases[case_index];
        NativeArcadeRegionTable region;
        NativeArcadeRespawnTable respawn;
        size_t count;

        count = table_case->region->byte_count;
        memcpy(bytes, table_case->region->bytes, count);
        CHECK(!native_arcade_region_table_valid(bytes, count - 1),
              "%s short region", table_case->name);
        memset(bytes + count, 0, NATIVE_ARCADE_REGION_RECORD_BYTES);
        CHECK(!native_arcade_region_table_valid(
                  bytes, count + NATIVE_ARCADE_REGION_RECORD_BYTES),
              "%s extended region", table_case->name);
        memcpy(bytes, table_case->region->bytes, count);
        bytes[5] = 1;
        CHECK(!native_arcade_region_table_valid(bytes, count),
              "%s reserved region", table_case->name);
        memcpy(bytes, table_case->region->bytes, count);
        bytes[count - 1] = 1;
        CHECK(!native_arcade_region_table_valid(bytes, count),
              "%s sentinel region", table_case->name);
        memcpy(bytes, table_case->region->bytes, count);
        bytes[3] = 0xffu;
        bytes[4] = 0xffu;
        CHECK(!native_arcade_region_table_valid(bytes, count),
              "%s layer region", table_case->name);
        memcpy(bytes, table_case->region->bytes, count);
        bytes[3] = bytes[3] == 0x7eu ? 0x7du : 0x7eu;
        region = (NativeArcadeRegionTable){
            bytes, count,
            native_arcade_region_table_identity(bytes, count),
        };
        CHECK(native_arcade_region_descriptor_valid(&region) &&
                  !native_arcade_later_region_is_canonical(
                      table_case->race, &region),
              "%s mutated region identity", table_case->name);

        count = table_case->respawn->byte_count;
        memcpy(bytes, table_case->respawn->bytes, count);
        CHECK(!native_arcade_respawn_table_valid(bytes, count - 1),
              "%s short respawn", table_case->name);
        memset(bytes + count, 0, NATIVE_ARCADE_RESPAWN_RECORD_BYTES);
        CHECK(!native_arcade_respawn_table_valid(
                  bytes, count + NATIVE_ARCADE_RESPAWN_RECORD_BYTES),
              "%s extended respawn", table_case->name);
        memcpy(bytes, table_case->respawn->bytes, count);
        bytes[3] = 1;
        CHECK(!native_arcade_respawn_table_valid(bytes, count),
              "%s reserved respawn", table_case->name);
        memcpy(bytes, table_case->respawn->bytes, count);
        bytes[count - 1] = 1;
        CHECK(!native_arcade_respawn_table_valid(bytes, count),
              "%s sentinel respawn", table_case->name);
        memcpy(bytes, table_case->respawn->bytes, count);
        bytes[2] = 0x80u;
        CHECK(!native_arcade_respawn_table_valid(bytes, count),
              "%s layer respawn", table_case->name);
        memcpy(bytes, table_case->respawn->bytes, count);
        bytes[0] = 0xffu;
        CHECK(!native_arcade_respawn_table_valid(bytes, count),
              "%s x respawn", table_case->name);
        memcpy(bytes, table_case->respawn->bytes, count);
        bytes[0] = bytes[0] == 0xfeu ? 0xfdu : (uint8_t)(bytes[0] + 1u);
        respawn = (NativeArcadeRespawnTable){
            bytes, (uint32_t)count,
            native_arcade_respawn_table_identity(bytes, count),
        };
        CHECK(native_arcade_respawn_descriptor_valid(&respawn) &&
                  !native_arcade_later_respawn_is_canonical(
                      table_case->race, &respawn),
              "%s mutated respawn identity", table_case->name);
    }
}

int main(void)
{
    test_exact_descriptors();
    test_region_lines();
    test_region_first_match();
    test_every_respawn_record();
    test_respawn_fallback_failure_and_occupied();
    test_respawn_ties();
    test_repeated_records();
    test_canonical_copies_and_cross_race();
    test_malformed_tables();

    if (failures != 0) {
        fprintf(stderr, "%d later table test(s) failed\n", failures);
        return 1;
    }
    puts("native arcade later region/respawn table tests passed");
    return 0;
}

