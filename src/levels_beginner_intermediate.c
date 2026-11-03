#include "levels_beginner_intermediate.h"

/*
 * Beginner Race: a long descending switchback. Broad early platforms teach
 * the rhythm, while the second half narrows and adds deliberate bumper lines.
 * Surface indices 2, 4, and 6 are safe checkpoint platforms used by the
 * native game core.
 */
static const CourseSurface beginner_surfaces[] = {
    { 0,  0,  8,  7, 18,  0,          0,          SURFACE_STONE, { 80, 190, 224}},
    { 8,  1, 15,  6, 18, -0.5714286f, 0,          SURFACE_STONE, {232, 115, 174}},
    {15,  0, 25,  8, 14,  0,          0,          SURFACE_STONE, {245, 181,  75}},
    {19,  8, 24, 15, 14,  0,         -0.5714286f, SURFACE_RUBBER,{112, 211, 151}},
    {14, 15, 25, 23, 10,  0,          0,          SURFACE_ICE,   {111, 185, 239}},
    { 8, 17, 14, 22,  6,  0.6666667f, 0,          SURFACE_STONE, {188, 139, 235}},
    { 0, 16,  8, 24,  6,  0,          0,          SURFACE_STONE, {241, 120,  94}},
    { 1, 24,  7, 31,  6,  0,         -0.5714286f, SURFACE_STONE, {232, 211,  91}},
    { 0, 31, 13, 38,  2,  0,          0,          SURFACE_STONE, { 97, 213, 180}},
    {13, 33, 19, 37,  2, -0.6666667f, 0,          SURFACE_RUBBER,{232, 116, 194}},
    {19, 30, 28, 40, -2,  0,          0,          SURFACE_STONE, {101, 167, 235}},
    {22, 40, 27, 47, -2,  0,         -0.5714286f, SURFACE_STONE, {240, 157,  70}},
    {18, 47, 30, 54, -6,  0,          0,          SURFACE_GOAL,  { 85, 232, 159}},
};

static const Bumper beginner_bumpers[] = {
    {20.0f,  3.2f, 0.68f, 11.5f, {244,  83, 111}},
    {22.4f, 19.0f, 0.72f, 12.5f, {255, 205,  71}},
    { 4.0f, 20.2f, 0.60f, 11.0f, {108, 241, 187}},
    {23.5f, 35.0f, 0.72f, 13.0f, {241,  99, 206}},
};

/* A route-visible, telegraphed Marble Muncher on the broad lower deck. */
static const NativeHazardSpec beginner_hazards[] = {
    {
        HAZARD_MARBLE_MUNCHER,
        {7.5f, 36.5f, 2.82f},
        8,
        0.82f,
        4.0f,
        6.0f,
        3.0f,
        2.2f,
        0.25f,
        0.50f,
        0.30f,
        0.65f,
        {0, 0, 0},
        0,
        0,
        0,
    },
};

/* A slow deterministic living acid pool, moving clear of the nearby bumper. */
static const NativeHazardSpec intermediate_hazards[] = {
    {
        HAZARD_ACID_OOZE,
        {25.0f, 22.5f, 10.03f},
        4,
        1.15f,
        0,
        0,
        0,
        0,
        0.60f,
        1.50f,
        0.45f,
        0.55f,
        {21.0f, 22.5f, 10.03f},
        0.90f,
        0.30f,
        0,
    },
};

/* Optional travelling-wave shortcut with a wide static bypass on its left. */
static const NativeWaveRampSpec intermediate_wave_ramps[] = {
    {
        10,
        22.0f,
        34.0f,
        27.0f,
        42.0f,
        WAVE_POS_Y,
        1.0f,
        0.50f,
        240,
        1.10f,
        2.60f,
        0.25f,
    },
};

