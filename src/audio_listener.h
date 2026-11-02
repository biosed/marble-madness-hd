#ifndef MARBLE_AUDIO_LISTENER_H
#define MARBLE_AUDIO_LISTENER_H

#include "audio_engine.h"

/*
 * Maps a world-space offset from the camera focus into the listener's frame.
 * This must match the renderer: in src/hd_gpu.c, screen right is (x - y) and
 * the top of the screen is -(x + y). tests/audio_engine_test.c pins this.
 */
static inline AeVec3 audio_listener_direction(float x, float y, float z)
{
    const float axis = 0.70710678f;
    AeVec3 result;
    result.right = (x - y) * axis;
    result.front = -(x + y) * axis;
    result.up = z;
    return result;
}

#endif
