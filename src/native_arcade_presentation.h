#ifndef MARBLE_NATIVE_ARCADE_PRESENTATION_H
#define MARBLE_NATIVE_ARCADE_PRESENTATION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native_arcade_actors.h"

/*
 * Dormant, renderer-neutral publication boundary for the exact arcade pools.
 * It owns no art, mesh, material, orientation, sound, game state or scheduler.
 * NativeGame and RenderView do not consume it yet.
 *
 * Positions and velocities stay in the simulation's exact integer units:
 * player/Steelie X/Y and every Slinky X/Y are Q19 cells, while Z is signed
 * 16.16 raw arcade height.  A future renderer chooses the world conversion.
 *
 * The snapshot is a value copy.  It contains no callback, context, table or
 * owner pointer.  Its fixed order is P0, P1, B0, B1, S0..S3.  A timeline owns
 * the publication generation, per-slot incarnation counters, and the
 * previous/current values used for interpolation.
 */
enum {
    NATIVE_ARCADE_PRESENTATION_SCHEMA_MAJOR = 1,
    NATIVE_ARCADE_PRESENTATION_SCHEMA_MINOR = 1,
    NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT =
        NATIVE_ARCADE_PLAYER_SLOTS + NATIVE_ARCADE_STEELIE_SLOTS +
        NATIVE_ARCADE_SLINKY_SLOTS,
};

typedef enum NativeArcadePresentationKind {
    NATIVE_ARCADE_PRESENTATION_PLAYER = 0,
    NATIVE_ARCADE_PRESENTATION_STEELIE = 1,
    NATIVE_ARCADE_PRESENTATION_SLINKY = 2,
} NativeArcadePresentationKind;

typedef enum NativeArcadePresentationMode {
    NATIVE_ARCADE_PRESENTATION_ABSENT = 0,
    NATIVE_ARCADE_PRESENTATION_LIVE = 1,
    /* FUN_26506 draw-byte suppression, including the supported tube hold. */
    NATIVE_ARCADE_PRESENTATION_HIDDEN = 2,
    /* Slinky capture state 7: the player is explicitly not drawn. */
    NATIVE_ARCADE_PRESENTATION_SWALLOWED = 3,
    /* The entity remains present while a separate shatter effect is due. */
    NATIVE_ARCADE_PRESENTATION_SHATTER = 4,
} NativeArcadePresentationMode;

/* `$59` is transaction-owned and deliberately is not in NativeArcadeBody. */
typedef struct NativeArcadePresentationTimers {
    uint8_t players[NATIVE_ARCADE_PLAYER_SLOTS];
    uint8_t steelies[NATIVE_ARCADE_STEELIE_SLOTS];
} NativeArcadePresentationTimers;

/* Timeline-owned identity of one incarnation in one fixed physical slot. */
typedef struct NativeArcadePresentationRenderIdentity {
    uint8_t kind;
    uint8_t slot;
    /* Zero in capture candidates and absent publications. */
    uint64_t spawn_generation;
} NativeArcadePresentationRenderIdentity;

typedef struct NativeArcadePresentationEntity {
    NativeArcadePresentationRenderIdentity render_identity;
    uint8_t present;
    uint8_t visible;
    uint8_t mode;
    /* Player: slot. Steelie: graph record. Slinky: path record. */
    uint8_t source;
    uint8_t active;
    uint8_t state;
    uint8_t layer;
    uint8_t support;
    uint8_t surface_tag;
    uint8_t tag_timer;

    int32_t x;
    int32_t y;
    int32_t z;
    int32_t velocity_x;
    int32_t velocity_y;
    int32_t velocity_z;

    /* Slinky only; other kinds keep these fields canonical zero. */
    uint8_t animation;
    int16_t animation_frame;
    NativeArcadeSlinkyBox frame_box;

    /* Steelie shatter only; other modes/kinds keep these canonical zero. */
    uint8_t shatter_tick;
    uint8_t shatter_frame;
} NativeArcadePresentationEntity;

typedef struct NativeArcadePresentationSnapshot {
    uint64_t identity;
    /* Zero for a capture candidate; nonzero only after timeline publication. */
    uint64_t generation;
    uint16_t schema_major;
    uint16_t schema_minor;
    uint8_t race;
    uint8_t player_count;
    uint8_t reserved[2];
    NativeArcadePresentationEntity
        entities[NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT];
} NativeArcadePresentationSnapshot;

typedef struct NativeArcadePresentationTimeline {
    NativeArcadePresentationSnapshot previous;
    NativeArcadePresentationSnapshot current;
    /* Last allocated incarnation per fixed P0..S3 slot, retained if absent. */
    uint64_t spawn_counters[NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT];
    bool initialized;
} NativeArcadePresentationTimeline;

typedef struct NativeArcadePresentationPose {
    NativeArcadePresentationRenderIdentity render_identity;
    uint8_t present;
    uint8_t visible;
    uint8_t mode;
    uint8_t source;
    int32_t x;
    int32_t y;
    int32_t z;
} NativeArcadePresentationPose;

typedef struct NativeArcadePresentationPosePair {
    NativeArcadePresentationPose previous;
    NativeArcadePresentationPose current;
    /* False means previous is normalized to current: do not interpolate. */
    bool continuous;
} NativeArcadePresentationPosePair;

/*
 * Capture one post-transaction candidate. Its publication generation and all
 * entity spawn generations are canonical zero; the receiving timeline assigns
 * both identities. False leaves output untouched.
 */
bool native_arcade_presentation_capture(
    const NativeArcadeBody *players,
    size_t player_count,
    const NativeArcadeActors *actors,
    const NativeArcadePresentationTimers *timers,
    NativeArcadePresentationSnapshot *output);

uint64_t native_arcade_presentation_identity(
    const NativeArcadePresentationSnapshot *snapshot);
/* Accepts both canonical generation-zero candidates and publications. */
bool native_arcade_presentation_snapshot_valid(
    const NativeArcadePresentationSnapshot *snapshot);

void native_arcade_presentation_timeline_power_on(
    NativeArcadePresentationTimeline *timeline);

/*
 * Reset/level change: the timeline advances its publication generation,
 * allocates a fresh spawn generation for every present entity, and makes
 * previous/current the same publication. A first reset publishes generation 1.
 */
bool native_arcade_presentation_timeline_reset(
    NativeArcadePresentationTimeline *timeline,
    const NativeArcadePresentationSnapshot *snapshot);

/*
 * Ordinary same-race publication. The timeline advances its publication
 * generation and allocates on absent-to-live or direct source replacement;
 * player count must stay fixed. Any needed generation wrap fails atomically.
 * A level/player-count change uses reset.
 */
bool native_arcade_presentation_timeline_publish(
    NativeArcadePresentationTimeline *timeline,
    const NativeArcadePresentationSnapshot *snapshot);

/*
 * Returns a renderer-neutral interpolation pair. Only equal nonzero render
 * identities interpolate. Spawn, respawn/unhide, despawn and slot reuse snap.
 */
bool native_arcade_presentation_pose_pair(
    const NativeArcadePresentationTimeline *timeline,
    NativeArcadePresentationKind kind,
    uint8_t slot,
    NativeArcadePresentationPosePair *pair);

#endif
