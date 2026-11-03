#ifndef MARBLE_NATIVE_ARCADE_DISPATCH_H
#define MARBLE_NATIVE_ARCADE_DISPATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arcade_physics.h"
#include "native_arcade_actors.h"

/*
 * The object half of the arcade marble body: FUN_29CCE for the tube, flag and
 * zone objects of Practice and Beginner, the state 3 hold those teleports start,
 * and the decisions later stages take from their result.
 *
 * Pure and deterministic: all integer, no globals, no allocation, and no ROM file
 * at runtime, though its plane sets are decoded from the ROM. It knows nothing of
 * native_game, the renderer or audio. "Tube", "flag" and "zone" are inferred
 * labels, not arcade names.
 *
 * Body order, FUN_121B8, one body of a marble or Steelie. Each line sees what the
 * lines above it wrote:
 *
 *    1. Save the previous position ($400684..8C).
 *    2. If the floor is over 0x100000 above z: kill a player ($57 = 0x65) or
 *       remove a Steelie, and end the body (0x12250). Not in this module.
 *    3. Integrate x, y, z by the velocity.
 *    4. The diagonal confinement (0x122D2), in arcade_physics.
 *    5. FUN_1B5C2: terrain walls.
 *    6. FUN_29CCE: native_arcade_dispatch_body().
 *       A player killed by a plane ends the body here.
 *    7. If grid_dirty, FUN_1BAB2 again (0x12396). Otherwise the grid stays as the
 *       result gives it, and that is what steps 8 to 11 read, not the position.
 *    8. FUN_1BC88: native_arcade_marble_contact().
 *    9. Players only: FUN_14E92 native_arcade_slinky_contact(), then FUN_1365C layer.
 *   10. FUN_1CC62 floor, then FUN_160F6 support.
 *   11. A z change over 0x80000 either way, with surface_tag 0 and vz <= 0, goes
 *       airborne (0x12450). So the tag this module left can block it.
 *   12. native_arcade_dispatch_air_branch() on that support, floor and z: either
 *       landing, or the fall check, never both. The fall check for a Steelie is
 *       native_arcade_steelie_check_fall().
 *   13. If grounded, drag from native_arcade_dispatch_drag(), for Steelies too.
 *
 * Input for the next body comes from native_arcade_dispatch_input_enabled(), on
 * the tag this body left. A marble in state 3 runs none of this: its body is
 * native_arcade_dispatch_hold_body() and nothing else.
 *
 * Bar proxies (tags 0x1A..0x1F, Practice) are also handled by FUN_29CCE in the
 * ROM, with the same restore flags and sound 0x42. Here they pass through as
 * no-ops: native_course's proxy walls own the bounce, and nothing yet owns their
 * sound. No bar is near a flag, so the shared restore can't combine them.
 */

enum {
    /* The script slots at $400A9C. */
    NATIVE_ARCADE_DISPATCH_SLOTS = 25,
    /*
     * Worst case in one call: three sounds from a funnel in every slot, or a
     * kill of four events, plus the zone sound. Too small is a build error.
     */
    NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY = 80,
    /* Timer value while a tag holds: the ROM never counts this one down. */
    NATIVE_ARCADE_DISPATCH_TAG_TIMER_HOLD = 0xFF,
    /* Bodies from a teleport to its release. */
    NATIVE_ARCADE_DISPATCH_HOLD_BODIES = 18,
};

/* Object byte $1F, also the marble's surface_tag ($58) when one sets it. */
enum {
    NATIVE_ARCADE_DISPATCH_TAG_FLAG = 0x05,
    NATIVE_ARCADE_DISPATCH_TAG_ZONE = 0x10,
    NATIVE_ARCADE_DISPATCH_TAG_FUNNEL = 0x12,
    NATIVE_ARCADE_DISPATCH_TAG_THROAT_A = 0x13,
    NATIVE_ARCADE_DISPATCH_TAG_THROAT_B = 0x14,
    NATIVE_ARCADE_DISPATCH_TAG_FUNNEL_MOUTH = 0x15,
    NATIVE_ARCADE_DISPATCH_TAG_THROAT_MOUTH = 0x16,
};

/* Marble state ($1A) of the hidden hold after a teleport. */
enum {
    NATIVE_ARCADE_DISPATCH_STATE_HOLD = 3,
};

