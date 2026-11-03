#include "levels_arcade_preview.h"

#include "native_course_arcade_preview_beginner.h"
#include "native_course_arcade_preview_practice.h"

/*
 * Explicitly non-production wrappers around the ROM-free frozen preview
 * assets. Route, goal, material presentation and radius are estimates. The
 * immutable course data carries the reviewed terrain and preview proxy bars.
 */
static const NativeLevel arcade_preview_practice = {
    .name = "ARCADE TERRAIN PREVIEW - NOT EXACT: PRACTICE",
    .spawn = {4.375f, 4.375f, 0.0f},
    .goal = {18.875f, 16.375f, -1.359375f},
    .goal_radius = 0.8515625f,
    .time_limit = 60.0f,
    .course = &native_course_arcade_preview_practice,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = true,
    .local_respawn_enabled = true,
    .finish_rollthrough_enabled = true,
};

static const NativeLevel arcade_preview_beginner = {
    .name = "ARCADE TERRAIN PREVIEW - NOT EXACT: BEGINNER",
    .spawn = {6.875f, 3.375f, -0.1875f},
    .goal = {27.875f, 27.375f, -8.375f},
    .goal_radius = 0.44921875f,
    .time_limit = 60.0f,
    .course = &native_course_arcade_preview_beginner,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = false,
    .local_respawn_enabled = true,
    .finish_rollthrough_enabled = true,
};

static const NativeLevel *const preview_levels[NATIVE_ARCADE_PREVIEW_COUNT] = {
    &arcade_preview_practice,
    &arcade_preview_beginner,
};

static const char *const preview_slugs[NATIVE_ARCADE_PREVIEW_COUNT] = {
    "practice",
    "beginner",
};

static const char *const preview_gaps[NATIVE_ARCADE_PREVIEW_COUNT] = {
    "terrain dynamics frozen at reviewed Practice state 0; route/goal center, "
    "materials/fascia and 0.155 radius are estimates; 10 corroborated "
    "Practice bars retain approximate visuals with exact arcade centre-box "
    "collision; MAME-verified 30 Hz planar handling and local respawn are active; "
    "no live arcade objects, stream controller or dynamic scheduling",
    "terrain dynamics frozen at reviewed Beginner B0 (mostly raw -120); "
    "route/goal center, materials/fascia and 0.155 radius are estimates; legacy "
    "motion remains pending live B0-B6 scheduling and an arcade-authored route; "
    "local respawn is active; Beginner has no proxy bars; no live arcade "
    "objects or stream controller",
};

const NativeLevel *native_arcade_preview_level(size_t index)
{
    if (index >= NATIVE_ARCADE_PREVIEW_COUNT) return NULL;
    return preview_levels[index];
}

const char *native_arcade_preview_slug(size_t index)
{
    if (index >= NATIVE_ARCADE_PREVIEW_COUNT) return NULL;
    return preview_slugs[index];
}

const char *native_arcade_preview_known_gaps(size_t index)
{
    if (index >= NATIVE_ARCADE_PREVIEW_COUNT) return NULL;
    return preview_gaps[index];
}
