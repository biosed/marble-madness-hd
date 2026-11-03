#include "native_arcade_dispatch.h"

#include <string.h>

/*
 * The plane sets at 0x24B5E..0x24BEE, through the table at 0x24C5E. In the ROM a
 * set's last record has 0x1000 added to nx; here each set has a count.
 */
static const NativeArcadeDispatchPlane shape_funnel_rim[] = {
    {256, 0, 0, -8, 8, -4, 36, -16, 32, 0, 0, 0},
};
static const NativeArcadeDispatchPlane shape_funnel_mouth[] = {
    {-256, 0, 0, 24, 40, 0, 32, -16, 2, 32, 16, 0},
    {-114, 229, 0, -8, 36, -8, 24, -16, 2, 0, 0, 0},
    {-62, -248, 0, -4, 36, 16, 40, -16, 2, 0, 32, 0},
};
static const NativeArcadeDispatchPlane shape_throat[] = {
    {-256, 0, 0, 16, 32, 0, 19, -16, 2, 24, 0, 0},
    {256, 0, 0, -8, 8, 0, 19, -16, 2, 0, 0, 0},
};
static const NativeArcadeDispatchPlane shape_throat_mouth[] = {
    {-253, -42, 0, 8, 32, -4, 32, -16, 2, 24, 0, 0},
    {256, 0, 0, -8, 8, -4, 32, -16, 2, 0, 0, 0},
    {0, -256, 0, 0, 16, 24, 40, -16, 2, 0, 32, 0},
};

static const struct {
    const NativeArcadeDispatchPlane *planes;
    size_t count;
} dispatch_shapes[NATIVE_ARCADE_DISPATCH_SHAPE_COUNT] = {
    [NATIVE_ARCADE_DISPATCH_SHAPE_FUNNEL_RIM] = {shape_funnel_rim, 1},
    [NATIVE_ARCADE_DISPATCH_SHAPE_FUNNEL_MOUTH] = {shape_funnel_mouth, 3},
    [NATIVE_ARCADE_DISPATCH_SHAPE_THROAT] = {shape_throat, 2},
    [NATIVE_ARCADE_DISPATCH_SHAPE_THROAT_MOUTH] = {shape_throat_mouth, 3},
};

enum {
    /* Teleport targets, in position words: 8 per cell. */
    FUNNEL_EXIT_X_WORD = 0x20C,
    FUNNEL_EXIT_ALT_X_WORD = 0x204,
    FUNNEL_EXIT_Y_WORD = 0x264,
    THROAT_EXIT_X_WORD = 0x29C,
    THROAT_EXIT_Y_WORD = 0x2E4,
    THROAT_EXIT_ALT_Y_WORD = 0x2DC,
    EXIT_SPEED = 0x40000,

    FUNNEL_MIN_Z_WORD = 0x3F40,
    FUNNEL_RIM_Z_WORD = 0x3F78,
    FUNNEL_FREEZE_Z_WORD = 0x3F60,

    FLAG_METRIC = 0x38,
    OCCUPIED_METRIC = 0x70,
    PLANE_HALF_THICKNESS = 0x400,
    PLANE_KILL_DROP = 0x100000,

    AWARD_FUNNEL_TABLE = 9,
    AWARD_FUNNEL_POINTS = 4000,
    AWARD_THROAT_TABLE = 5,
    AWARD_THROAT_POINTS = 2000,

    COUNTER_57_PLANE_KILL = 0x64,
};

_Static_assert(NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY >=
                   3 * NATIVE_ARCADE_DISPATCH_SLOTS + 4 + 1,
               "the worst call must fit, so events can't be lost");

/* Words and longs wrap as on the 68010, with no signed overflow here. */
static int16_t word_of(uint32_t value)
{
    uint16_t low = (uint16_t)value;
    return low >= 0x8000u ? (int16_t)(int32_t)(low - 0x10000) : (int16_t)low;
}