/* Sound commands, as the arcade sends them. */
enum {
    NATIVE_ARCADE_DISPATCH_SOUND_RESET_A = 0x3A,
    NATIVE_ARCADE_DISPATCH_SOUND_RESET_B = 0x3B,
    NATIVE_ARCADE_DISPATCH_SOUND_TELEPORT = 0x35,
    NATIVE_ARCADE_DISPATCH_SOUND_FLAG = 0x42,
    NATIVE_ARCADE_DISPATCH_SOUND_ZONE_ENTER = 0x43,
    NATIVE_ARCADE_DISPATCH_SOUND_ZONE_LEAVE = 0x44,
    NATIVE_ARCADE_DISPATCH_SOUND_KILL = 0x46,
};

/* Plane sets, the argument to FUN_1CD00. */
enum {
    NATIVE_ARCADE_DISPATCH_SHAPE_FUNNEL_RIM = 0,
    NATIVE_ARCADE_DISPATCH_SHAPE_FUNNEL_MOUTH = 1,
    NATIVE_ARCADE_DISPATCH_SHAPE_THROAT = 2,
    NATIVE_ARCADE_DISPATCH_SHAPE_THROAT_MOUTH = 3,
    NATIVE_ARCADE_DISPATCH_SHAPE_COUNT = 4,
};

/* One record of a set. Normal in 8.8; ranges and centre relative to the object. */
typedef struct NativeArcadeDispatchPlane {
    int16_t nx, ny, nz;
    int8_t x_min, x_max, y_min, y_max, z_min, z_max;
    int8_t cx, cy, cz;
} NativeArcadeDispatchPlane;

/* One script slot as FUN_29CCE reads it. Words are the high words of the longs. */
typedef struct NativeArcadeDispatchObject {
    int16_t x_word; /* +$0C */
    int16_t y_word; /* +$10 */
    int16_t z_word; /* +$14 */
    uint8_t active; /* +$18 */
    uint8_t tag;    /* +$1F */
} NativeArcadeDispatchObject;

/*
 * Another player, Steelie or slinky with $18 nonzero, for the exit test of
 * FUN_17CB8. A dying Steelie counts.
 */
typedef struct NativeArcadeDispatchOccupant {
    int16_t x_word;
    int16_t y_word;
} NativeArcadeDispatchOccupant;

/* What the body can touch. Objects are in slot order: the order matters. */
typedef struct NativeArcadeDispatchWorld {
    const NativeArcadeDispatchObject *objects;
    size_t object_count;
    /* Everyone but the mover. A Steelie mover is counted by the module itself. */
    const NativeArcadeDispatchOccupant *occupants;
    size_t occupant_count;
    /* Floor z after a teleport: FUN_1CC62(0) at the new position. */
    NativeArcadeGroundFn ground;
    void *ground_context;
} NativeArcadeDispatchWorld;

typedef enum NativeArcadeDispatchEventType {
    /* value: the raw sound command. */
    NATIVE_ARCADE_DISPATCH_EVENT_SOUND = 0,
    /*
     * FUN_15BD0(mover, award, remove). A Steelie reached a funnel or was killed
     * by a plane: pass it to native_arcade_steelie_remove().
     */
    NATIVE_ARCADE_DISPATCH_EVENT_STEELIE_REMOVE,
    /*
     * FUN_25BAE(player, 4): killed by a plane, counter_57 already 0x64. The
     * caller owns the respawn, including its velocity clear and sound 0x3D.
     */
    NATIVE_ARCADE_DISPATCH_EVENT_PLAYER_KILLED,
    /* FUN_285B0: value is the points to add, table the entry of 0x23CD4. */
    NATIVE_ARCADE_DISPATCH_EVENT_AWARD,
} NativeArcadeDispatchEventType;

typedef struct NativeArcadeDispatchEvent {
    uint8_t type;
    uint8_t table;
    int32_t value;
} NativeArcadeDispatchEvent;

