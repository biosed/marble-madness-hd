#include "native_arcade_progress.h"

#include <limits.h>

enum {
    REGION_FIRST = 0,
    REGION_SECOND = 1,
    REGION_END = 2,
    REGION_LOW_LAYER = 3,
    REGION_HIGH_LAYER = 4,
    REGION_RESERVED = 5,
    REGION_SENTINEL = 0xFF,
};

/*
 * ROM-free, audited bytes from logical image SHA-256
 * 847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684.
 * Practice: 0x239B8, 10 records plus canonical sentinel, SHA-256
 * 64f63fb962a41b7c402d3342ac4204f87333997a922432c2b4029ae83647deb9.
 * Beginner: 0x239FA, 16 records plus canonical sentinel, SHA-256
 * 837b5f657f4760d949645c95cf8749df62fe1bae6a3a909c265310ed6832e460.
 */
static const uint8_t practice_region_bytes[] = {
    0xD5, 0x3C, 0x36, 0x00, 0x01, 0x00,
    0xD8, 0x3C, 0x2A, 0x06, 0x01, 0x00,
    0xC6, 0x3C, 0x3F, 0x00, 0x05, 0x00,
    0xCE, 0x46, 0x3F, 0x01, 0x02, 0x00,
    0x41, 0xCD, 0x3A, 0x00, 0x03, 0x00,
    0x41, 0xD1, 0x32, 0x07, 0x03, 0x00,
    0xB8, 0x3F, 0x4F, 0x03, 0xFF, 0x00,
    0x3F, 0xBA, 0x49, 0x02, 0x04, 0x00,
    0xB8, 0x44, 0x4F, 0xFF, 0x04, 0x00,
    0x47, 0xC0, 0x43, 0x05, 0xFF, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
};

static const uint8_t beginner_region_bytes[] = {
    0xF1, 0x19, 0x12, 0x00, 0x01, 0x00,
    0xE7, 0x19, 0x1C, 0x00, 0x01, 0x00,
    0x1E, 0xDE, 0x25, 0x01, 0x02, 0x00,
    0xDB, 0x25, 0x36, 0x02, 0x03, 0x00,
    0x25, 0xDA, 0x38, 0x02, 0x03, 0x00,
    0x38, 0xCF, 0x38, 0x03, 0x04, 0x00,
    0xC4, 0x37, 0x40, 0x04, 0x05, 0x00,
    0xC3, 0x3B, 0x40, 0x05, 0x06, 0x00,
    0x3D, 0xC5, 0x51, 0x07, 0x06, 0x00,
    0x44, 0xB6, 0x4F, 0x06, 0x08, 0x00,
    0xB5, 0x44, 0x4F, 0x06, 0x0A, 0x00,
    0x4C, 0xB6, 0x51, 0x08, 0x09, 0x00,
    0xB2, 0x53, 0x52, 0x09, 0x0B, 0x00,
    0xAC, 0x53, 0x58, 0x0A, 0x0B, 0x00,
    0x6B, 0xA2, 0x6B, 0x0B, 0x0C, 0x00,
    0x92, 0x6C, 0x71, 0x0C, 0xFF, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
};

const NativeArcadeRegionTable native_arcade_region_practice = {
    practice_region_bytes,
    sizeof(practice_region_bytes),
    UINT64_C(0x38eea72d3ce4162e),
};

const NativeArcadeRegionTable native_arcade_region_beginner = {
    beginner_region_bytes,
    sizeof(beginner_region_bytes),
    UINT64_C(0x96309fa1517ebed9),
};

static int signed_byte(uint8_t value)
{
    return value < 0x80u ? (int)value : (int)value - 0x100;
}

static int absolute_signed_byte(uint8_t value)
{
    int decoded = signed_byte(value);
    return decoded < 0 ? -decoded : decoded;
}

static bool is_canonical_sentinel(const uint8_t *record)
{
    return record[REGION_FIRST] == REGION_SENTINEL &&
           record[REGION_SECOND] == REGION_SENTINEL &&
           record[REGION_END] == REGION_SENTINEL &&
           record[REGION_LOW_LAYER] == REGION_SENTINEL &&
           record[REGION_HIGH_LAYER] == REGION_SENTINEL &&
           record[REGION_RESERVED] == 0;
}

static bool region_record_valid(const uint8_t *record)
{
    int first = signed_byte(record[REGION_FIRST]);
    int second = signed_byte(record[REGION_SECOND]);
    int end = signed_byte(record[REGION_END]);
    int start;

    if (record[REGION_RESERVED] != 0 ||
        (record[REGION_LOW_LAYER] == REGION_SENTINEL &&
         record[REGION_HIGH_LAYER] == REGION_SENTINEL) ||
        first == INT8_MIN || second == INT8_MIN || end < 0) {
        return false;
    }
    if (first < 0) {
        /* Horizontal line: -x_start, y, x_end. */
        if (second < 0) return false;
        start = -first;
    } else {
        /* Vertical line: x, -y_start, y_end. */
        if (second >= 0) return false;
        start = -second;
    }
    return start <= end;
}

void native_arcade_progress_power_on(NativeArcadeProgress *progress)
{
    if (progress == NULL) return;
    *progress = (NativeArcadeProgress){0};
}

void native_arcade_progress_setup(NativeArcadeProgress *progress)
{
    if (progress == NULL) return;
    progress->live_layer = 0;
}

void native_arcade_progress_place(NativeArcadeProgress *progress,
                                  uint8_t layer)
{
    if (progress == NULL) return;
    progress->live_layer = layer;
}

