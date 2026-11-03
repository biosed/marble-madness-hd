#ifndef MARBLE_SCREEN_BASIS_H
#define MARBLE_SCREEN_BASIS_H

/*
 * Ground-plane basis used by the arcade camera. World +y - x points toward
 * screen right; world +x + y points toward the bottom of the screen.
 */
#define MARBLE_SCREEN_AXIS 0.70710678118f

static inline float marble_screen_right(float world_x, float world_y)
{
    return (world_y - world_x) * MARBLE_SCREEN_AXIS;
}

static inline float marble_screen_down(float world_x, float world_y)
{
    return (world_x + world_y) * MARBLE_SCREEN_AXIS;
}

static inline float marble_world_x(float screen_right, float screen_down)
{
    return (screen_down - screen_right) * MARBLE_SCREEN_AXIS;
}

static inline float marble_world_y(float screen_right, float screen_down)
{
    return (screen_right + screen_down) * MARBLE_SCREEN_AXIS;
}

#endif
