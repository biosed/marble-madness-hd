#include "levels_ultimate.h"

/*
 * Ultimate is a long descending switchback. Adjacent surfaces deliberately
 * overlap by one boundary line and have exactly equal seam heights:
 *
 * 24.0 -> 20.4 -> 16.4 -> 12.8 -> 9.2 -> 6.0 -> 2.4
 *      -> -0.4 -> -4.0 -> -7.2
 *
 * The wider colored pads offer brief recovery zones; every connecting ramp is
 * narrow enough that excess speed remains dangerous.
 */
static const CourseSurface ultimate_surfaces[] = {
    {0, 0, 8, 6, 24.0f, 0, 0, SURFACE_STONE, {56, 166, 224}},
    {8, 1, 17, 5, 24.0f, -0.40f, 0, SURFACE_RUBBER, {235, 89, 153}},
    {17, 0, 25, 7, 20.4f, 0, 0, SURFACE_STONE, {246, 177, 62}},
    {19, 7, 23, 15, 20.4f, 0, -0.50f, SURFACE_STONE, {99, 211, 142}},
    {14, 15, 25, 22, 16.4f, 0, 0, SURFACE_ICE, {89, 174, 239}},
    {8, 17, 14, 21, 12.8f, 0.60f, 0, SURFACE_STONE, {177, 115, 225}},
    {0, 16, 8, 22, 12.8f, 0, 0, SURFACE_RUBBER, {241, 101, 83}},
    {1, 22, 6, 31, 12.8f, 0, -0.40f, SURFACE_STONE, {232, 205, 70}},
    {0, 31, 11, 37, 9.2f, 0, 0, SURFACE_RUBBER, {80, 211, 186}},
    {11, 33, 19, 36, 9.2f, -0.40f, 0, SURFACE_STONE, {231, 116, 189}},
    {19, 30, 27, 39, 6.0f, 0, 0, SURFACE_ICE, {94, 153, 238}},
    {21, 39, 25, 48, 6.0f, 0, -0.40f, SURFACE_STONE, {233, 151, 57}},
    {15, 48, 28, 54, 2.4f, 0, 0, SURFACE_STONE, {93, 204, 123}},
    {8, 49, 15, 53, -0.4f, 0.40f, 0, SURFACE_RUBBER, {202, 102, 226}},
    {0, 47, 8, 55, -0.4f, 0, 0, SURFACE_STONE, {238, 91, 100}},
    {1, 55, 7, 64, -0.4f, 0, -0.40f, SURFACE_STONE, {228, 210, 76}},
    {0, 64, 12, 71, -4.0f, 0, 0, SURFACE_ICE, {87, 189, 224}},
    {12, 66, 20, 70, -4.0f, -0.40f, 0, SURFACE_RUBBER, {232, 111, 177}},
    {20, 63, 31, 73, -7.2f, 0, 0, SURFACE_GOAL, {79, 226, 148}},
};

static const Bumper ultimate_bumpers[] = {
    {18.2f, 1.0f, 0.72f, 13.0f, {244, 72, 102}},
    {24.0f, 6.0f, 0.62f, 12.0f, {255, 211, 73}},
    {15.2f, 16.0f, 0.68f, 14.0f, {91, 238, 181}},
    {24.1f, 21.0f, 0.72f, 14.5f, {236, 91, 213}},
    {1.0f, 16.8f, 0.66f, 13.0f, {255, 145, 69}},
    {1.0f, 31.7f, 0.70f, 14.0f, {245, 80, 113}},
    {10.0f, 36.3f, 0.62f, 13.0f, {92, 224, 203}},
    {19.7f, 30.8f, 0.70f, 14.0f, {255, 205, 64}},
    {26.3f, 38.2f, 0.64f, 13.0f, {226, 92, 213}},
    {15.7f, 48.7f, 0.72f, 14.5f, {242, 82, 101}},
    {27.2f, 53.3f, 0.72f, 14.5f, {80, 220, 174}},
    {0.8f, 47.8f, 0.70f, 14.0f, {255, 182, 66}},
    {0.8f, 64.8f, 0.72f, 14.5f, {231, 83, 181}},
    {11.2f, 70.2f, 0.64f, 13.0f, {94, 200, 238}},
    {25.5f, 67.0f, 0.76f, 15.0f, {255, 99, 92}},
};

static const NativeLevel ultimate_level = {
    "ULTIMATE RACE",
    ultimate_surfaces,
    sizeof(ultimate_surfaces) / sizeof(ultimate_surfaces[0]),
    ultimate_bumpers,
    sizeof(ultimate_bumpers) / sizeof(ultimate_bumpers[0]),
    {3.0f, 3.0f, 24.72f},
    {27.5f, 68.0f, -6.48f},
    1.20f,
    115.0f,
    NULL,
    0,
    NULL,
    0,
    NULL,
    0.0f,
    false,
    false,
    false,
    NULL,
    0,
    0,
    0,
    0,
    NULL,
};

const NativeLevel *native_ultimate_level(void)
{
    return &ultimate_level;
}