typedef struct NativeArcadeDispatchResult {
    NativeArcadeDispatchEvent events[NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY];
    size_t event_count;
    /* Axis restored and its velocity negated, or set when a plane returned early. */
    bool restore_x; /* $400666 */
    bool restore_y; /* $400668 */
    /*
     * FUN_121B8 ends the body at 0x12380: the player was killed. A Steelie's body
     * goes on, as it does in the ROM.
     */
    bool end_body;
    /* FUN_1BAB2 is due again at 0x12396, because restore_x or restore_y is set. */
    bool grid_dirty;
    /* A teleport happened. */
    bool teleported;
    /* The hold released: clear $22 and $26 with it (0x255B6). */
    bool hold_released;
    /*
     * $400690..94 on return. FUN_29CCE leaves these alone except at a teleport,
     * which sets new x and y but keeps the old z. So after a plane restore, with
     * grid_dirty false, they are not the position's words, and the later stages
     * of the body read these, not the position.
     */
    int16_t grid_x;
    int16_t grid_y;
    int16_t grid_z;
} NativeArcadeDispatchResult;

/* A plane set, for tests and tools. NULL for a bad shape or count. */
const NativeArcadeDispatchPlane *native_arcade_dispatch_shape(unsigned shape, size_t *count);

/*
 * False for a NULL, an object count above the slots, a NULL ground, or a live
 * object whose tag has a ROM handler this module doesn't have. Those exist only
 * on other races, and treating one as a no-op would silently be wrong.
 */
bool native_arcade_dispatch_world_valid(const NativeArcadeDispatchWorld *world);

/*
 * FUN_29CCE. body is after integration and terrain walls, with previous_x, y, z
 * as the body started, and the grid equal to its position's high words. tag_timer
 * is its $59.
 *
 * Fails closed: on a bad argument, or a body already in state 3, whose tag this
 * would clear so that its hold never ended, it returns false and writes nothing.
 *
 * A Steelie through a throat is left in state 3, as in the ROM, where its next
 * think overwrites that. native_arcade_actors_valid() refuses that state, so
 * every actor call would fail closed. Not reachable from the two graphs on
 * Beginner, and no run has done it.
 *
 * The caller's job after a true return, in this order: act on the events, then
 * if end_body stop the body, then if grid_dirty recompute the grid, otherwise
 * use the result's grid for the rest of the body.
 */
bool native_arcade_dispatch_body(NativeArcadeBody *body,
                                 uint8_t *tag_timer,
                                 bool is_player,
                                 const NativeArcadeDispatchWorld *world,
                                 NativeArcadeDispatchResult *result);

/*
 * 0x2552C: one body of state 3, for a marble only: a Steelie's body has no such
 * branch. Position and velocity don't change. With no tag, as when a funnel
 * teleport starts at cell y 74 or 79, it never releases: the ROM does the same.
 *
 * False on a bad argument, or if the body isn't in state 3.
 */
bool native_arcade_dispatch_hold_body(NativeArcadeBody *body,
                                      uint8_t *tag_timer,
                                      NativeArcadeDispatchResult *result);

/*
 * 0x17F9E..0x17FF2: true when this tag and support let the next body read input.
 * False also selects 0x1808E: gravity if support isn't grounded, then the speed cap.
 */
bool native_arcade_dispatch_input_enabled(uint8_t support, uint8_t surface_tag);

/*
 * 0x1273A..0x127EA: true, with the mode, when this body applies FUN_25E7C. False
 * off the ground, or on a tag such as the zone's that has no drag at all.
 */
bool native_arcade_dispatch_drag(uint8_t support,
                                 uint8_t surface_tag,
                                 ArcadeDragMode *mode);

typedef enum NativeArcadeAirBranch {
    /* $36 isn't 2: 0x126F6. Grounded takes floor_z; edge keeps its z. */
    NATIVE_ARCADE_AIR_NONE = 0,
    /* 0x124A2: the floor has reached the body. Landing, not a fall check. */
    NATIVE_ARCADE_AIR_LAND,
    /* 0x1269E: still above the floor. The only way to the fall check. */
    NATIVE_ARCADE_AIR_FALL_CHECK,
} NativeArcadeAirBranch;

/*
 * 0x12490..0x1249E, after FUN_160F6 and the drop test, on that body's floor. For
 * a Steelie, FALL_CHECK is the precondition native_arcade_steelie_check_fall()
 * can't test itself, and LAND means native_arcade_steelie_landed() instead.
 */
NativeArcadeAirBranch native_arcade_dispatch_air_branch(uint8_t support,
                                                        int32_t floor_z,
                                                        int32_t z);

#endif