static int32_t long_of(uint32_t value)
{
    return value >= UINT32_C(0x80000000)
               ? -(int32_t)(UINT32_C(0xFFFFFFFF) - value) - 1
               : (int32_t)value;
}

static int16_t high_word(int32_t value)
{
    return word_of((uint32_t)value >> 16);
}

static int16_t word_sub(int16_t a, int16_t b)
{
    return word_of((uint32_t)(uint16_t)a - (uint32_t)(uint16_t)b);
}

static int32_t long_sub(int32_t a, int32_t b)
{
    return long_of((uint32_t)a - (uint32_t)b);
}

static int32_t long_neg(int32_t value)
{
    return long_of(UINT32_C(0) - (uint32_t)value);
}

static int32_t word_to_long(int16_t word)
{
    return long_of((uint32_t)(uint16_t)word << 16);
}

static int32_t asr32(int32_t value, unsigned shift)
{
    uint32_t bits = (uint32_t)value >> shift;
    if (value < 0) {
        bits |= ~(UINT32_MAX >> shift);
    }
    return long_of(bits);
}

/* The cell of a position word: asr.w #3. */
static int16_t cell_of_word(int16_t word)
{
    return word_of((uint32_t)asr32(word, 3));
}

static int32_t muls_word(int16_t a, int16_t b)
{
    return (int32_t)a * (int32_t)b;
}

/* lsl.w #4 of a word's magnitude, then max + 3*(min>>3), all in words. */
static uint16_t metric_of(int16_t dx, int16_t dy)
{
    uint16_t ax = (uint16_t)(dx < 0 ? (uint16_t)(0u - (uint16_t)dx) : (uint16_t)dx);
    uint16_t ay = (uint16_t)(dy < 0 ? (uint16_t)(0u - (uint16_t)dy) : (uint16_t)dy);
    uint16_t a = (uint16_t)(ax << 4);
    uint16_t b = (uint16_t)(ay << 4);
    return a > b ? (uint16_t)(a + 3u * (b >> 3)) : (uint16_t)(b + 3u * (a >> 3));
}

static void push_event(NativeArcadeDispatchResult *result,
                       NativeArcadeDispatchEventType type,
                       uint8_t table,
                       int32_t value)
{
    if (result->event_count < NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY) {
        result->events[result->event_count].type = (uint8_t)type;
        result->events[result->event_count].table = table;
        result->events[result->event_count].value = value;
        ++result->event_count;
    }
}

static void push_sound(NativeArcadeDispatchResult *result, int command)
{
    push_event(result, NATIVE_ARCADE_DISPATCH_EVENT_SOUND, 0, command);
}

/* FUN_15884. On race 2 the ROM leaves out 0x3B; no tube object exists there. */
static void push_reset_sounds(NativeArcadeDispatchResult *result)
{
    push_sound(result, NATIVE_ARCADE_DISPATCH_SOUND_RESET_A);
    push_sound(result, NATIVE_ARCADE_DISPATCH_SOUND_RESET_B);
}

/* The list at 0x2B108: a tag that belongs to a zone. */
static bool tag_is_zone(uint8_t tag)
{
    return tag == 0x10 || tag == 0x17 || tag == 0x18 ||
           (tag >= 0x32 && tag <= 0x37);
}

/*
 * 0x2B072: the slot loop carries on past these. The ROM's list has more, all with
 * handlers that world_valid refuses, so they can't be set here.
 */
static bool tag_continues_loop(uint8_t tag)
{
    return tag == 0 || tag_is_zone(tag);
}

/* Tags whose handlers in FUN_29CCE live on other races. */
static bool tag_needs_other_handler(uint8_t tag)
{
    return tag == 0x0A || tag == 0x0B || tag == 0x0C || tag == 0x0D || tag == 0x17 ||
           tag == 0x18 || (tag >= 0x20 && tag <= 0x27) ||
           (tag >= 0x2D && tag <= 0x3B);
}

