#include "levels_arcade_preview.h"

#include "native_arcade_actors.h"
#include "native_arcade_runtime.h"
#include "native_course_arcade_dynamic_sidecars.h"
#include "native_course_arcade_preview_beginner.h"
#include "native_course_arcade_preview_practice.h"

/*
 * Explicitly non-production wrappers around the ROM-free frozen preview
 * assets. Route, visual goal marker, material presentation and radius are
 * estimates. Finish crossings below are decoded arcade region boundaries.
 * The immutable course data carries the reviewed terrain and preview bars.
 */
static const NativeFinishLine practice_finish_lines[] = {
    /* Encoded y=63/x=72..79: enter the finish region across raw y=64. */
    {NATIVE_FINISH_AXIS_Y, 1, 16.0f, 18.0f, 20.0f},
    /* Encoded y=68/x=72..79: enter from above across raw y=69. */
    {NATIVE_FINISH_AXIS_Y, -1, 17.25f, 18.0f, 20.0f},
    /* Encoded x=71/y=64..67: the normal route enters across raw x=72. */
    {NATIVE_FINISH_AXIS_X, 1, 18.0f, 16.0f, 17.0f},
};

static const NativeFinishLine beginner_finish_lines[] = {
    /* Encoded y=108/x=110..113: enter across raw y=109. */
    {NATIVE_FINISH_AXIS_Y, 1, 27.25f, 27.5f, 28.5f},
};

/* Data-only descriptors. NativeGame does not consume or tick these yet. */
static const NativeArcadeRuntime practice_arcade_runtime = {
    .race = NATIVE_ARCADE_RACE_PRACTICE,
    .stream = {-16144, 360, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
               NATIVE_ARCADE_STREAM_SELECT_MIN},
    .dynamic = &native_course_arcade_preview_practice_dynamic,
    .dispatcher = NULL,
    .landing = NULL,
};

static const NativeArcadeRuntime beginner_arcade_runtime = {
    .race = NATIVE_ARCADE_RACE_BEGINNER,
    .stream = {-16152, 920, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
               NATIVE_ARCADE_STREAM_SELECT_MIN},
    .dynamic = &native_course_arcade_preview_beginner_dynamic,
    .dispatcher = NULL,
    .landing = NULL,
};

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
    .finish_lines = practice_finish_lines,
    .finish_line_count = sizeof(practice_finish_lines) /
                         sizeof(practice_finish_lines[0]),
    .arcade_finish_velocity_x_q19 = 0x1f000,
    .arcade_finish_velocity_y_q19 = 0x01800,
    .arcade_finish_body_steps = 30,
    .arcade_runtime = &practice_arcade_runtime,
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
    .finish_rollthrough_enabled = false,
    .finish_lines = beginner_finish_lines,
    .finish_line_count = sizeof(beginner_finish_lines) /
                         sizeof(beginner_finish_lines[0]),
    .arcade_runtime = &beginner_arcade_runtime,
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
    "ROM-free stream/dynamic evidence is attached but not production-ticked; "
    "no live arcade objects, dispatcher or landing table",
    "terrain dynamics frozen at reviewed Beginner B0 (mostly raw -120); "
    "route/goal center, materials/fascia and 0.155 radius are estimates; legacy "
    "motion remains pending live B0-B6 scheduling and an arcade-authored route; "
    "local respawn is active; Beginner has no proxy bars; no live arcade "
    "objects; ROM-free stream/dynamic evidence is attached but not "
    "production-ticked; no dispatcher or landing table",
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