static const NativeLevel beginner_level = {
    "BEGINNER RACE",
    beginner_surfaces,
    sizeof(beginner_surfaces) / sizeof(beginner_surfaces[0]),
    beginner_bumpers,
    sizeof(beginner_bumpers) / sizeof(beginner_bumpers[0]),
    {3.0f, 3.0f, 18.72f},
    {24.0f, 51.0f, -5.28f},
    1.20f,
    70.0f,
    beginner_hazards,
    sizeof(beginner_hazards) / sizeof(beginner_hazards[0]),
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
 * Intermediate Race: the first climb punishes excess speed, followed by two
 * steep descents, an icy high-speed platform, and a final reverse switchback.
 * The path is wider at the landings but deliberately narrow on the ramps.
 */
static const CourseSurface intermediate_surfaces[] = {
    { 0,  0,  9,  7, 12.0f,  0,          0,          SURFACE_STONE, { 85, 181, 227}},
    { 9,  1, 16,  6, 12.0f,  0.5f,       0,          SURFACE_RUBBER,{232, 112, 168}},
    {16,  0, 27,  9, 15.5f,  0,          0,          SURFACE_STONE, {241, 176,  70}},
    {20,  9, 25, 16, 15.5f,  0,         -0.7857143f, SURFACE_STONE, {105, 216, 146}},
    {13, 16, 27, 24, 10.0f,  0,          0,          SURFACE_ICE,   {109, 181, 241}},
    { 6, 18, 13, 23,  5.0f,  0.7142857f, 0,          SURFACE_STONE, {192, 133, 238}},
    {-2, 15,  6, 26,  5.0f,  0,          0,          SURFACE_STONE, {241, 113,  91}},
    { 0, 26,  5, 34,  5.0f,  0,         -0.75f,      SURFACE_RUBBER,{235, 211,  86}},
    {-3, 34, 11, 41, -1.0f,  0,          0,          SURFACE_STONE, { 91, 216, 180}},
    {11, 36, 18, 40, -1.0f,  0.5f,       0,          SURFACE_STONE, {230, 112, 198}},
    {18, 33, 29, 44,  2.5f,  0,          0,          SURFACE_ICE,   { 97, 165, 239}},
    {22, 44, 27, 52,  2.5f,  0,         -0.8125f,    SURFACE_STONE, {242, 157,  66}},
    {16, 52, 29, 59, -4.0f,  0,          0,          SURFACE_STONE, {111, 210, 143}},
    {10, 54, 16, 58, -8.0f,  0.6666667f, 0,          SURFACE_RUBBER,{184, 127, 235}},
    { 0, 51, 10, 61, -8.0f,  0,          0,          SURFACE_GOAL,  { 77, 230, 160}},
};

static const Bumper intermediate_bumpers[] = {
    {20.0f,  3.0f, 0.72f, 12.5f, {244,  78, 108}},
    {24.0f, 20.0f, 0.72f, 13.0f, {255, 202,  69}},
    { 2.2f, 20.0f, 0.68f, 12.0f, {104, 240, 184}},
    { 4.0f, 37.2f, 0.78f, 14.0f, {237,  91, 207}},
    {22.0f, 56.0f, 0.70f, 13.0f, {244, 124,  76}},
};

static const NativeLevel intermediate_level = {
    "INTERMEDIATE RACE",
    intermediate_surfaces,
    sizeof(intermediate_surfaces) / sizeof(intermediate_surfaces[0]),
    intermediate_bumpers,
    sizeof(intermediate_bumpers) / sizeof(intermediate_bumpers[0]),
    {3.5f, 3.0f, 12.72f},
    {5.0f, 56.0f, -7.28f},
    1.15f,
    65.0f,
    intermediate_hazards,
    sizeof(intermediate_hazards) / sizeof(intermediate_hazards[0]),
    intermediate_wave_ramps,
    sizeof(intermediate_wave_ramps) / sizeof(intermediate_wave_ramps[0]),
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

const NativeLevel *native_beginner_level(void)
{
    return &beginner_level;
}

const NativeLevel *native_intermediate_level(void)
{
    return &intermediate_level;
}