bool native_arcade_dispatch_world_valid(const NativeArcadeDispatchWorld *world)
{
    size_t i;

    if (world == NULL || world->ground == NULL ||
        world->object_count > NATIVE_ARCADE_DISPATCH_SLOTS ||
        (world->objects == NULL && world->object_count != 0) ||
        (world->occupants == NULL && world->occupant_count != 0)) {
        return false;
    }
    for (i = 0; i < world->object_count; ++i) {
        if (world->objects[i].active != 0 &&
            tag_needs_other_handler(world->objects[i].tag)) {
            return false;
        }
    }
    return true;
}

/* Within 3 cells on each axis, then metric 0x70. */
static bool position_occupies(int16_t other_x, int16_t other_y, int16_t x_word, int16_t y_word)
{
    int16_t dx = word_sub(other_x, x_word);
    int16_t dy = word_sub(other_y, y_word);
    uint16_t ax = (uint16_t)(dx < 0 ? (uint16_t)(0u - (uint16_t)dx) : (uint16_t)dx);
    uint16_t ay = (uint16_t)(dy < 0 ? (uint16_t)(0u - (uint16_t)dy) : (uint16_t)dy);

    return (ax >> 3) <= 3 && (ay >> 3) <= 3 && metric_of(dx, dy) < OCCUPIED_METRIC;
}

/*
 * FUN_17CB8. Only its player loop skips the mover (0x17CDA), so a Steelie that
 * hasn't been removed counts itself: pass it as counted_mover.
 */
static bool exit_occupied(const NativeArcadeDispatchWorld *world,
                          const NativeArcadeBody *counted_mover,
                          int16_t x_word,
                          int16_t y_word)
{
    size_t i;

    if (counted_mover != NULL &&
        position_occupies(high_word(counted_mover->x), high_word(counted_mover->y), x_word, y_word)) {
        return true;
    }
    for (i = 0; i < world->occupant_count; ++i) {
        if (position_occupies(world->occupants[i].x_word, world->occupants[i].y_word, x_word, y_word)) {
            return true;
        }
    }
    return false;
}

/*
 * $400690..94: the words of the last FUN_1BAB2. On entry they equal the high
 * words of the position, in every one of the live calls logged.
 */
typedef struct DispatchGrid {
    int16_t x, y, z;
} DispatchGrid;

static void grid_of(DispatchGrid *grid, const NativeArcadeBody *body)
{
    grid->x = high_word(body->x);
    grid->y = high_word(body->y);
    grid->z = high_word(body->z);
}

