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

/*
 * ROM-free audited bytes from logical image SHA-256
 * 847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684.
 * Practice: 59 records plus sentinel, SHA-256
 * db649631df6c25aac6910f77ac2d8c9927ef0455cc5f586d3e23dcd3fb3f26f8.
 * Beginner: 79 records plus sentinel, SHA-256
 * f94267e6d813727dc25868d2abc3f02afb0dea7803693125561dbf810054ad3c.
 */
static const uint8_t practice_respawn_bytes[] = {
    0x0A, 0x16, 0x00, 0x00, 0x16, 0x0A, 0x00, 0x00,
    0x0C, 0x1C, 0x00, 0x00, 0x1C, 0x0C, 0x00, 0x00,
    0x18, 0x23, 0x00, 0x00, 0x23, 0x18, 0x00, 0x00,
    0x1F, 0x24, 0x00, 0x00, 0x24, 0x1F, 0x00, 0x00,
    0x24, 0x26, 0x00, 0x00, 0x26, 0x24, 0x00, 0x00,
    0x25, 0x2B, 0x00, 0x00, 0x2B, 0x25, 0x00, 0x00,
    0x25, 0x2F, 0x00, 0x00, 0x27, 0x37, 0x06, 0x00,
    0x2A, 0x38, 0x06, 0x00, 0x2A, 0x3B, 0x06, 0x00,
    0x2F, 0x25, 0x00, 0x00, 0x2D, 0x36, 0x00, 0x00,
    0x2D, 0x38, 0x00, 0x00, 0x2F, 0x39, 0x00, 0x00,
    0x33, 0x25, 0x00, 0x00, 0x33, 0x36, 0x00, 0x00,
    0x33, 0x2E, 0x00, 0x00, 0x34, 0x37, 0x00, 0x00,
    0x38, 0x28, 0x07, 0x00, 0x38, 0x2C, 0x07, 0x00,
    0x38, 0x30, 0x07, 0x00, 0x3C, 0x30, 0x07, 0x00,
    0x2C, 0x3D, 0x01, 0x00, 0x30, 0x3D, 0x01, 0x00,
    0x3F, 0x30, 0x07, 0x00, 0x3B, 0x38, 0x00, 0x00,
    0x3C, 0x39, 0x00, 0x00, 0x3D, 0x40, 0x05, 0x00,
    0x3E, 0x41, 0x05, 0x00, 0x35, 0x3D, 0x01, 0x00,
    0x35, 0x41, 0x01, 0x00, 0x36, 0x44, 0x01, 0x00,
    0x38, 0x47, 0x02, 0x00, 0x3E, 0x47, 0x02, 0x00,
    0x3E, 0x4B, 0x02, 0x00, 0x41, 0x48, 0x04, 0x00,
    0x44, 0x47, 0x04, 0x00, 0x42, 0x32, 0x03, 0x00,
    0x42, 0x36, 0x03, 0x00, 0x42, 0x39, 0x03, 0x00,
    0x45, 0x39, 0x03, 0x00, 0x48, 0x3B, 0x03, 0x00,
    0x4B, 0x3D, 0x03, 0x00, 0x4C, 0x3C, 0x03, 0x00,
    0x4C, 0x3E, 0x03, 0x00, 0x49, 0x39, 0x03, 0x00,
    0x49, 0x3D, 0x03, 0x00, 0x46, 0x48, 0x04, 0x00,
    0x48, 0x47, 0x04, 0x00, 0x49, 0x48, 0x04, 0x00,
    0x4B, 0x47, 0x04, 0x00, 0x4C, 0x48, 0x04, 0x00,
    0x4C, 0x45, 0x04, 0x00, 0xFF, 0xFF, 0xFF, 0x00,
};

