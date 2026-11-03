#include "native_arcade_occupancy.h"

#include <limits.h>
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

static int32_t long_of_bits(uint32_t bits)
{
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static int32_t position_with_words(int16_t high, uint16_t low)
{
    uint32_t bits = ((uint32_t)(uint16_t)high << 16) | (uint32_t)low;
    return long_of_bits(bits);
}

static void init_sources(NativeArcadeBody players[2],
                         NativeArcadeActors *actors)
{
    size_t slot;
    memset(players, 0, sizeof(NativeArcadeBody) * 2u);
    memset(actors, 0, sizeof(*actors));
    for (slot = 0; slot < 2; ++slot) players[slot].index = (uint8_t)slot;
}

static bool slot_equal(const NativeArcadeOccupancySlot *left,
                       const NativeArcadeOccupancySlot *right)
{
    return left->present == right->present &&
           left->word_x == right->word_x && left->word_y == right->word_y;
}

static bool snapshot_equal(const NativeArcadeOccupancySnapshot *left,
                           const NativeArcadeOccupancySnapshot *right)
{
    size_t slot;
    if (left->player_count != right->player_count) return false;
    for (slot = 0; slot < COUNT(left->players); ++slot) {
        if (!slot_equal(&left->players[slot], &right->players[slot])) {
            return false;
        }
    }
    for (slot = 0; slot < COUNT(left->steelies); ++slot) {
        if (!slot_equal(&left->steelies[slot], &right->steelies[slot])) {
            return false;
        }
    }
    for (slot = 0; slot < COUNT(left->slinkies); ++slot) {
        if (!slot_equal(&left->slinkies[slot], &right->slinkies[slot])) {
            return false;
        }
    }
    return true;
}

static const NativeArcadeOccupancySlot *flat_slot(
    const NativeArcadeOccupancySnapshot *snapshot,
    size_t flat)
{
    if (flat < 2) return &snapshot->players[flat];
    if (flat < 4) return &snapshot->steelies[flat - 2];
    return &snapshot->slinkies[flat - 4];
}

static void set_flat_source(NativeArcadeBody players[2],
                            NativeArcadeActors *actors,
                            size_t flat,
                            uint8_t active,
                            int16_t word_x,
                            int16_t word_y)
{
    if (flat < 2) {
        players[flat].active = active;
        players[flat].x = position_with_words(word_x, UINT16_C(0x5aa5));
        players[flat].y = position_with_words(word_y, UINT16_C(0xa55a));
    } else if (flat < 4) {
        NativeArcadeBody *body = &actors->steelies[flat - 2].body;
        body->active = active;
        body->x = position_with_words(word_x, UINT16_C(0x5aa5));
        body->y = position_with_words(word_y, UINT16_C(0xa55a));
    } else {
        NativeArcadeSlinky *slinky = &actors->slinkies[flat - 4];
        slinky->active = active;
        slinky->x = position_with_words(word_x, UINT16_C(0x5aa5));
        slinky->y = position_with_words(word_y, UINT16_C(0xa55a));
    }
}

static void test_capture_validation_and_normalization(void)
{
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot output;
    NativeArcadeOccupancySnapshot before;

    init_sources(players, &actors);
    players[0].active = 1;
    players[0].x = position_with_words(10, 7);
    players[0].y = position_with_words(-10, 9);
    players[1].active = 1;
    players[1].x = position_with_words(111, UINT16_MAX);
    players[1].y = position_with_words(112, UINT16_MAX);
    actors.steelies[0].body.x = position_with_words(20, 1);
    actors.steelies[0].body.y = position_with_words(21, 2);
    actors.slinkies[3].x = position_with_words(30, 3);
    actors.slinkies[3].y = position_with_words(31, 4);

    memset(&output, 0xa5, sizeof(output));
    CHECK(native_arcade_occupancy_capture(players, 1, &actors, &output),
          "one-player capture");
    CHECK(native_arcade_occupancy_valid(&output), "captured snapshot valid");
    CHECK(output.player_count == 1 && output.players[0].present &&
              output.players[0].word_x == 10 &&
              output.players[0].word_y == -10,
          "player captured");
    CHECK(!output.players[1].present && output.players[1].word_x == 0 &&
              output.players[1].word_y == 0,
          "past-count player normalized");
    CHECK(!output.steelies[0].present && output.steelies[0].word_x == 0 &&
              output.steelies[0].word_y == 0,
          "absent Steelie normalized");
    CHECK(!output.slinkies[3].present && output.slinkies[3].word_x == 0 &&
              output.slinkies[3].word_y == 0,
          "absent slinky normalized");

    memset(&output, 0x3c, sizeof(output));
    memcpy(&before, &output, sizeof(before));
    CHECK(!native_arcade_occupancy_capture(NULL, 1, &actors, &output),
          "NULL players refused");
    CHECK(memcmp(&before, &output, sizeof(output)) == 0,
          "NULL players leave output");
    CHECK(!native_arcade_occupancy_capture(players, 1, NULL, &output),
          "NULL actors refused");
    CHECK(memcmp(&before, &output, sizeof(output)) == 0,
          "NULL actors leave output");
    CHECK(!native_arcade_occupancy_capture(players, 0, &actors, &output),
          "zero players refused");
    CHECK(!native_arcade_occupancy_capture(players, 3, &actors, &output),
          "three players refused");
    CHECK(!native_arcade_occupancy_capture(players, 1, &actors, NULL),
          "NULL output refused");
    players[0].index = 1;
    CHECK(!native_arcade_occupancy_capture(players, 1, &actors, &output),
          "bad P0 identity refused");
    CHECK(memcmp(&before, &output, sizeof(output)) == 0,
          "bad identity leaves output");
    players[0].index = 0;
    players[1].index = 0;
    CHECK(!native_arcade_occupancy_capture(players, 2, &actors, &output),
          "bad P1 identity refused");

    CHECK(!native_arcade_occupancy_valid(NULL), "NULL snapshot invalid");
    memset(&output, 0, sizeof(output));
    output.player_count = 0;
    CHECK(!native_arcade_occupancy_valid(&output), "zero count invalid");
    output.player_count = 3;
    CHECK(!native_arcade_occupancy_valid(&output), "large count invalid");
    output.player_count = 1;
    output.players[1].present = true;
    CHECK(!native_arcade_occupancy_valid(&output), "past-count live invalid");
    output.players[1].present = false;
    output.players[1].word_x = 1;
    CHECK(!native_arcade_occupancy_valid(&output), "absent dirt invalid");
}

static void test_high_words_and_raw_presence(void)
{
    static const int16_t words[] = {0, 1, INT16_MAX, INT16_MIN, -1};
    static const uint16_t lows[] = {0, UINT16_C(0x0001), UINT16_C(0x55aa),
                                    UINT16_C(0x8000), UINT16_MAX};
    static const uint8_t active_values[] = {0, 1, 2, 3, 0x80, 0xff};
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot snapshot;
    size_t i;
    size_t low;

    init_sources(players, &actors);
    players[0].active = 1;
    for (i = 0; i < COUNT(words); ++i) {
        for (low = 0; low < COUNT(lows); ++low) {
            players[0].x = position_with_words(words[i], lows[low]);
            players[0].y = position_with_words(words[COUNT(words) - 1 - i],
                                                lows[COUNT(lows) - 1 - low]);
            CHECK(native_arcade_occupancy_capture(players, 1, &actors,
                                                   &snapshot),
                  "high-word capture %zu,%zu", i, low);
            CHECK(snapshot.players[0].word_x == words[i] &&
                      snapshot.players[0].word_y ==
                          words[COUNT(words) - 1 - i],
                  "portable high words %zu,%zu", i, low);
        }
    }

    for (i = 0; i < COUNT(active_values); ++i) {
        init_sources(players, &actors);
        set_flat_source(players, &actors, 0, active_values[i], 10, 11);
        set_flat_source(players, &actors, 2, active_values[i], 20, 21);
        set_flat_source(players, &actors, 4, active_values[i], 30, 31);
        CHECK(native_arcade_occupancy_capture(players, 1, &actors,
                                               &snapshot),
              "active byte %u", active_values[i]);
        CHECK(snapshot.players[0].present == (active_values[i] != 0) &&
                  snapshot.steelies[0].present == (active_values[i] != 0) &&
                  snapshot.slinkies[0].present == (active_values[i] != 0),
              "raw active byte %u", active_values[i]);
        if (active_values[i] == 0) {
            CHECK(snapshot.players[0].word_x == 0 &&
                      snapshot.steelies[0].word_x == 0 &&
                      snapshot.slinkies[0].word_x == 0,
                  "inactive byte normalized");
        }
    }
}

static void test_irrelevant_fields_and_hash_normalization(void)
{
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot clean;
    NativeArcadeOccupancySnapshot changed;
    uint32_t clean_hash;

    init_sources(players, &actors);
    set_flat_source(players, &actors, 0, 1, 10, 11);
    set_flat_source(players, &actors, 2, 2, 20, 21);
    set_flat_source(players, &actors, 4, 0xff, 30, 31);
    CHECK(native_arcade_occupancy_capture(players, 1, &actors, &clean),
          "clean capture");
    clean_hash = native_arcade_occupancy_hash(&clean);

    players[0].state = 0xff;
    players[0].layer = 0xfe;
    players[0].support = 0xfd;
    players[0].z = INT32_MIN;
    players[0].velocity_x = INT32_MAX;
    actors.steelies[0].body.state = 0xff;
    actors.steelies[0].body.layer = 0xfe;
    actors.steelies[0].body.support = 0xfd;
    actors.steelies[0].body.z = INT32_MAX;
    actors.steelies[0].graph = 0xff;
    actors.slinkies[0].state = 0xff;
    actors.slinkies[0].layer = 0xfe;
    actors.slinkies[0].z = INT32_MIN;
    actors.slinkies[0].path = 0xff;
    actors.race = 0xff;
    actors.ground = NULL;
    CHECK(native_arcade_occupancy_capture(players, 1, &actors, &changed),
          "occupancy ignores foreign actor validity");
    CHECK(snapshot_equal(&clean, &changed),
          "state/layer/support/Z do not enter snapshot");
    CHECK(native_arcade_occupancy_hash(&changed) == clean_hash,
          "irrelevant fields do not enter hash");

    init_sources(players, &actors);
    set_flat_source(players, &actors, 0, 0, 100, 101);
    set_flat_source(players, &actors, 2, 0, 200, 201);
    set_flat_source(players, &actors, 4, 0, 300, 301);
    CHECK(native_arcade_occupancy_capture(players, 1, &actors, &clean),
          "first absent capture");
    set_flat_source(players, &actors, 0, 0, -100, -101);
    set_flat_source(players, &actors, 2, 0, -200, -201);
    set_flat_source(players, &actors, 4, 0, -300, -301);
    CHECK(native_arcade_occupancy_capture(players, 1, &actors, &changed),
          "second absent capture");
    CHECK(snapshot_equal(&clean, &changed), "absent dirt normalized");
    CHECK(native_arcade_occupancy_hash(&clean) ==
              native_arcade_occupancy_hash(&changed),
          "absent dirt hash normalized");
}

static size_t expected_dense(const NativeArcadeOccupancySnapshot *snapshot,
                             NativeArcadeOccupancyMoverKind kind,
                             uint8_t mover_slot,
                             int16_t expected_x[7])
{
    size_t count = 0;
    size_t flat;
    for (flat = 0; flat < 8; ++flat) {
        const NativeArcadeOccupancySlot *slot = flat_slot(snapshot, flat);
        bool mover = (kind == NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER &&
                      flat == mover_slot) ||
                     (kind == NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE &&
                      flat == (size_t)mover_slot + 2u);
        if (slot->present && !mover) expected_x[count++] = slot->word_x;
    }
    return count;
}

static void test_all_presence_masks_and_adapters(void)
{
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    unsigned mask;

    for (mask = 0; mask < 256; ++mask) {
        NativeArcadeOccupancySnapshot snapshot;
        NativeArcadeRespawnOccupancy respawn;
        NativeArcadeDispatchOccupant dispatch[7];
        int16_t expected_x[7];
        size_t flat;
        size_t count;
        size_t expected_count;

        init_sources(players, &actors);
        for (flat = 0; flat < 8; ++flat) {
            uint8_t active = (mask & (1u << flat)) != 0
                                 ? (uint8_t)(0x80u + (unsigned)flat)
                                 : UINT8_C(0);
            set_flat_source(players, &actors, flat, active,
                            (int16_t)(10 + (int)flat),
                            (int16_t)(110 + (int)flat));
        }
        CHECK(native_arcade_occupancy_capture(players, 2, &actors,
                                               &snapshot),
              "mask %02x capture", mask);
        for (flat = 0; flat < 8; ++flat) {
            const NativeArcadeOccupancySlot *slot = flat_slot(&snapshot, flat);
            bool present = (mask & (1u << flat)) != 0;
            CHECK(slot->present == present, "mask %02x slot %zu presence",
                  mask, flat);
            CHECK(slot->word_x == (present ? (int16_t)(10 + (int)flat) : 0),
                  "mask %02x slot %zu x", mask, flat);
        }

        CHECK(native_arcade_occupancy_respawn_view(&snapshot, 1, &respawn),
              "mask %02x respawn", mask);
        CHECK(respawn.player_count == 2 && respawn.self_index == 1,
              "mask %02x respawn identity", mask);
        for (flat = 0; flat < 2; ++flat) {
            CHECK(respawn.players[flat].present ==
                      snapshot.players[flat].present &&
                      respawn.players[flat].word_x ==
                      snapshot.players[flat].word_x,
                  "mask %02x respawn player %zu", mask, flat);
        }
        for (flat = 0; flat < 2; ++flat) {
            CHECK(respawn.steelies[flat].present ==
                      snapshot.steelies[flat].present &&
                      respawn.steelies[flat].word_x ==
                      snapshot.steelies[flat].word_x,
                  "mask %02x respawn Steelie %zu", mask, flat);
        }
        for (flat = 0; flat < 4; ++flat) {
            CHECK(respawn.slinkies[flat].present ==
                      snapshot.slinkies[flat].present &&
                      respawn.slinkies[flat].word_x ==
                      snapshot.slinkies[flat].word_x,
                  "mask %02x respawn slinky %zu", mask, flat);
        }

        expected_count = expected_dense(
            &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0, expected_x);
        count = SIZE_MAX;
        CHECK(native_arcade_occupancy_dispatch_view(
                  &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0,
                  dispatch, COUNT(dispatch), &count),
              "mask %02x P0 dispatch", mask);
        CHECK(count == expected_count, "mask %02x P0 count %zu/%zu", mask,
              count, expected_count);
        for (flat = 0; flat < count; ++flat) {
            CHECK(dispatch[flat].x_word == expected_x[flat],
                  "mask %02x P0 order %zu", mask, flat);
        }

        expected_count = expected_dense(
            &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 1, expected_x);
        count = SIZE_MAX;
        CHECK(native_arcade_occupancy_dispatch_view(
                  &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 1,
                  dispatch, COUNT(dispatch), &count),
              "mask %02x P1 dispatch", mask);
        CHECK(count == expected_count, "mask %02x P1 count %zu/%zu", mask,
              count, expected_count);
        for (flat = 0; flat < count; ++flat) {
            CHECK(dispatch[flat].x_word == expected_x[flat],
                  "mask %02x P1 order %zu", mask, flat);
        }

        expected_count = expected_dense(
            &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 0, expected_x);
        count = SIZE_MAX;
        CHECK(native_arcade_occupancy_dispatch_view(
                  &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 0,
                  dispatch, COUNT(dispatch), &count),
              "mask %02x B0 dispatch", mask);
        CHECK(count == expected_count, "mask %02x B0 count %zu/%zu", mask,
              count, expected_count);
        for (flat = 0; flat < count; ++flat) {
            CHECK(dispatch[flat].x_word == expected_x[flat],
                  "mask %02x B0 order %zu", mask, flat);
        }

        expected_count = expected_dense(
            &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 1, expected_x);
        count = SIZE_MAX;
        CHECK(native_arcade_occupancy_dispatch_view(
                  &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 1,
                  dispatch, COUNT(dispatch), &count),
              "mask %02x B1 dispatch", mask);
        CHECK(count == expected_count, "mask %02x B1 count %zu/%zu", mask,
              count, expected_count);
        for (flat = 0; flat < count; ++flat) {
            CHECK(dispatch[flat].x_word == expected_x[flat],
                  "mask %02x B1 order %zu", mask, flat);
        }
    }
}

static void test_capacity_and_failure_atomicity(void)
{
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot snapshot;
    NativeArcadeDispatchOccupant output[7];
    NativeArcadeDispatchOccupant before[7];
    NativeArcadeRespawnOccupancy respawn;
    NativeArcadeRespawnOccupancy respawn_before;
    size_t count;
    size_t flat;

    init_sources(players, &actors);
    for (flat = 0; flat < 8; ++flat) {
        set_flat_source(players, &actors, flat, 1,
                        (int16_t)(10 + (int)flat),
                        (int16_t)(20 + (int)flat));
    }
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot),
          "full capture");
    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    count = 99;
    CHECK(!native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0,
              output, 6, &count),
          "capacity six refused");
    CHECK(count == 99 && memcmp(output, before, sizeof(output)) == 0,
          "capacity failure atomic");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0,
              output, 7, &count) && count == 7,
          "capacity seven accepted");
    CHECK(output[0].x_word == 11 && output[1].x_word == 12 &&
              output[6].x_word == 17,
          "P0 excluded in fixed order");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 1,
              output, 7, &count) && count == 7,
          "P1 capacity seven accepted");
    CHECK(output[0].x_word == 10 && output[1].x_word == 12 &&
              output[6].x_word == 17,
          "P1 excluded exactly once at capacity seven");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 0,
              output, 7, &count) && count == 7,
          "Steelie view accepted");
    CHECK(output[0].x_word == 10 && output[1].x_word == 11 &&
              output[2].x_word == 13,
          "B0 excluded exactly once");
    CHECK(native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 1,
              output, 7, &count) && count == 7,
          "B1 capacity seven accepted");
    CHECK(output[0].x_word == 10 && output[1].x_word == 11 &&
              output[2].x_word == 12 && output[3].x_word == 14 &&
              output[6].x_word == 17,
          "B1 excluded exactly once at capacity seven");

    memcpy(before, output, sizeof(output));
    count = 77;
    CHECK(!native_arcade_occupancy_dispatch_view(
              &snapshot, (NativeArcadeOccupancyMoverKind)2, 0,
              output, 7, &count),
          "bad mover kind refused");
    CHECK(count == 77 && memcmp(output, before, sizeof(output)) == 0,
          "bad kind atomic");
    CHECK(!native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 2,
              output, 7, &count),
          "bad player mover refused");
    CHECK(!native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE, 2,
              output, 7, &count),
          "bad Steelie mover refused");
    CHECK(!native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0,
              NULL, 7, &count),
          "NULL dense output refused");
    CHECK(!native_arcade_occupancy_dispatch_view(
              &snapshot, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0,
              output, 7, NULL),
          "NULL count refused");

    memset(&respawn, 0x5a, sizeof(respawn));
    memcpy(&respawn_before, &respawn, sizeof(respawn_before));
    CHECK(!native_arcade_occupancy_respawn_view(&snapshot, 2, &respawn),
          "bad self refused");
    CHECK(memcmp(&respawn, &respawn_before, sizeof(respawn)) == 0,
          "bad self atomic");
    CHECK(!native_arcade_occupancy_respawn_view(&snapshot, 0, NULL),
          "NULL respawn output refused");
}