/* FUN_1CD00. True when the mover was killed: the caller skips the tail. */
static bool plane_collide(NativeArcadeBody *body,
                          bool is_player,
                          const NativeArcadeDispatchObject *object,
                          unsigned shape,
                          const DispatchGrid *grid,
                          NativeArcadeDispatchResult *result)
{
    const NativeArcadeDispatchPlane *planes = dispatch_shapes[shape].planes;
    size_t count = dispatch_shapes[shape].count;
    int32_t entry_vx = body->velocity_x;
    int32_t entry_vy = body->velocity_y;
    int32_t entry_vz = body->velocity_z;
    int16_t origin_x = word_of((uint32_t)(uint16_t)object->x_word + 8u);
    int16_t origin_y = word_of((uint32_t)(uint16_t)object->y_word + 8u);
    int16_t now_x = word_sub(origin_x, grid->x);
    int16_t now_y = word_sub(origin_y, grid->y);
    int16_t now_z = word_sub(object->z_word, grid->z);
    int16_t was_x = word_sub(origin_x, high_word(body->previous_x));
    int16_t was_y = word_sub(origin_y, high_word(body->previous_y));
    int16_t was_z = word_sub(object->z_word, high_word(body->previous_z));
    size_t p;

    for (p = 0; p < count; ++p) {
        const NativeArcadeDispatchPlane *plane = &planes[p];
        bool inside_now = plane->x_min <= now_x && now_x <= plane->x_max &&
                          plane->y_min <= now_y && now_y <= plane->y_max &&
                          plane->z_min <= now_z && now_z <= plane->z_max;
        bool inside_was = plane->x_min <= was_x && was_x <= plane->x_max &&
                          plane->y_min <= was_y && was_y <= plane->y_max &&
                          plane->z_min <= was_z && was_z <= plane->z_max;
        uint32_t d_now;
        uint32_t d_was;
        uint32_t abs_now;
        uint32_t abs_was;

        if (!inside_now && !inside_was) {
            continue;
        }
        d_now = (uint32_t)muls_word(plane->nz, word_sub(now_z, plane->cz)) +
                (uint32_t)muls_word(plane->ny, word_sub(now_y, plane->cy)) +
                (uint32_t)muls_word(plane->nx, word_sub(now_x, plane->cx));
        d_was = (uint32_t)muls_word(plane->nz, word_sub(was_z, plane->cz)) +
                (uint32_t)muls_word(plane->ny, word_sub(was_y, plane->cy)) +
                (uint32_t)muls_word(plane->nx, word_sub(was_x, plane->cx));
        abs_now = long_of(d_now) < 0 ? UINT32_C(0) - d_now : d_now;
        abs_was = long_of(d_was) < 0 ? UINT32_C(0) - d_was : d_was;
        /* The ROM compares these as signed: -2^31 stays negative, and "inside". */
        if (long_of(abs_now) >= PLANE_HALF_THICKNESS &&
            long_of(abs_was) >= PLANE_HALF_THICKNESS &&
            ((d_now ^ d_was) & UINT32_C(0x80000000)) == 0) {
            continue;
        }
        if (long_of(abs_was) < PLANE_HALF_THICKNESS) {
            if (body->support == NATIVE_ARCADE_SUPPORT_AIRBORNE) {
                int32_t drop = long_sub(body->z, body->last_ground_z);
                if (drop < 0) {
                    drop = long_neg(drop);
                }
                if (drop > PLANE_KILL_DROP) {
                    push_reset_sounds(result);
                    push_sound(result, NATIVE_ARCADE_DISPATCH_SOUND_KILL);
                    if (is_player) {
                        body->counter_57 = COUNTER_57_PLANE_KILL;
                        push_event(result, NATIVE_ARCADE_DISPATCH_EVENT_PLAYER_KILLED, 0, 0);
                        result->end_body = true;
                    } else {
                        push_event(result, NATIVE_ARCADE_DISPATCH_EVENT_STEELIE_REMOVE, 0, 0);
                    }
                    return true;
                }
            }
            /* Reverses the velocity at entry, and leaves the plane loop. */
            body->velocity_x = long_neg(entry_vx);
            body->velocity_y = long_neg(entry_vy);
            body->velocity_z = long_neg(entry_vz);
            body->x = body->previous_x;
            body->y = body->previous_y;
            body->z = body->previous_z;
            return false;
        }
        {
            int16_t along_x = word_of((uint32_t)asr32(body->velocity_x, 7));
            int16_t along_y = word_of((uint32_t)asr32(body->velocity_y, 7));
            int16_t along_z = word_of((uint32_t)asr32(body->velocity_z, 7));
            uint32_t dot = (uint32_t)muls_word(plane->ny, along_y) +
                           (uint32_t)muls_word(plane->nx, along_x) +
                           (uint32_t)muls_word(plane->nz, along_z);
            int16_t amount = word_of((uint32_t)asr32(long_of(dot), 8));

            body->x = body->previous_x;
            body->y = body->previous_y;
            body->z = body->previous_z;
            body->velocity_x = long_sub(body->velocity_x, muls_word(plane->nx, amount));
            body->velocity_y = long_sub(body->velocity_y, muls_word(plane->ny, amount));
            body->velocity_z = long_sub(body->velocity_z, muls_word(plane->nz, amount));
        }
    }
    return false;
}

