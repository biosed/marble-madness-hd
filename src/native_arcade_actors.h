#ifndef MARBLE_NATIVE_ARCADE_ACTORS_H
#define MARBLE_NATIVE_ARCADE_ACTORS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct NativeArcadePlayerLifecycle;

/*
 * Integer model of the two arcade actor pools on Practice and Beginner.
 *
 * "Slinky" and "Steelie" are inferred labels. The ROM has no names: slinkies
 * are the 0x60-byte pool at $401302 (FUN_14966) and Steelies the 0x7C-byte pool
 * at $4009A4 (FUN_158F6). Whether a player would call the first a Muncher is
 * open. Evidence and audit status: work/objects/ROSTER.md.
 *
 * The module owns these records and their 30 Hz state logic, nothing more. It
 * reads no ROM at runtime and calls no game, course, render or audio code. One
 * call per arcade body, in the order documented on each function.
 *
 * Units are the arcade's. X/Y are Q19 cells, Z is 16.16 raw height, velocities
 * are per body. Field comments give the arcade object offset.
 *
 * `players` is always the array of the player_count players in the game ($400396,
 * inactive ones included), with each body's index equal to its array position.
 *
 * Every entry point checks its state first and fails closed: on an out-of-range
 * index or enum anywhere in the pools, a null pointer, a bad slot, or a player
 * whose index isn't its array position, it changes nothing, raises no event and
 * returns false. So the public structs may be written by a caller without opening
 * an out-of-bounds path; see native_arcade_actors_valid.
 *
 * Tube, flags and zone belong to the player dispatcher, the jump bonus to landing
 * and gate and hatch to native_course_dynamic. The Magic Wand needs its own
 * decision. None of them are here.
 */
enum {
    NATIVE_ARCADE_RACE_PRACTICE = 0,
    NATIVE_ARCADE_RACE_BEGINNER = 1,
    NATIVE_ARCADE_SLINKY_SLOTS = 4,
    NATIVE_ARCADE_STEELIE_SLOTS = 2,
    NATIVE_ARCADE_PLAYER_SLOTS = 2,
    NATIVE_ARCADE_ACTOR_EVENT_CAPACITY = 32,
};

/* Object byte $18 of a marble or Steelie. */
typedef enum NativeArcadeBodyActive {
    NATIVE_ARCADE_BODY_ABSENT = 0,
    NATIVE_ARCADE_BODY_LIVE = 1,
    /* Steelie playing its shatter animation; the slot frees when it ends. */
    NATIVE_ARCADE_BODY_DYING = 2,
    /*
     * ROM only, 0x25BC8: a crushed marble in state 6 is left with this value.
     * Only players reach it. Name unknown.
     */
    NATIVE_ARCADE_BODY_STATE_3 = 3,
} NativeArcadeBodyActive;

/* The marble states these actors read or write (object byte $1A). */
enum {
    NATIVE_ARCADE_MARBLE_NORMAL = 0,
    NATIVE_ARCADE_MARBLE_RECOVERING = 1,
    NATIVE_ARCADE_MARBLE_SHATTERING = 2,
    NATIVE_ARCADE_MARBLE_RESPAWNING = 4,
    NATIVE_ARCADE_MARBLE_STUNNED = 5,
    NATIVE_ARCADE_MARBLE_STATE_6 = 6, /* Name unknown; read at 0x25BC0. */
    NATIVE_ARCADE_MARBLE_SWALLOWED = 7,
    NATIVE_ARCADE_MARBLE_STATE_0B = 0x0B,
};

/* Object byte $36. */
enum {
    NATIVE_ARCADE_SUPPORT_GROUNDED = 0,
    NATIVE_ARCADE_SUPPORT_EDGE = 1,
    NATIVE_ARCADE_SUPPORT_AIRBORNE = 2,
};

typedef enum NativeArcadeSlinkyState {
    NATIVE_ARCADE_SLINKY_PATROL = 0,
    NATIVE_ARCADE_SLINKY_LUNGE = 1,
    NATIVE_ARCADE_SLINKY_PUSHED = 2,
    NATIVE_ARCADE_SLINKY_RETURN = 3,
    NATIVE_ARCADE_SLINKY_RECOIL = 4,
    NATIVE_ARCADE_SLINKY_SWALLOW = 5,
    NATIVE_ARCADE_SLINKY_MISS = 6,
} NativeArcadeSlinkyState;