static const uint8_t beginner_respawn_bytes[] = {
    0x0E, 0x0B, 0x00, 0x00, 0x12, 0x0B, 0x00, 0x00,
    0x16, 0x0B, 0x00, 0x00, 0x1A, 0x0B, 0x00, 0x00,
    0x0E, 0x0E, 0x00, 0x00, 0x13, 0x24, 0x01, 0x00,
    0x16, 0x24, 0x01, 0x00, 0x1A, 0x21, 0x01, 0x00,
    0x1E, 0x21, 0x01, 0x00, 0x22, 0x21, 0x01, 0x00,
    0x22, 0x22, 0x02, 0x00, 0x24, 0x24, 0x02, 0x00,
    0x22, 0x2F, 0x02, 0x00, 0x22, 0x33, 0x02, 0x00,
    0x2F, 0x22, 0x02, 0x00, 0x32, 0x22, 0x02, 0x00,
    0x37, 0x2F, 0x03, 0x00, 0x2F, 0x37, 0x03, 0x00,
    0x33, 0x37, 0x03, 0x00, 0x37, 0x37, 0x03, 0x00,
    0x3C, 0x32, 0x04, 0x00, 0x39, 0x37, 0x04, 0x00,
    0x3D, 0x37, 0x04, 0x00, 0x40, 0x37, 0x04, 0x00,
    0x40, 0x34, 0x04, 0x00, 0x31, 0x3E, 0x07, 0x00,
    0x35, 0x3E, 0x07, 0x00, 0x39, 0x3E, 0x07, 0x00,
    0x3B, 0x3E, 0x07, 0x00, 0x40, 0x3E, 0x06, 0x00,
    0x40, 0x40, 0x06, 0x00, 0x40, 0x48, 0x06, 0x00,
    0x3F, 0x4A, 0x06, 0x00, 0x41, 0x47, 0x06, 0x00,
    0x42, 0x36, 0x06, 0x00, 0x43, 0x3D, 0x06, 0x00,
    0x43, 0x45, 0x06, 0x00, 0x43, 0x47, 0x06, 0x00,
    0x44, 0x47, 0x06, 0x00, 0x46, 0x36, 0x06, 0x00,
    0x46, 0x39, 0x06, 0x00, 0x49, 0x43, 0x06, 0x00,
    0x4A, 0x3E, 0x06, 0x00, 0x4C, 0x40, 0x06, 0x00,
    0x46, 0x47, 0x06, 0x00, 0x49, 0x47, 0x06, 0x00,
    0x4E, 0x42, 0x06, 0x00, 0x4C, 0x47, 0x0A, 0x00,
    0x4E, 0x45, 0x0A, 0x00, 0x51, 0x47, 0x0A, 0x00,
    0x53, 0x45, 0x0A, 0x00, 0x55, 0x47, 0x0A, 0x00,
    0x55, 0x4D, 0x0A, 0x00, 0x57, 0x4A, 0x0A, 0x00,
    0x57, 0x50, 0x0A, 0x00, 0x44, 0x4B, 0x08, 0x00,
    0x44, 0x4E, 0x08, 0x00, 0x49, 0x4E, 0x08, 0x00,
    0x49, 0x50, 0x08, 0x00, 0x4E, 0x4B, 0x09, 0x00,
    0x4E, 0x4D, 0x09, 0x00, 0x4F, 0x51, 0x09, 0x00,
    0x51, 0x51, 0x09, 0x00, 0x4F, 0x54, 0x0B, 0x00,
    0x51, 0x54, 0x0B, 0x00, 0x55, 0x54, 0x0B, 0x00,
    0x4E, 0x5F, 0x0B, 0x00, 0x50, 0x5F, 0x0B, 0x00,
    0x56, 0x5F, 0x0B, 0x00, 0x59, 0x5F, 0x0B, 0x00,
    0x59, 0x6A, 0x0B, 0x00, 0x6E, 0x5F, 0x0C, 0x00,
    0x6D, 0x63, 0x0C, 0x00, 0x6D, 0x66, 0x0C, 0x00,
    0x6E, 0x6A, 0x0C, 0x00, 0x71, 0x62, 0x0C, 0x00,
    0x71, 0x62, 0x0C, 0x00, 0x71, 0x66, 0x0C, 0x00,
    0x71, 0x6A, 0x0C, 0x00, 0xFF, 0xFF, 0xFF, 0x00,
};

const NativeArcadeRespawnTable native_arcade_respawn_practice = {
    practice_respawn_bytes,
    (uint32_t)sizeof(practice_respawn_bytes),
    UINT64_C(0xb6dacde9f0976ec1),
};

const NativeArcadeRespawnTable native_arcade_respawn_beginner = {
    beginner_respawn_bytes,
    (uint32_t)sizeof(beginner_respawn_bytes),
    UINT64_C(0x4d5ba4b21fc36d47),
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

uint64_t native_arcade_respawn_table_identity(const uint8_t *table,
                                              size_t byte_count)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    if (table == NULL || byte_count == 0) return 0;
    for (i = 0; i < byte_count; ++i) {
        hash = (hash ^ table[i]) * UINT64_C(1099511628211);
    }
    return hash;
}

bool native_arcade_respawn_descriptor_valid(
    const NativeArcadeRespawnTable *table)
{
    return table != NULL && table->identity != 0 &&
           native_arcade_respawn_table_valid(table->bytes,
                                             table->byte_count) &&
           native_arcade_respawn_table_identity(table->bytes,
                                                table->byte_count) ==
               table->identity;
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
