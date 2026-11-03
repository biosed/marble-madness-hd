#ifndef MARBLE_AUDIO_LISTENER_H
#define MARBLE_AUDIO_LISTENER_H

#include "audio_engine.h"
#include "screen_basis.h"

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

#endif
