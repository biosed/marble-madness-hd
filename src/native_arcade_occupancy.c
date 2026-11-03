#include "native_arcade_occupancy.h"

#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum {
    OCCUPANCY_KIND_PLAYER = 0,
    OCCUPANCY_KIND_STEELIE = 1,
    OCCUPANCY_KIND_SLINKY = 2,
};

_Static_assert((int)NATIVE_ARCADE_OCCUPANCY_PLAYER_SLOTS ==
                   (int)NATIVE_ARCADE_RESPAWN_PLAYER_SLOTS,
               "player pool sizes differ");
_Static_assert((int)NATIVE_ARCADE_OCCUPANCY_STEELIE_SLOTS ==
                   (int)NATIVE_ARCADE_RESPAWN_STEELIE_SLOTS,
               "Steelie pool sizes differ");
_Static_assert((int)NATIVE_ARCADE_OCCUPANCY_SLINKY_SLOTS ==
                   (int)NATIVE_ARCADE_RESPAWN_SLINKY_SLOTS,
               "slinky pool sizes differ");
_Static_assert(NATIVE_ARCADE_OCCUPANCY_DISPATCH_CAPACITY == 7,
               "unexpected dispatcher occupancy capacity");

/* Explicit signed interpretation of the high word; no narrowing is assumed. */
static int16_t signed_high_word(int32_t value)
{
    uint16_t bits = (uint16_t)((uint32_t)value >> 16);
    return bits < UINT16_C(0x8000)
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static NativeArcadeOccupancySlot capture_slot(uint8_t active,
                                               int32_t x,
                                               int32_t y)
{
    NativeArcadeOccupancySlot slot = {false, 0, 0};
    if (active != 0) {
        slot.present = true;
        slot.word_x = signed_high_word(x);
        slot.word_y = signed_high_word(y);
    }
    return slot;
}

static bool slot_valid(const NativeArcadeOccupancySlot *slot)
{
    return slot->present || (slot->word_x == 0 && slot->word_y == 0);
}

bool native_arcade_occupancy_valid(
    const NativeArcadeOccupancySnapshot *snapshot)
{
    size_t slot;
    if (snapshot == NULL || snapshot->player_count < 1 ||
        snapshot->player_count > NATIVE_ARCADE_OCCUPANCY_PLAYER_SLOTS) {
        return false;
    }
    for (slot = 0; slot < COUNT(snapshot->players); ++slot) {
        if (!slot_valid(&snapshot->players[slot]) ||
            (slot >= snapshot->player_count &&
             snapshot->players[slot].present)) {
            return false;
        }
    }
    for (slot = 0; slot < COUNT(snapshot->steelies); ++slot) {
        if (!slot_valid(&snapshot->steelies[slot])) return false;
    }
    for (slot = 0; slot < COUNT(snapshot->slinkies); ++slot) {
        if (!slot_valid(&snapshot->slinkies[slot])) return false;
    }
    return true;
}

bool native_arcade_occupancy_capture(
    const NativeArcadeBody *players,
    size_t player_count,
    const NativeArcadeActors *actors,
    NativeArcadeOccupancySnapshot *output)
{
    NativeArcadeOccupancySnapshot captured;
    size_t slot;

    if (players == NULL || actors == NULL || output == NULL ||
        player_count < 1 ||
        player_count > NATIVE_ARCADE_OCCUPANCY_PLAYER_SLOTS) {
        return false;
    }
    for (slot = 0; slot < player_count; ++slot) {
        if (players[slot].index != slot) return false;
    }

    memset(&captured, 0, sizeof(captured));
    captured.player_count = (uint8_t)player_count;
    for (slot = 0; slot < player_count; ++slot) {
        captured.players[slot] = capture_slot(players[slot].active,
                                              players[slot].x,
                                              players[slot].y);
    }
    for (slot = 0; slot < COUNT(captured.steelies); ++slot) {
        const NativeArcadeBody *body = &actors->steelies[slot].body;
        captured.steelies[slot] = capture_slot(body->active, body->x, body->y);
    }
    for (slot = 0; slot < COUNT(captured.slinkies); ++slot) {
        const NativeArcadeSlinky *slinky = &actors->slinkies[slot];
        captured.slinkies[slot] = capture_slot(slinky->active,
                                              slinky->x,
                                              slinky->y);
    }
    *output = captured;
    return true;
}

static NativeArcadeRespawnBody respawn_body(
    const NativeArcadeOccupancySlot *slot)
{
    NativeArcadeRespawnBody body;
    body.present = slot->present;
    body.word_x = slot->word_x;
    body.word_y = slot->word_y;
    return body;
}

bool native_arcade_occupancy_respawn_view(
    const NativeArcadeOccupancySnapshot *snapshot,
    uint8_t self_index,
    NativeArcadeRespawnOccupancy *output)
{
    NativeArcadeRespawnOccupancy view;
    size_t slot;

    if (!native_arcade_occupancy_valid(snapshot) || output == NULL ||
        self_index >= snapshot->player_count) {
        return false;
    }
    memset(&view, 0, sizeof(view));
    view.player_count = snapshot->player_count;
    view.self_index = self_index;
    for (slot = 0; slot < COUNT(view.players); ++slot) {
        view.players[slot] = respawn_body(&snapshot->players[slot]);
    }
    for (slot = 0; slot < COUNT(view.steelies); ++slot) {
        view.steelies[slot] = respawn_body(&snapshot->steelies[slot]);
    }
    for (slot = 0; slot < COUNT(view.slinkies); ++slot) {
        view.slinkies[slot] = respawn_body(&snapshot->slinkies[slot]);
    }
    *output = view;
    return true;
}

static void append_dispatch(
    NativeArcadeDispatchOccupant output[NATIVE_ARCADE_OCCUPANCY_DISPATCH_CAPACITY],
    size_t *count,
    const NativeArcadeOccupancySlot *slot)
{
    if (!slot->present) return;
    output[*count].x_word = slot->word_x;
    output[*count].y_word = slot->word_y;
    ++*count;
}

bool native_arcade_occupancy_dispatch_view(
    const NativeArcadeOccupancySnapshot *snapshot,
    NativeArcadeOccupancyMoverKind mover_kind,
    uint8_t mover_slot,
    NativeArcadeDispatchOccupant *output,
    size_t output_capacity,
    size_t *output_count)
{
    NativeArcadeDispatchOccupant
        view[NATIVE_ARCADE_OCCUPANCY_DISPATCH_CAPACITY];
    size_t count = 0;
    size_t slot;

    if (!native_arcade_occupancy_valid(snapshot) || output == NULL ||
        output_count == NULL ||
        (mover_kind != NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER &&
         mover_kind != NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE) ||
        (mover_kind == NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER &&
         mover_slot >= snapshot->player_count) ||
        (mover_kind == NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE &&
         mover_slot >= NATIVE_ARCADE_OCCUPANCY_STEELIE_SLOTS)) {
        return false;
    }

    for (slot = 0; slot < snapshot->player_count; ++slot) {
        if (mover_kind == NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER &&
            slot == mover_slot) {
            continue;
        }
        append_dispatch(view, &count, &snapshot->players[slot]);
    }
    for (slot = 0; slot < COUNT(snapshot->steelies); ++slot) {
        if (mover_kind == NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE &&
            slot == mover_slot) {
            continue;
        }
        append_dispatch(view, &count, &snapshot->steelies[slot]);
    }
    for (slot = 0; slot < COUNT(snapshot->slinkies); ++slot) {
        append_dispatch(view, &count, &snapshot->slinkies[slot]);
    }

    if (count > output_capacity) return false;
    if (count != 0) memcpy(output, view, count * sizeof(view[0]));
    *output_count = count;
    return true;
}

static uint32_t hash_byte(uint32_t hash, uint8_t value)
{
    return (hash ^ value) * UINT32_C(0x01000193);
}

static uint32_t hash_word(uint32_t hash, int16_t value)
{
    uint16_t bits = (uint16_t)value;
    hash = hash_byte(hash, (uint8_t)(bits & UINT16_C(0xff)));
    return hash_byte(hash, (uint8_t)(bits >> 8));
}

static uint32_t hash_slot(uint32_t hash,
                          uint8_t kind,
                          uint8_t index,
                          const NativeArcadeOccupancySlot *slot)
{
    hash = hash_byte(hash, kind);
    hash = hash_byte(hash, index);
    hash = hash_byte(hash, slot->present ? UINT8_C(1) : UINT8_C(0));
    hash = hash_word(hash, slot->word_x);
    return hash_word(hash, slot->word_y);
}

uint32_t native_arcade_occupancy_hash(
    const NativeArcadeOccupancySnapshot *snapshot)
{
    uint32_t hash = UINT32_C(0x811c9dc5);
    size_t slot;
    if (!native_arcade_occupancy_valid(snapshot)) return 0;

    hash = hash_byte(hash, snapshot->player_count);
    for (slot = 0; slot < COUNT(snapshot->players); ++slot) {
        hash = hash_slot(hash, OCCUPANCY_KIND_PLAYER, (uint8_t)slot,
                         &snapshot->players[slot]);
    }
    for (slot = 0; slot < COUNT(snapshot->steelies); ++slot) {
        hash = hash_slot(hash, OCCUPANCY_KIND_STEELIE, (uint8_t)slot,
                         &snapshot->steelies[slot]);
    }
    for (slot = 0; slot < COUNT(snapshot->slinkies); ++slot) {
        hash = hash_slot(hash, OCCUPANCY_KIND_SLINKY, (uint8_t)slot,
                         &snapshot->slinkies[slot]);
    }
    return hash;
}

#undef COUNT