static bool safe_player_state(uint8_t state)
{
    return state == 0 || state == 1 || state == 5 || state == 7;
}

/* Portable floor(value / 2^19), equal to the 68010 arithmetic shift. */
static int16_t q19_cell(int32_t value)
{
    const int32_t divisor = INT32_C(1) << 19;
    int32_t cell = value / divisor;
    if (value < 0 && value % divisor != 0) --cell;
    return (int16_t)cell;
}

bool native_arcade_progress_save_if_safe(NativeArcadeProgress *progress,
                                         uint8_t player_state,
                                         uint8_t support,
                                         int32_t x_q19,
                                         int32_t y_q19,
                                         int32_t z_q16)
{
    if (progress == NULL || support != 0 ||
        !safe_player_state(player_state)) {
        return false;
    }
    progress->saved_cell_x = q19_cell(x_q19);
    progress->saved_cell_y = q19_cell(y_q19);
    progress->saved_z_q16 = z_q16;
    progress->saved_layer = progress->live_layer;
    return true;
}

bool native_arcade_region_table_valid(const uint8_t *bytes,
                                      size_t byte_count)
{
    size_t record_count;
    size_t i;
    if (bytes == NULL || byte_count == 0 ||
        byte_count % NATIVE_ARCADE_REGION_RECORD_BYTES != 0) {
        return false;
    }
    record_count = byte_count / NATIVE_ARCADE_REGION_RECORD_BYTES - 1;
    if (record_count == 0 || record_count > NATIVE_ARCADE_REGION_MAX_RECORDS) {
        return false;
    }
    for (i = 0; i < record_count; ++i) {
        if (!region_record_valid(
                bytes + i * NATIVE_ARCADE_REGION_RECORD_BYTES)) {
            return false;
        }
    }
    return is_canonical_sentinel(
        bytes + record_count * NATIVE_ARCADE_REGION_RECORD_BYTES);
}

uint64_t native_arcade_region_table_identity(const uint8_t *bytes,
                                             size_t byte_count)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    if (bytes == NULL) return 0;
    for (i = 0; i < byte_count; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

bool native_arcade_region_descriptor_valid(
    const NativeArcadeRegionTable *table)
{
    return table != NULL &&
           native_arcade_region_table_valid(table->bytes, table->byte_count) &&
           table->identity != 0 &&
           native_arcade_region_table_identity(table->bytes,
                                               table->byte_count) ==
               table->identity;
}

typedef struct DecodedRegionLine {
    bool horizontal;
    int16_t coordinate;
    int16_t tangent_min;
    int16_t tangent_max;
    uint8_t low_layer;
    uint8_t high_layer;
} DecodedRegionLine;

static DecodedRegionLine decode_region_line(const uint8_t *record)
{
    DecodedRegionLine line;
    int first = signed_byte(record[REGION_FIRST]);
    line.horizontal = first < 0;
    line.coordinate = (int16_t)(line.horizontal
                                    ? absolute_signed_byte(record[REGION_SECOND])
                                    : first);
    line.tangent_min = (int16_t)(line.horizontal
                                     ? -first
                                     : absolute_signed_byte(record[REGION_SECOND]));
    line.tangent_max = (int16_t)signed_byte(record[REGION_END]);
    line.low_layer = record[REGION_LOW_LAYER];
    line.high_layer = record[REGION_HIGH_LAYER];
    return line;
}

static bool cell_on_line(const DecodedRegionLine *line,
                         int16_t x, int16_t y)
{
    int16_t across = line->horizontal ? y : x;
    int16_t tangent = line->horizontal ? x : y;
    return across == line->coordinate && tangent >= line->tangent_min &&
           tangent <= line->tangent_max;
}

bool native_arcade_region_departure(
    const NativeArcadeRegionTable *table,
    uint8_t live_layer,
    int16_t body_start_cell_x,
    int16_t body_start_cell_y,
    int16_t current_cell_x,
    int16_t current_cell_y,
    NativeArcadeRegionResult *result)
{
    NativeArcadeRegionResult next;
    size_t record_count;
    size_t i;
    if (result == NULL || !native_arcade_region_descriptor_valid(table)) {
        return false;
    }

    next.event = NATIVE_ARCADE_REGION_EVENT_NONE;
    next.record_index = -1;
    next.old_layer = live_layer;
    next.new_layer = live_layer;
    record_count = table->byte_count / NATIVE_ARCADE_REGION_RECORD_BYTES - 1;

    if (body_start_cell_x == current_cell_x &&
        body_start_cell_y == current_cell_y) {
        *result = next;
        return true;
    }

    for (i = 0; i < record_count; ++i) {
        const uint8_t *record =
            table->bytes + i * NATIVE_ARCADE_REGION_RECORD_BYTES;
        DecodedRegionLine line = decode_region_line(record);
        int16_t current_across;
        if (!cell_on_line(&line, body_start_cell_x, body_start_cell_y) ||
            cell_on_line(&line, current_cell_x, current_cell_y)) {
            continue;
        }
        current_across = line.horizontal ? current_cell_y : current_cell_x;
        next.record_index = (int)i;
        next.new_layer = current_across <= line.coordinate
                             ? line.low_layer
                             : line.high_layer;
        if (next.new_layer == NATIVE_ARCADE_REGION_FINISH_LAYER) {
            next.event = NATIVE_ARCADE_REGION_EVENT_FINISH;
        } else if (next.new_layer != next.old_layer) {
            next.event = NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED;
        }
        *result = next;
        return true;
    }

    *result = next;
    return true;
}
