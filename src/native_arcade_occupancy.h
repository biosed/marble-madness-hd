#ifndef MARBLE_NATIVE_ARCADE_OCCUPANCY_H
#define MARBLE_NATIVE_ARCADE_OCCUPANCY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native_arcade_actors.h"
#include "native_arcade_dispatch.h"
#include "native_arcade_respawn.h"

/*
 * Immutable positions read by the arcade occupancy scan FUN_17CB8 for one
 * marble body. This is a fixed-slot source snapshot, not either consumer's
 * view: respawn also needs the current player identity, while the dispatcher
 * wants a dense list with its mover removed.
 *
 * Presence is exactly the source object's raw $18 != 0. State, layer, support
 * and Z do not participate. An absent slot is canonical only when both words
 * are zero; capture normalizes coordinates retained by pools on despawn.
 *
 * Dormant. No production target links this module. The future authoritative
 * 30 Hz transaction owns capture timing; this module has no scheduler,
 * allocation, globals, ROM access, game, course, renderer or audio dependency.
 */
enum {
    NATIVE_ARCADE_OCCUPANCY_PLAYER_SLOTS = NATIVE_ARCADE_PLAYER_SLOTS,
    NATIVE_ARCADE_OCCUPANCY_STEELIE_SLOTS = NATIVE_ARCADE_STEELIE_SLOTS,
    NATIVE_ARCADE_OCCUPANCY_SLINKY_SLOTS = NATIVE_ARCADE_SLINKY_SLOTS,
    /* Everyone except a player or Steelie mover. */
    NATIVE_ARCADE_OCCUPANCY_DISPATCH_CAPACITY =
        NATIVE_ARCADE_PLAYER_SLOTS + NATIVE_ARCADE_STEELIE_SLOTS +
        NATIVE_ARCADE_SLINKY_SLOTS - 1,
};

typedef struct NativeArcadeOccupancySlot {
    bool present;
    int16_t word_x;
    int16_t word_y;
} NativeArcadeOccupancySlot;

typedef struct NativeArcadeOccupancySnapshot {
    uint8_t player_count;
    NativeArcadeOccupancySlot players[NATIVE_ARCADE_OCCUPANCY_PLAYER_SLOTS];
    NativeArcadeOccupancySlot steelies[NATIVE_ARCADE_OCCUPANCY_STEELIE_SLOTS];
    NativeArcadeOccupancySlot slinkies[NATIVE_ARCADE_OCCUPANCY_SLINKY_SLOTS];
} NativeArcadeOccupancySnapshot;

typedef enum NativeArcadeOccupancyMoverKind {
    NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER = 0,
    NATIVE_ARCADE_OCCUPANCY_MOVER_STEELIE = 1,
} NativeArcadeOccupancyMoverKind;

/* Canonical fixed-slot validation. */
bool native_arcade_occupancy_valid(
    const NativeArcadeOccupancySnapshot *snapshot);

/*
 * Capture player_count value bodies and both actor pools. Players must use
 * their array positions as identity. Actor table/state validity deliberately
 * is not consulted: FUN_17CB8 reads only raw active, X and Y, and every nonzero
 * active byte counts, including a dying Steelie and noncanonical nonzero bytes.
 * False leaves output untouched.
 */
bool native_arcade_occupancy_capture(
    const NativeArcadeBody *players,
    size_t player_count,
    const NativeArcadeActors *actors,
    NativeArcadeOccupancySnapshot *output);

/* Fixed-slot respawn view. False leaves output untouched. */
bool native_arcade_occupancy_respawn_view(
    const NativeArcadeOccupancySnapshot *snapshot,
    uint8_t self_index,
    NativeArcadeRespawnOccupancy *output);

/*
 * Dense dispatcher view in ROM scan order: P0, P1, B0, B1, S0..S3. The
 * identified mover is excluded. A player is omitted because the dispatcher
 * passes NULL as its counted mover; a Steelie is omitted because the dispatcher
 * counts its live body separately until an earlier handler removes it. Thus a
 * Steelie can neither disappear from nor occur twice in FUN_17CB8.
 *
 * Capacity is at most seven. On an invalid argument or insufficient capacity,
 * neither output nor output_count is changed.
 */
bool native_arcade_occupancy_dispatch_view(
    const NativeArcadeOccupancySnapshot *snapshot,
    NativeArcadeOccupancyMoverKind mover_kind,
    uint8_t mover_slot,
    NativeArcadeDispatchOccupant *output,
    size_t output_capacity,
    size_t *output_count);

/*
 * FNV-1a over semantic fields as explicit bytes: player count, then kind, slot,
 * presence and little-endian X/Y for P0/P1, B0/B1 and S0..S3. Returns zero for
 * a noncanonical snapshot. It hashes no pointers, padding or raw structs.
 */
uint32_t native_arcade_occupancy_hash(
    const NativeArcadeOccupancySnapshot *snapshot);

#endif