static void test_respawn_self_and_boundaries(void)
{
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot snapshot;
    NativeArcadeRespawnOccupancy view;
    const int16_t x = 400;
    const int16_t y = 500;

    init_sources(players, &actors);
    set_flat_source(players, &actors, 0, 1, x, y);
    CHECK(native_arcade_occupancy_capture(players, 1, &actors, &snapshot),
          "self-only capture");
    CHECK(native_arcade_occupancy_respawn_view(&snapshot, 0, &view),
          "self-only view");
    CHECK(!native_arcade_respawn_occupied(
              &view, x, y, NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS),
          "current player skipped");

    set_flat_source(players, &actors, 1, 1, x, y);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot),
          "two-player capture");
    CHECK(native_arcade_occupancy_respawn_view(&snapshot, 0, &view),
          "P0 view");
    CHECK(native_arcade_respawn_occupied(
              &view, x, y, NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS),
          "other player counts");
    CHECK(native_arcade_occupancy_respawn_view(&snapshot, 1, &view),
          "P1 view");
    CHECK(native_arcade_respawn_occupied(
              &view, x, y, NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS),
          "seat-zero other counts");

    players[1].active = 0;
    set_flat_source(players, &actors, 4, 1, (int16_t)(x + 24), y);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot),
          "search boundary capture");
    CHECK(native_arcade_occupancy_respawn_view(&snapshot, 0, &view),
          "search boundary view");
    CHECK(!native_arcade_respawn_occupied(
              &view, x, y, NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS),
          "0x180 exact is free");
    set_flat_source(players, &actors, 4, 1, (int16_t)(x + 23), y);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot),
          "inside search capture");
    CHECK(native_arcade_occupancy_respawn_view(&snapshot, 0, &view),
          "inside search view");
    CHECK(native_arcade_respawn_occupied(
              &view, x, y, NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS),
          "under 0x180 occupied");
    set_flat_source(players, &actors, 4, 1, (int16_t)(x + 7), y);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot),
          "hold boundary capture");
    CHECK(native_arcade_occupancy_respawn_view(&snapshot, 0, &view),
          "hold boundary view");
    CHECK(!native_arcade_respawn_occupied(
              &view, x, y, NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS),
          "0x70 exact is free");
    set_flat_source(players, &actors, 4, 1, (int16_t)(x + 6), y);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &snapshot),
          "inside hold capture");
    CHECK(native_arcade_occupancy_respawn_view(&snapshot, 0, &view),
          "inside hold view");
    CHECK(native_arcade_respawn_occupied(
              &view, x, y, NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS),
          "under 0x70 occupied");
}

