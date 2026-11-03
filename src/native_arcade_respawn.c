#include "native_arcade_respawn.h"

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum {
    RECORD_CELL_X = 0,
    RECORD_CELL_Y = 1,
    RECORD_LAYER = 2,
    RECORD_RESERVED = 3,
    SENTINEL = 0xFF,
    SEARCH_LIMIT = 0x300,
};

/* tst.w, neg: 0x8000 stays 0x8000. */
static uint16_t absolute_word(uint16_t value)
{
    return (value & 0x8000u) != 0 ? (uint16_t)(0u - value) : value;
}

static uint16_t difference_times_16(int16_t a, int16_t b)
{
    uint16_t difference = (uint16_t)((uint16_t)a - (uint16_t)b);
    /* lsl.w #4: the top bits are lost. */
    return (uint16_t)(absolute_word(difference) << 4);
}

/* larger + (smaller >> 3) * 3, added as a long. */
static uint32_t octagon_distance(uint16_t a, uint16_t b)
{
    uint16_t larger = a > b ? a : b;
    uint16_t smaller = a > b ? b : a;
    return (uint32_t)larger + (uint32_t)(smaller >> 3) * 3u;
}

static int16_t cell_centre_word(uint8_t cell)
{
    return (int16_t)(((unsigned)cell << 3) + 4u);
}

static int32_t word_to_position(int16_t word)
{
    return (int32_t)((uint32_t)(uint16_t)word << 16);
}

static bool body_within(const NativeArcadeRespawnBody *body, int16_t word_x,
                        int16_t word_y, int16_t radius)
{
    uint16_t dx;
    uint16_t dy;
    if (!body->present) return false;
    dx = absolute_word((uint16_t)((uint16_t)body->word_x - (uint16_t)word_x));
    if ((dx >> 3) > 3u) return false;
    dy = absolute_word((uint16_t)((uint16_t)body->word_y - (uint16_t)word_y));
    if ((dy >> 3) > 3u) return false;
    /* ext.l, cmp.l, bls: an unsigned long compare of the sign-extended radius. */
    return (uint32_t)(int32_t)radius >
           octagon_distance((uint16_t)(dx << 4), (uint16_t)(dy << 4));
}

bool native_arcade_respawn_table_valid(const uint8_t *table, size_t byte_count)
{
    size_t records;
    size_t i;
    if (table == NULL || byte_count == 0 ||
        byte_count % NATIVE_ARCADE_RESPAWN_RECORD_BYTES != 0) {
        return false;
    }
    records = byte_count / NATIVE_ARCADE_RESPAWN_RECORD_BYTES - 1;
    if (records == 0 || records > NATIVE_ARCADE_RESPAWN_MAX_RECORDS) {
        return false;
    }
    for (i = 0; i < records; ++i) {
        const uint8_t *record = table + i * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
        if (record[RECORD_CELL_X] == SENTINEL ||
            record[RECORD_LAYER] >= 0x80u ||
            record[RECORD_RESERVED] != 0) {
            return false;
        }
    }
    table += records * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
    return table[RECORD_CELL_X] == SENTINEL &&
           table[RECORD_CELL_Y] == SENTINEL &&
           table[RECORD_LAYER] == SENTINEL && table[RECORD_RESERVED] == 0;
}

bool native_arcade_respawn_occupancy_valid(
    const NativeArcadeRespawnOccupancy *occupancy)
{
    return occupancy != NULL && occupancy->player_count >= 1 &&
           occupancy->player_count <= NATIVE_ARCADE_RESPAWN_PLAYER_SLOTS &&
           occupancy->self_index < occupancy->player_count;
}