/* The shared end of the three teleports. */
static void finish_teleport(NativeArcadeBody *body,
                            const NativeArcadeDispatchWorld *world,
                            DispatchGrid *grid,
                            int16_t x_word,
                            int16_t y_word,
                            NativeArcadeDispatchResult *result)
{
    body->x = word_to_long(x_word);
    body->y = word_to_long(y_word);
    /* FUN_1BAB2 runs before z changes: the grid keeps the old z, as in the ROM. */
    grid_of(grid, body);
    body->z = world->ground(world->ground_context, body->x, body->y);
    result->teleported = true;
    push_reset_sounds(result);
    push_sound(result, NATIVE_ARCADE_DISPATCH_SOUND_TELEPORT);
}

bool native_arcade_dispatch_body(NativeArcadeBody *body,
                                 uint8_t *tag_timer,
                                 bool is_player,
                                 const NativeArcadeDispatchWorld *world,
                                 NativeArcadeDispatchResult *result)
{
    DispatchGrid grid;
    int16_t word_x;
    int16_t word_y;
    int16_t word_z;
    int16_t cell_x;
    int16_t cell_y;
    uint8_t old_tag;
    size_t slot;
    bool removed = false;

    if (body == NULL || tag_timer == NULL || result == NULL ||
        body->state == NATIVE_ARCADE_DISPATCH_STATE_HOLD ||
        !native_arcade_dispatch_world_valid(world)) {
        return false;
    }
    memset(result, 0, sizeof(*result));

    grid_of(&grid, body);
    /* The handlers read these once, at the top, whatever a teleport does later. */
    word_x = grid.x;
    word_y = grid.y;
    word_z = grid.z;
    cell_x = cell_of_word(word_x);
    cell_y = cell_of_word(word_y);
    old_tag = body->surface_tag;
    body->surface_tag = 0;

    for (slot = 0; slot < world->object_count; ++slot) {
        const NativeArcadeDispatchObject *object = &world->objects[slot];
        int16_t dx;
        int16_t dy;
        int16_t cells_x;
        int16_t cells_y;

        if (object->active == 0) {
            continue;
        }
        dx = word_sub(object->x_word, word_x);
        dy = word_sub(object->y_word, word_y);
        cells_x = word_sub(cell_of_word(object->x_word), cell_x);
        cells_y = word_sub(cell_of_word(object->y_word), cell_y);

        switch (object->tag) {
        case NATIVE_ARCADE_DISPATCH_TAG_FLAG:
            /* 0x29F40: no z test. Both axes bounce. */
            if (metric_of(dx, dy) < FLAG_METRIC) {
                result->restore_x = true;
                result->restore_y = true;
                push_sound(result, NATIVE_ARCADE_DISPATCH_SOUND_FLAG);
            }
            break;
        case NATIVE_ARCADE_DISPATCH_TAG_ZONE:
            /* 0x2A1E4. */
            if (cells_x >= 0 && cells_x < 16 && cells_y >= 0 && cells_y < 14) {
                body->surface_tag = object->tag;
                *tag_timer = NATIVE_ARCADE_DISPATCH_TAG_TIMER_HOLD;
            }
            break;
        case NATIVE_ARCADE_DISPATCH_TAG_FUNNEL:
            /* 0x2A360. */
            if (cells_x < -2 || cells_x >= 3 || cells_y < -1 || cells_y >= 5 ||
                word_z <= FUNNEL_MIN_Z_WORD) {
                break;
            }
            if (cells_x >= 0 && cells_y >= 0 && cells_y < 4) {
                body->surface_tag = object->tag;
                *tag_timer = NATIVE_ARCADE_DISPATCH_TAG_TIMER_HOLD;
            }
            if (word_z >= FUNNEL_RIM_Z_WORD) {
                if (plane_collide(body, is_player, object, NATIVE_ARCADE_DISPATCH_SHAPE_FUNNEL_RIM,
                                  &grid, result)) {
                    goto done;
                }
                break;
            }
            if (cells_x < 0) {
                break;
            }
            if (word_z >= FUNNEL_FREEZE_Z_WORD) {
                body->velocity_x = 0;
                body->velocity_y = 0;
                break;
            }
            if (is_player) {
                body->support = NATIVE_ARCADE_SUPPORT_GROUNDED;
                *tag_timer = NATIVE_ARCADE_DISPATCH_HOLD_BODIES;
                body->velocity_x = EXIT_SPEED;
                body->velocity_y = 0;
                finish_teleport(body, world, &grid,
                                exit_occupied(world, NULL, FUNNEL_EXIT_X_WORD, FUNNEL_EXIT_Y_WORD)
                                    ? FUNNEL_EXIT_ALT_X_WORD
                                    : FUNNEL_EXIT_X_WORD,
                                FUNNEL_EXIT_Y_WORD, result);
                body->state = NATIVE_ARCADE_DISPATCH_STATE_HOLD;
            } else {
                push_event(result, NATIVE_ARCADE_DISPATCH_EVENT_STEELIE_REMOVE, 0, 0);
                removed = true;
            }
            break;
        case NATIVE_ARCADE_DISPATCH_TAG_THROAT_A:
        case NATIVE_ARCADE_DISPATCH_TAG_THROAT_B:
            /* 0x2A492: no z test, no player test. */
            if (dx < -0x18 || dx >= 0x20 || dy < -0x10 || dy >= 0x18) {
                break;
            }
            if (cells_y == 0 && cells_x >= 0 && cells_x < 3) {
                *tag_timer = NATIVE_ARCADE_DISPATCH_HOLD_BODIES;
                body->velocity_x = 0;
                body->velocity_y = EXIT_SPEED;
                finish_teleport(body, world, &grid, THROAT_EXIT_X_WORD,
                                exit_occupied(world, is_player || removed ? NULL : body,
                                              THROAT_EXIT_X_WORD, THROAT_EXIT_Y_WORD)
                                    ? THROAT_EXIT_ALT_Y_WORD
                                    : THROAT_EXIT_Y_WORD,
                                result);
                body->surface_tag = object->tag;
                body->state = NATIVE_ARCADE_DISPATCH_STATE_HOLD;
            } else if (plane_collide(body, is_player, object, NATIVE_ARCADE_DISPATCH_SHAPE_THROAT,
                                     &grid, result)) {
                goto done;
            }
            break;
        case NATIVE_ARCADE_DISPATCH_TAG_FUNNEL_MOUTH:
            /* 0x2A564. */
            if (dx >= -0x18 && dx < 0x28 && dy >= -0x18 && dy < 0x28 &&
                word_z < FUNNEL_MIN_Z_WORD &&
                plane_collide(body, is_player, object, NATIVE_ARCADE_DISPATCH_SHAPE_FUNNEL_MOUTH,
                              &grid, result)) {
                goto done;
            }
            break;
        case NATIVE_ARCADE_DISPATCH_TAG_THROAT_MOUTH:
            /* 0x2A5AA. */
            if (dx >= -0x10 && dx < 0x20 && dy >= -0x10 && dy < 0x18 &&
                plane_collide(body, is_player, object, NATIVE_ARCADE_DISPATCH_SHAPE_THROAT_MOUTH,
                              &grid, result)) {
                goto done;
            }
            break;
        default:
            break;
        }
        if (!tag_continues_loop(body->surface_tag)) {
            break;
        }
    }

    /* 0x2B108. */
    if (tag_is_zone(body->surface_tag)) {
        if (!tag_is_zone(old_tag)) {
            push_sound(result, NATIVE_ARCADE_DISPATCH_SOUND_ZONE_ENTER);
        }
    } else if (tag_is_zone(old_tag)) {
        push_sound(result, NATIVE_ARCADE_DISPATCH_SOUND_ZONE_LEAVE);
    }
    /* 0x2B1F8. */
    if (result->restore_x) {
        body->x = body->previous_x;
        body->velocity_x = long_neg(body->velocity_x);
    }
    if (result->restore_y) {
        body->y = body->previous_y;
        body->velocity_y = long_neg(body->velocity_y);
    }
done:
    result->grid_dirty = result->restore_x || result->restore_y;
    result->grid_x = grid.x;
    result->grid_y = grid.y;
    result->grid_z = grid.z;
    return true;
}