static void test_body_order_and_fresh_rescan(void)
{
    static const uint8_t table[] = {
        50, 50, 0, 0, 60, 60, 0, 0, 0xff, 0xff, 0xff, 0,
    };
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot before_p0;
    NativeArcadeOccupancySnapshot before_p1;
    NativeArcadeOccupancySnapshot hold_old;
    NativeArcadeOccupancySnapshot hold_fresh;
    NativeArcadeRespawnOccupancy old_view;
    NativeArcadeRespawnOccupancy fresh_view;
    NativeArcadeRespawnQuery query = {50, 50, 0};
    NativeArcadeRespawnQuery query_before = query;
    NativeArcadeRespawnTarget target;

    init_sources(players, &actors);
    /* Stream and Wand prepasses have completed before this capture. */
    set_flat_source(players, &actors, 0, 1, 100, 101);
    set_flat_source(players, &actors, 1, 1, 200, 201);
    set_flat_source(players, &actors, 2, 1, 300, 301);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &before_p0),
          "P0 body snapshot");
    /* P0 commits before P1's snapshot. Actors have not run yet. */
    set_flat_source(players, &actors, 0, 1, 110, 111);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &before_p1),
          "P1 body snapshot");
    CHECK(before_p0.players[0].word_x == 100 &&
              before_p1.players[0].word_x == 110 &&
              before_p0.steelies[0].word_x == 300 &&
              before_p1.steelies[0].word_x == 300,
          "P1 sees P0 commit and pre-actor position");
    set_flat_source(players, &actors, 0, 0, -1, -1);
    set_flat_source(players, &actors, 2, 0, -2, -2);
    CHECK(before_p0.players[0].word_x == 100 &&
              before_p1.players[0].word_x == 110 &&
              before_p1.steelies[0].word_x == 300,
          "snapshots are immutable values");

    init_sources(players, &actors);
    set_flat_source(players, &actors, 0, 1, 50 * 8 + 4, 50 * 8 + 4);
    set_flat_source(players, &actors, 1, 1, 50 * 8 + 4, 50 * 8 + 4);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &hold_old),
          "old hold snapshot");
    CHECK(native_arcade_occupancy_respawn_view(&hold_old, 0, &old_view),
          "old hold view");
    CHECK(native_arcade_respawn_occupied(
              &old_view, 50 * 8 + 4, 50 * 8 + 4,
              NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS),
          "old hold endpoint occupied");
    CHECK(native_arcade_respawn_select(table, sizeof(table), &query,
                                       &old_view, &target) &&
              target.record_index == 1,
          "old occupancy diverts selection");

    /* Other bodies continue during the hold; end-of-hold captures afresh. */
    set_flat_source(players, &actors, 1, 1, 80 * 8 + 4, 80 * 8 + 4);
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &hold_fresh),
          "fresh hold snapshot");
    CHECK(native_arcade_occupancy_respawn_view(&hold_fresh, 0, &fresh_view),
          "fresh hold view");
    CHECK(!native_arcade_respawn_occupied(
              &fresh_view, 50 * 8 + 4, 50 * 8 + 4,
              NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS),
          "fresh hold endpoint free");
    CHECK(native_arcade_respawn_select(table, sizeof(table), &query,
                                       &fresh_view, &target) &&
              target.record_index == 0,
          "fresh snapshot reuses saved query");
    CHECK(query.saved_cell_x == query_before.saved_cell_x &&
              query.saved_cell_y == query_before.saved_cell_y &&
              query.saved_layer == query_before.saved_layer,
          "saved quartet input unchanged");
    CHECK(native_arcade_respawn_occupied(
              &old_view, 50 * 8 + 4, 50 * 8 + 4,
              NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS),
          "old immutable view remains occupied");
}