typedef enum NativeArcadeSlinkyAnim {
    NATIVE_ARCADE_SLINKY_ANIM_IDLE = 0,
    NATIVE_ARCADE_SLINKY_ANIM_HOP_POS_X,
    NATIVE_ARCADE_SLINKY_ANIM_HOP_POS_Y,
    NATIVE_ARCADE_SLINKY_ANIM_HOP_NEG_Y,
    NATIVE_ARCADE_SLINKY_ANIM_HOP_NEG_X,
    NATIVE_ARCADE_SLINKY_ANIM_LUNGE,
    NATIVE_ARCADE_SLINKY_ANIM_PUSHED,
    NATIVE_ARCADE_SLINKY_ANIM_MISS,
    NATIVE_ARCADE_SLINKY_ANIM_RECOIL_POS_X,
    NATIVE_ARCADE_SLINKY_ANIM_RECOIL_POS_Y,
    NATIVE_ARCADE_SLINKY_ANIM_RECOIL_NEG_Y,
    NATIVE_ARCADE_SLINKY_ANIM_RECOIL_NEG_X,
    NATIVE_ARCADE_SLINKY_ANIM_SWALLOW,
    NATIVE_ARCADE_SLINKY_ANIM_COUNT,
} NativeArcadeSlinkyAnim;

/* Raw arcade Steelie states (object byte $1A). */
typedef enum NativeArcadeSteelieState {
    NATIVE_ARCADE_STEELIE_SHATTER = 0x02,
    NATIVE_ARCADE_STEELIE_PATROL = 0x20,
    NATIVE_ARCADE_STEELIE_CHASE = 0x21,
    NATIVE_ARCADE_STEELIE_SEEK = 0x22,
    NATIVE_ARCADE_STEELIE_RETURN = 0x23,
    NATIVE_ARCADE_STEELIE_STUNNED = 0x24,
} NativeArcadeSteelieState;

/*
 * The fields of an arcade marble that actors read or write. Players are owned
 * by the caller; each Steelie embeds one.
 */
typedef struct NativeArcadeBody {
    int32_t velocity_x;  /* +$00 */
    int32_t velocity_y;  /* +$04 */
    int32_t velocity_z;  /* +$08 */
    int32_t x;           /* +$0C */
    int32_t y;           /* +$10 */
    int32_t z;           /* +$14 */
    /* $400684/88/8C: the position saved when this body's physics began. */
    int32_t previous_x;
    int32_t previous_y;
    int32_t previous_z;
    int32_t last_ground_z; /* +$2A */
    uint8_t active;        /* +$18 */
    uint8_t index;         /* +$19 */
    uint8_t state;         /* +$1A */
    uint8_t layer;         /* +$1B */
    uint8_t support;       /* +$36 */
    int8_t counter_56;     /* +$56 */
    int8_t counter_57;     /* +$57 */
    /* +$58: 0x0A suppresses marble contact (FUN_1BC88). */
    uint8_t surface_tag;
} NativeArcadeBody;

typedef struct NativeArcadeSlinky {
    int32_t velocity_x;       /* +$00 */
    int32_t velocity_y;       /* +$04 */
    int32_t saved_velocity_x; /* +$1C */
    int32_t saved_velocity_y; /* +$20 */
    int32_t x;                /* +$0C */
    int32_t y;                /* +$10 */
    int32_t z;                /* +$14 */
    int16_t window_min;       /* +$52 */
    int16_t window_max;       /* +$54 */
    int16_t target;           /* +$56, player index; survives respawn */
    int16_t anim_cursor;      /* +$58 relative to +$5C */
    uint8_t anim;             /* +$5C as NativeArcadeSlinkyAnim */
    uint8_t active;           /* +$18 */
    uint8_t state;            /* +$1A */
    uint8_t layer;            /* +$1B */
    uint8_t anim_tick;        /* +$24 */
    uint8_t anim_rate;        /* +$25 */
    int8_t anim_direction;    /* +$26 */
    uint8_t lunge_tick;       /* +$27; survives respawn */
    uint8_t path;             /* table record behind +$4E */
    uint8_t waypoint;         /* +$4A as an index */
} NativeArcadeSlinky;

typedef struct NativeArcadeSteelie {
    NativeArcadeBody body;
    int32_t steer_speed;   /* +$68; survives respawn */
    int16_t timer;         /* +$6C */
    int16_t window_min;    /* +$76 */
    int16_t window_max;    /* +$78 */
    int16_t target;        /* +$7A; survives respawn */
    uint8_t graph;         /* table record behind +$72 */
    uint8_t node;          /* +$6E as an index */
    uint8_t shatter_tick;  /* +$5F */
    uint8_t shatter_frame; /* +$5A as an index */
} NativeArcadeSteelie;