bool native_arcade_dispatch_hold_body(NativeArcadeBody *body,
                                      uint8_t *tag_timer,
                                      NativeArcadeDispatchResult *result)
{
    if (body == NULL || tag_timer == NULL || result == NULL ||
        body->state != NATIVE_ARCADE_DISPATCH_STATE_HOLD) {
        return false;
    }
    memset(result, 0, sizeof(*result));
    if (body->surface_tag == 0) {
        return true;
    }
    *tag_timer = (uint8_t)(*tag_timer - 1u);
    if (*tag_timer != 0) {
        return true;
    }
    /* The ROM also pays on tags 0x20, 0x22, 0x25 and sounds on 0x0A: other races. */
    if (body->surface_tag == NATIVE_ARCADE_DISPATCH_TAG_FUNNEL) {
        push_event(result, NATIVE_ARCADE_DISPATCH_EVENT_AWARD, AWARD_FUNNEL_TABLE,
                   AWARD_FUNNEL_POINTS);
    } else if (body->surface_tag == NATIVE_ARCADE_DISPATCH_TAG_THROAT_A ||
               body->surface_tag == NATIVE_ARCADE_DISPATCH_TAG_THROAT_B) {
        push_event(result, NATIVE_ARCADE_DISPATCH_EVENT_AWARD, AWARD_THROAT_TABLE,
                   AWARD_THROAT_POINTS);
    }
    body->surface_tag = 0;
    body->state = 0;
    result->hold_released = true;
    return true;
}

