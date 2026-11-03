#ifndef MARBLE_AUDIO_LISTENER_H
#define MARBLE_AUDIO_LISTENER_H

#include "audio_engine.h"
#include "screen_basis.h"

#include <stdbool.h>

/*
 * Maps a world-space offset from the camera focus into the listener's frame.
 * This must match the renderer and controls through screen_basis.h.
 */
static inline AeVec3 audio_listener_direction(float x, float y, float z)
{
    AeVec3 result;
    result.right = marble_screen_right(x, y);
    result.front = -marble_screen_down(x, y);
    result.up = z;
    return result;
}

enum {
    AUDIO_WALL_X = 1,
    AUDIO_WALL_Y = 2,
    /* A fall's first sound comes this many 120 Hz steps off the ground on races
     * that have no arcade support state. */
    AUDIO_DROP_STEPS = 15,
    /* One 30 Hz physics body, the fastest the arcade can resend a wall sound. */
    AUDIO_WALL_RETRIGGER_STEPS = 4,
};

/*
 * Which planar axes hit something this step, read from velocities alone because
 * the barrier result stays inside the physics.
 *
 * The arcade's reflection (ROM 0x1B5C2) flips a velocity's sign and sends its
 * sound whenever that changes the value, at any speed. On the arcade-physics
 * races the rebound restores the axis to its body-start position, which natural
 * motion can't, so a reversal there is taken at face value down to `crawl`.
 * Elsewhere a reflection is told by keeping its size through the flip, and a
 * stop (these races may zero the normal speed) by being too large for drag or
 * steering. Slower reversals on those races can't be told from steering.
 */
static inline unsigned audio_wall_axes(float vx0, float vy0, float vx1, float vy1,
                                       bool restored_x, bool restored_y, bool arcade)
{
    const float crawl = 0.02f;
    const float reverse_speed = 0.1f;
    const float stop_speed = 1.0f;
    const float stop_fraction = 0.75f;
    const float keep_fraction = 0.25f;
    const float ax = vx0 < 0 ? -vx0 : vx0;
    const float ay = vy0 < 0 ? -vy0 : vy0;
    const float dx = vx1 > vx0 ? vx1 - vx0 : vx0 - vx1;
    const float dy = vy1 > vy0 ? vy1 - vy0 : vy0 - vy1;
    const float sx = vx1 + vx0 < 0 ? -(vx1 + vx0) : vx1 + vx0;
    const float sy = vy1 + vy0 < 0 ? -(vy1 + vy0) : vy1 + vy0;
    unsigned axes = 0;
    if (arcade) {
        if (vx0 * vx1 < 0 && restored_x && ax > crawl) axes |= AUDIO_WALL_X;
        if (vy0 * vy1 < 0 && restored_y && ay > crawl) axes |= AUDIO_WALL_Y;
    } else {
        if ((ax >= stop_speed && dx >= stop_fraction * ax) ||
            (ax >= reverse_speed && vx0 * vx1 < 0 && sx <= keep_fraction * ax)) {
            axes |= AUDIO_WALL_X;
        }
        if ((ay >= stop_speed && dy >= stop_fraction * ay) ||
            (ay >= reverse_speed && vy0 * vy1 < 0 && sy <= keep_fraction * ay)) {
            axes |= AUDIO_WALL_Y;
        }
    }
    return axes;
}

#endif