typedef enum NativeArcadeActorEventType {
    /* value = raw sound command, as written to the sound CPU. */
    NATIVE_ARCADE_ACTOR_EVENT_SOUND = 0,
    /* FUN_285B0(marble, value): the caller adds the score and shows it. */
    NATIVE_ARCADE_ACTOR_EVENT_AWARD,
    /* FUN_25BAE(marble, 4): the caller places the marble and plays its cue. */
    NATIVE_ARCADE_ACTOR_EVENT_MARBLE_RESPAWN,
    /* value 0 = wobble (ROM $20FAA), 1 = reset wobble (ROM $20FB6). */
    NATIVE_ARCADE_ACTOR_EVENT_MARBLE_WOBBLE,
    /* A body entered the shatter animation (ROM $20FDE). */
    NATIVE_ARCADE_ACTOR_EVENT_MARBLE_SHATTER,
    NATIVE_ARCADE_ACTOR_EVENT_STEELIE_SHATTER,
    NATIVE_ARCADE_ACTOR_EVENT_SLINKY_SPAWN,
    NATIVE_ARCADE_ACTOR_EVENT_SLINKY_DESPAWN,
    NATIVE_ARCADE_ACTOR_EVENT_STEELIE_SPAWN,
    NATIVE_ARCADE_ACTOR_EVENT_STEELIE_DESPAWN,
} NativeArcadeActorEventType;

typedef struct NativeArcadeActorEvent {
    uint8_t type;
    /* Actor slot or marble index, by type. */
    uint8_t subject;
    uint8_t value;
} NativeArcadeActorEvent;

/* Events in the order the arcade raises them. */
typedef struct NativeArcadeActorEvents {
    NativeArcadeActorEvent items[NATIVE_ARCADE_ACTOR_EVENT_CAPACITY];
    size_t count;
    /* Set instead of writing past the end. A caller drains every body. */
    bool overflowed;
} NativeArcadeActorEvents;

/*
 * FUN_1CC62: ground height (full 16.16 long) at a position. Must be
 * deterministic; the actors compare results for strict equality.
 */
typedef int32_t (*NativeArcadeGroundFn)(void *context, int32_t x, int32_t y);

typedef struct NativeArcadeActors {
    NativeArcadeSlinky slinkies[NATIVE_ARCADE_SLINKY_SLOTS];
    NativeArcadeSteelie steelies[NATIVE_ARCADE_STEELIE_SLOTS];
    NativeArcadeGroundFn ground;
    void *ground_context;
    uint8_t race;
} NativeArcadeActors;

typedef struct NativeArcadeSlinkyBox {
    int8_t x;
    int8_t y;
    int8_t width;
    int8_t height;
} NativeArcadeSlinkyBox;

/*
 * False, leaving actors unusable, for a race this module has no tables for. Clears
 * every field, including those the arcade keeps across races and respawns: a new
 * race here starts from the power-on state, and only stream re-entry within a race
 * sees retained values.
 */
bool native_arcade_actors_init(NativeArcadeActors *actors,
                               unsigned race,
                               NativeArcadeGroundFn ground,
                               void *ground_context);

/*
 * True when every table index and enum in both pools is in range for its table:
 * path, waypoint, animation and cursor, graph and node, in all slots, plus active
 * and, in a live slot, state and animation step. Fields used only as bounded
 * numbers, such as target, need no check here.
 */
bool native_arcade_actors_valid(const NativeArcadeActors *actors);

/*
 * Stable transaction-boundary invariant for the player/Slinky swallow
 * relationship.  This is deliberately stronger than actors_valid(), whose
 * actor-only boundary cannot inspect players or Slinky targets.
 *
 * Practice permits no swallowed player.  On Beginner every live state-7
 * player has exactly one active state-5 owner and vice versa.  A state-2
 * player interrupted by a later player or Steelie may retain that same owner,
 * but only with the exact shatter body and lifecycle written by FUN_25BAE.
 * The owner must carry the canonical SWALLOW animation, direction and rate,
 * and no LUNGE may compete for either kind of owned target.  Stale targets
 * outside LUNGE/SWALLOW remain opaque, as in the arcade.  The short capture
 * and release micro-orders are intentionally invalid here: callers may create
 * them only inside an unpublished working transaction.
 */
bool native_arcade_swallow_coherence_valid(
    const NativeArcadeActors *actors,
    const NativeArcadeBody *players,
    const struct NativeArcadePlayerLifecycle *lifecycles,
    size_t player_count);

/* True when the compiled tables refer only to their own entries. */
bool native_arcade_actors_tables_valid(void);

/*
 * Domain-separated FNV-1a-64 over the immutable compiled tables for one race.
 * Every scalar is encoded explicitly; table pointers and C padding are never
 * part of the identity. Zero means the race is unsupported or tables invalid.
 */
uint64_t native_arcade_actors_table_identity(unsigned race);