bool native_arcade_dispatch_input_enabled(uint8_t support, uint8_t surface_tag)
{
    if (support == NATIVE_ARCADE_SUPPORT_AIRBORNE) {
        return false;
    }
    return surface_tag == 0 || surface_tag == 0x3B || surface_tag == 0x2D ||
           surface_tag == 0x2E || (surface_tag >= 0x38 && surface_tag <= 0x3A) ||
           (surface_tag >= 0x2F && surface_tag <= 0x31);
}

bool native_arcade_dispatch_drag(uint8_t support,
                                 uint8_t surface_tag,
                                 ArcadeDragMode *mode)
{
    if (mode == NULL || support != NATIVE_ARCADE_SUPPORT_GROUNDED || tag_is_zone(surface_tag)) {
        return false;
    }
    if (surface_tag == 0x2D || surface_tag == 0x2E || surface_tag == 0x3B) {
        *mode = ARCADE_DRAG_HIGH;
    } else if (surface_tag >= 0x38 && surface_tag <= 0x3A) {
        *mode = ARCADE_DRAG_BOOST;
    } else if (surface_tag >= 0x2F && surface_tag <= 0x31) {
        *mode = ARCADE_DRAG_ANISOTROPIC;
    } else {
        *mode = ARCADE_DRAG_DEFAULT;
    }
    return true;
}

const NativeArcadeDispatchPlane *native_arcade_dispatch_shape(unsigned shape, size_t *count)
{
    if (shape >= NATIVE_ARCADE_DISPATCH_SHAPE_COUNT || count == NULL) {
        return NULL;
    }
    *count = dispatch_shapes[shape].count;
    return dispatch_shapes[shape].planes;
}

NativeArcadeAirBranch native_arcade_dispatch_air_branch(uint8_t support,
                                                        int32_t floor_z,
                                                        int32_t z)
{
    if (support != NATIVE_ARCADE_SUPPORT_AIRBORNE) {
        return NATIVE_ARCADE_AIR_NONE;
    }
    return floor_z < z ? NATIVE_ARCADE_AIR_FALL_CHECK : NATIVE_ARCADE_AIR_LAND;
}
