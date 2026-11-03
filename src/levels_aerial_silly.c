#include "levels_aerial_silly.h"

/*
 * Aerial Race is deliberately exposed: broad landing decks are joined by
 * long, two-unit-wide ramps with no invisible guard rails. Adjacent pieces
 * overlap at equal-height seams so the native height solver sees continuous
 * ground while a missed turn still becomes a real fall.
 */
static const CourseSurface aerial_surfaces[] = {
    {0, 0, 7, 6, 24, 0, 0, SURFACE_STONE, {112, 191, 238}},
    {7, 2, 15, 4, 24, -0.50f, 0, SURFACE_STONE, {226, 136, 226}},
    {15, 0, 21, 8, 20, 0, 0, SURFACE_STONE, {246, 183, 82}},
    {17, 8, 19.5f, 17, 20, 0, -0.50f, SURFACE_ICE, {126, 211, 244}},
    {13, 17, 23, 23, 15.5f, 0, 0, SURFACE_STONE, {106, 222, 170}},
    {7, 19, 13, 21, 12.5f, 0.50f, 0, SURFACE_STONE, {236, 128, 111}},
    {2, 16, 7, 24, 12.5f, 0, 0, SURFACE_STONE, {180, 148, 238}},
    {4, 24, 6, 34, 12.5f, 0, -0.40f, SURFACE_ICE, {105, 184, 239}},
    {0, 34, 10, 40, 8.5f, 0, 0, SURFACE_STONE, {241, 210, 91}},
    {10, 36, 18, 38, 8.5f, -0.50f, 0, SURFACE_STONE, {237, 142, 180}},
    {18, 33, 24, 41, 4.5f, 0, 0, SURFACE_STONE, {112, 215, 177}},
    {20, 41, 22, 51, 4.5f, 0, -0.40f, SURFACE_RUBBER, {243, 126, 95}},
    {16, 51, 26, 58, 0.5f, 0, 0, SURFACE_GOAL, {105, 235, 189}},
};

static const Bumper aerial_bumpers[] = {
    {18.0f, 3.0f, 0.62f, 11.5f, {245, 88, 117}},
    {20.5f, 20.0f, 0.58f, 10.5f, {255, 215, 82}},
    {4.0f, 36.5f, 0.60f, 12.0f, {130, 244, 211}},
};

/* The former static bumper returns as a timed original-style pop-up obstacle. */
static const NativeHazardSpec aerial_hazards[] = {
    {
        HAZARD_POPUP_BUMPER,
        {21.0f, 37.0f, 3.83f},
        10,
        0.65f,
        0,
        0,
        0,
        0,
        0.30f,
        0.60f,
        0.30f,
        0,
        {21.0f, 37.0f, 5.15f},
        1.50f,
        0,
        12.5f,
    },
};

static const NativeLevel aerial_level = {
    "AERIAL RACE",
    aerial_surfaces,
    sizeof(aerial_surfaces) / sizeof(aerial_surfaces[0]),
    aerial_bumpers,
    sizeof(aerial_bumpers) / sizeof(aerial_bumpers[0]),
    {3.0f, 3.0f, 24.72f},
    {21.0f, 54.5f, 1.22f},
    1.10f,
    90.0f,
    aerial_hazards,
    sizeof(aerial_hazards) / sizeof(aerial_hazards[0]),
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

/*
 * Silly Race alternates grippy rubber, slippery ice and direction reversals.
 * Its wider decks carry dense bumpers; the connector ramps stay clear enough
 * that every impact has a recoverable route instead of becoming a forced fall.
 */
static const CourseSurface silly_surfaces[] = {
    {0, 0, 9, 7, 16, 0, 0, SURFACE_RUBBER, {245, 116, 152}},
    {9, 2, 17, 5, 16, -0.375f, 0, SURFACE_RUBBER, {255, 178, 74}},
    {17, 0, 25, 9, 13, 0, 0, SURFACE_ICE, {111, 204, 242}},
    {20, 9, 23, 16, 13, 0, 0.25f, SURFACE_STONE, {173, 132, 238}},
    {15, 16, 26, 23, 14.75f, 0, 0, SURFACE_RUBBER, {105, 224, 160}},
    {8, 18, 15, 21, 11.25f, 0.50f, 0, SURFACE_STONE, {244, 126, 95}},
    {0, 15, 8, 24, 11.25f, 0, 0, SURFACE_RUBBER, {237, 196, 77}},
    {2, 24, 6, 32, 11.25f, 0, -0.40625f, SURFACE_STONE, {118, 193, 239}},
    {0, 32, 11, 39, 8, 0, 0, SURFACE_ICE, {126, 219, 233}},
    {11, 34, 19, 37, 8, 0.375f, 0, SURFACE_RUBBER, {227, 123, 213}},
    {19, 31, 28, 41, 11, 0, 0, SURFACE_RUBBER, {100, 221, 168}},
    {23, 41, 26, 49, 11, 0, -0.50f, SURFACE_STONE, {248, 159, 78}},
    {15, 49, 27, 56, 7, 0, 0, SURFACE_ICE, {102, 184, 240}},
    {8, 51, 15, 54, 3.5f, 0.50f, 0, SURFACE_RUBBER, {237, 113, 135}},
    {0, 49, 8, 57, 3.5f, 0, 0, SURFACE_GOAL, {119, 235, 163}},
};

static const Bumper silly_bumpers[] = {
    {4.8f, 2.4f, 0.72f, 13.0f, {255, 212, 76}},
    {21.0f, 2.5f, 0.62f, 11.5f, {238, 91, 127}},
    {23.0f, 6.5f, 0.58f, 10.5f, {119, 244, 204}},
    {18.2f, 19.0f, 0.78f, 14.0f, {255, 205, 71}},
    {23.0f, 21.0f, 0.64f, 12.0f, {233, 101, 216}},
    {3.0f, 19.5f, 0.68f, 12.5f, {104, 225, 178}},
    {7.7f, 35.0f, 0.75f, 13.5f, {245, 111, 120}},
    {23.5f, 34.5f, 0.67f, 12.5f, {255, 218, 82}},
    {18.0f, 52.5f, 0.62f, 11.5f, {119, 234, 207}},
};

static const NativeLevel silly_level = {
    "SILLY RACE",
    silly_surfaces,
    sizeof(silly_surfaces) / sizeof(silly_surfaces[0]),
    silly_bumpers,
    sizeof(silly_bumpers) / sizeof(silly_bumpers[0]),
    {3.0f, 3.0f, 16.72f},
    {3.5f, 53.0f, 4.22f},
    1.20f,
    100.0f,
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

const NativeLevel *native_aerial_level(void)
{
    return &aerial_level;
}

const NativeLevel *native_silly_level(void)
{
    return &silly_level;
}