/*
 * Deterministic FNV-1a over every owned field by name and slot order.  The
 * operational ground callback and context are deliberately excluded.
 */
uint32_t native_arcade_actors_state_hash(const NativeArcadeActors *actors);

/*
 * FUN_15A12 then FUN_14C46, for one change of the stream index
 * s = (scroll - origin) >> 4. Both bytes compare signed. Spawn needs new == a
 * window bound with old outside the window; despawn needs old == a bound with
 * new beyond it. Skipped bounds do nothing. False if the state was refused.
 */
bool native_arcade_actors_stream(NativeArcadeActors *actors,
                                 int8_t old_index,
                                 int8_t new_index,
                                 NativeArcadeActorEvents *events);

/*
 * FUN_1493C: every slinky body, after every player and Steelie body of this
 * tick. May kick or swallow a player. False if the state was refused.
 */
bool native_arcade_slinkies_body(NativeArcadeActors *actors,
                                 NativeArcadeBody *players,
                                 size_t player_count,
                                 NativeArcadeActorEvents *events);

/*
 * Checked FUN_14966 for one physical Slinky slot.  This is the event-time seam
 * required by synchronous state-5 completion: a caller may inspect the exact
 * actor/player state and consume MARBLE_RESPAWN before advancing the next
 * slot.  State, players and the supplied event accumulator publish together;
 * malformed input or event overflow leaves all three byte-for-byte unchanged.
 * Events remain optional, matching native_arcade_slinkies_body().
 */
bool native_arcade_slinky_body_slot(NativeArcadeActors *actors,
                                    size_t slot,
                                    NativeArcadeBody *players,
                                    size_t player_count,
                                    NativeArcadeActorEvents *events);

/*
 * FUN_14E92: a player's slinky contact, inside its physics after
 * native_arcade_marble_contact. The player's x/y/z are the attempted position
 * and previous_* the saved one. True when a slinky box was touched.
 *
 * The player comes without its array, so its position can't be checked: the
 * caller must pass the body at players[player->index]. An index outside the
 * player pool is refused: false, with no change and no event.
 */
bool native_arcade_slinky_contact(NativeArcadeActors *actors,
                                  NativeArcadeBody *player,
                                  NativeArcadeActorEvents *events);

/*
 * FUN_158F6 up to FUN_121B8, for one Steelie slot: timers, waypoint and target
 * choice, steering, speed cap. Call slots in order, after the players of this
 * tick. True means the caller must now run the shared marble physics on the
 * embedded body; false means this slot has no physics this body, or the state was
 * refused.
 */
bool native_arcade_steelie_think(NativeArcadeActors *actors,
                                 size_t slot,
                                 const NativeArcadeBody *players,
                                 size_t player_count,
                                 NativeArcadeActorEvents *events);

/*
 * FUN_1BC88: marble-against-marble contact for mover, a player or an embedded
 * Steelie body, inside its physics. True when another body was touched.
 */
bool native_arcade_marble_contact(NativeArcadeActors *actors,
                                  NativeArcadeBody *mover,
                                  NativeArcadeBody *players,
                                  size_t player_count,
                                  NativeArcadeActorEvents *events);

/*
 * FUN_15BD0: optionally free the slot; optionally +1000 to each live player. False
 * if the state was refused.
 */
bool native_arcade_steelie_remove(NativeArcadeActors *actors,
                                  size_t slot,
                                  bool award,
                                  bool remove,
                                  const NativeArcadeBody *players,
                                  size_t player_count,
                                  NativeArcadeActorEvents *events);

/*
 * The non-player path of $12690 in FUN_121B8. True, with the slot removed and
 * awarded, when an airborne Steelie is over 128 units below its last ground.
 * The ROM only gets here with z still above the ground (0x1249E), which this
 * module can't see, so the caller checks for a landing first.
 */
bool native_arcade_steelie_check_fall(NativeArcadeActors *actors,
                                      size_t slot,
                                      const NativeArcadeBody *players,
                                      size_t player_count,
                                      NativeArcadeActorEvents *events);

/*
 * FUN_25C74 for a Steelie landing with this severity. False for an empty slot or if
 * the state was refused.
 */
bool native_arcade_steelie_landed(NativeArcadeActors *actors,
                                  size_t slot,
                                  int16_t severity,
                                  const NativeArcadeBody *players,
                                  size_t player_count,
                                  NativeArcadeActorEvents *events);

/*
 * The current frame's collision box (FUN_14E92), in 1/8 cells from x/y. All zero if
 * the animation or cursor is out of range.
 */
NativeArcadeSlinkyBox native_arcade_slinky_box(const NativeArcadeSlinky *slinky);

#endif