static void test_hash_contract(void)
{
    NativeArcadeBody players[2];
    NativeArcadeActors actors;
    NativeArcadeOccupancySnapshot base;
    NativeArcadeOccupancySnapshot changed;
    uint32_t base_hash;
    size_t flat;

    init_sources(players, &actors);
    for (flat = 0; flat < 8; ++flat) {
        set_flat_source(players, &actors, flat,
                        (uint8_t)(flat + 1u),
                        (int16_t)(-300 + (int)flat * 17),
                        (int16_t)(700 - (int)flat * 19));
    }
    CHECK(native_arcade_occupancy_capture(players, 2, &actors, &base),
          "hash capture");
    base_hash = native_arcade_occupancy_hash(&base);
    /* Pins the documented kind/slot/presence/little-endian-word order. */
    CHECK(base_hash == UINT32_C(0x28ec4048),
          "hash golden is %08x", base_hash);

    for (flat = 0; flat < 8; ++flat) {
        NativeArcadeOccupancySlot *slot;
        changed = base;
        if (flat < 2) {
            slot = &changed.players[flat];
        } else if (flat < 4) {
            slot = &changed.steelies[flat - 2];
        } else {
            slot = &changed.slinkies[flat - 4];
        }
        slot->word_x = (int16_t)(slot->word_x + 1);
        CHECK(native_arcade_occupancy_hash(&changed) != base_hash,
              "hash includes slot %zu x", flat);
        changed = base;
        if (flat < 2) {
            slot = &changed.players[flat];
        } else if (flat < 4) {
            slot = &changed.steelies[flat - 2];
        } else {
            slot = &changed.slinkies[flat - 4];
        }
        slot->word_y = (int16_t)(slot->word_y - 1);
        CHECK(native_arcade_occupancy_hash(&changed) != base_hash,
              "hash includes slot %zu y", flat);
        changed = base;
        if (flat < 2) {
            slot = &changed.players[flat];
        } else if (flat < 4) {
            slot = &changed.steelies[flat - 2];
        } else {
            slot = &changed.slinkies[flat - 4];
        }
        slot->present = false;
        slot->word_x = 0;
        slot->word_y = 0;
        CHECK(native_arcade_occupancy_hash(&changed) != base_hash,
              "hash includes slot %zu presence", flat);
    }
    changed = base;
    changed.player_count = 1;
    changed.players[1].present = false;
    changed.players[1].word_x = 0;
    changed.players[1].word_y = 0;
    CHECK(native_arcade_occupancy_hash(&changed) != base_hash,
          "hash includes player count");
    changed = base;
    {
        NativeArcadeOccupancySlot temporary = changed.steelies[0];
        changed.steelies[0] = changed.steelies[1];
        changed.steelies[1] = temporary;
    }
    CHECK(native_arcade_occupancy_hash(&changed) != base_hash,
          "hash preserves slot identity");
    changed = base;
    changed.steelies[0].present = false;
    CHECK(!native_arcade_occupancy_valid(&changed) &&
              native_arcade_occupancy_hash(&changed) == 0,
          "noncanonical hash refused");
    CHECK(native_arcade_occupancy_hash(NULL) == 0, "NULL hash refused");
}

int main(void)
{
    test_capture_validation_and_normalization();
    test_high_words_and_raw_presence();
    test_irrelevant_fields_and_hash_normalization();
    test_all_presence_masks_and_adapters();
    test_capacity_and_failure_atomicity();
    test_respawn_self_and_boundaries();
    test_body_order_and_fresh_rescan();
    test_hash_contract();
    if (failures != 0) {
        fprintf(stderr, "%d occupancy check(s) failed\n", failures);
        return 1;
    }
    puts("native arcade occupancy tests passed");
    return 0;
}

#undef COUNT