bool native_arcade_respawn_occupied(const NativeArcadeRespawnOccupancy *occupancy,
                                    int16_t word_x, int16_t word_y,
                                    int16_t radius)
{
    size_t i;
    if (!native_arcade_respawn_occupancy_valid(occupancy)) return false;
    for (i = 0; i < occupancy->player_count; ++i) {
        if (i != occupancy->self_index &&
            body_within(&occupancy->players[i], word_x, word_y, radius)) {
            return true;
        }
    }
    for (i = 0; i < COUNT(occupancy->steelies); ++i) {
        if (body_within(&occupancy->steelies[i], word_x, word_y, radius)) {
            return true;
        }
    }
    for (i = 0; i < COUNT(occupancy->slinkies); ++i) {
        if (body_within(&occupancy->slinkies[i], word_x, word_y, radius)) {
            return true;
        }
    }
    return false;
}

static bool record_occupied(const NativeArcadeRespawnOccupancy *occupancy,
                            const uint8_t *record)
{
    return native_arcade_respawn_occupied(
        occupancy, cell_centre_word(record[RECORD_CELL_X]),
        cell_centre_word(record[RECORD_CELL_Y]),
        NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS);
}

static void set_target(NativeArcadeRespawnTarget *target,
                       NativeArcadeRespawnSource source, const uint8_t *table,
                       int index)
{
    const uint8_t *record = table + index * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
    target->source = source;
    target->record_index = index;
    target->word_x = cell_centre_word(record[RECORD_CELL_X]);
    target->word_y = cell_centre_word(record[RECORD_CELL_Y]);
    target->position_x = word_to_position(target->word_x);
    target->position_y = word_to_position(target->word_y);
    target->layer = record[RECORD_LAYER];
}

bool native_arcade_respawn_select(const uint8_t *table, size_t byte_count,
                                  const NativeArcadeRespawnQuery *query,
                                  const NativeArcadeRespawnOccupancy *occupancy,
                                  NativeArcadeRespawnTarget *target)
{
    /* The saved byte is sign-extended and the record's byte zero-extended. */
    uint16_t layer;
    uint16_t fallback_layer;
    uint32_t best = SEARCH_LIMIT;
    int chosen = -1;
    int records;
    int i;

    if (!native_arcade_respawn_table_valid(table, byte_count) || query == NULL ||
        !native_arcade_respawn_occupancy_valid(occupancy) || target == NULL) {
        return false;
    }
    records = (int)(byte_count / NATIVE_ARCADE_RESPAWN_RECORD_BYTES) - 1;
    /* Explicit 68000 byte-to-word sign extension; uint8_t -> int8_t is
     * implementation-defined for 0x80..0xFF in portable C11. */
    layer = (uint16_t)query->saved_layer;
    if ((layer & 0x80u) != 0u) layer |= 0xFF00u;

    for (i = 0; i < records; ++i) {
        const uint8_t *record = table + i * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
        uint32_t distance;
        if (record[RECORD_LAYER] != layer) continue;
        distance = octagon_distance(
            difference_times_16(query->saved_cell_x,
                                (int16_t)record[RECORD_CELL_X]),
            difference_times_16(query->saved_cell_y,
                                (int16_t)record[RECORD_CELL_Y]));
        if (record_occupied(occupancy, record)) continue;
        if (distance < best) {
            best = distance;
            chosen = i;
        }
    }
    if (chosen >= 0) {
        set_target(target, NATIVE_ARCADE_RESPAWN_NEAREST, table, chosen);
        return true;
    }

    /*
     * The ROM starts this walk on the sentinel, whose layer byte FF can't equal a
     * word that came from a sign-extended byte, so starting on the last record is
     * the same. Distance plays no part: the last unoccupied record of the layer wins.
     */
    fallback_layer = layer != 0 ? (uint16_t)(layer - 1u) : 0u;
    for (i = records - 1; i >= 0; --i) {
        const uint8_t *record = table + i * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
        if (!record_occupied(occupancy, record) &&
            record[RECORD_LAYER] == fallback_layer) {
            set_target(target, NATIVE_ARCADE_RESPAWN_FALLBACK, table, i);
            return true;
        }
    }

    target->source = NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE;
    target->record_index = -1;
    target->word_x = 0;
    target->word_y = 0;
    target->position_x = 0;
    target->position_y = 0;
    target->layer = SENTINEL;
    return true;
}
