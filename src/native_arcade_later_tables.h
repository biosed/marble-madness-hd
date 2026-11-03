#ifndef MARBLE_NATIVE_ARCADE_LATER_TABLES_H
#define MARBLE_NATIVE_ARCADE_LATER_TABLES_H

#include <stdbool.h>
#include <stdint.h>

#include "native_arcade_progress.h"
#include "native_arcade_respawn.h"

/*
 * Dormant ROM-free authority for the four later arcade races.  These values
 * are race indices, not NativeCourseId values.  This module deliberately does
 * not construct NativeArcadeRaceTables: later dispatcher, course, dynamic and
 * stream authority are separate unresolved owners.
 */
typedef enum NativeArcadeLaterRace {
    NATIVE_ARCADE_LATER_INTERMEDIATE = 2,
    NATIVE_ARCADE_LATER_AERIAL = 3,
    NATIVE_ARCADE_LATER_SILLY = 4,
    NATIVE_ARCADE_LATER_ULTIMATE = 5,
} NativeArcadeLaterRace;

extern const NativeArcadeRegionTable native_arcade_region_intermediate;
extern const NativeArcadeRegionTable native_arcade_region_aerial;
extern const NativeArcadeRegionTable native_arcade_region_silly;
extern const NativeArcadeRegionTable native_arcade_region_ultimate;

extern const NativeArcadeRespawnTable native_arcade_respawn_intermediate;
extern const NativeArcadeRespawnTable native_arcade_respawn_aerial;
extern const NativeArcadeRespawnTable native_arcade_respawn_silly;
extern const NativeArcadeRespawnTable native_arcade_respawn_ultimate;

const NativeArcadeRegionTable *native_arcade_later_region_table(uint8_t race);
const NativeArcadeRespawnTable *native_arcade_later_respawn_table(uint8_t race);

/*
 * Semantic canonicality is pointer-independent: an exact byte copy with the
 * same byte count and identity is accepted.  A future runtime binding must
 * additionally seal its exact descriptor and backing-storage ranges.
 */
bool native_arcade_later_region_is_canonical(
    uint8_t race, const NativeArcadeRegionTable *table);
bool native_arcade_later_respawn_is_canonical(
    uint8_t race, const NativeArcadeRespawnTable *table);

#endif
