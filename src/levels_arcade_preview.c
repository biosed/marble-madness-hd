#include "levels_arcade_preview.h"

#include "native_arcade_actors.h"
#include "native_arcade_dispatch_tables.h"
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

/*
 * Data-only descriptors. NativeGame does not consume or tick these yet. The
 * identities are recomputed and cross-wired in native_arcade_runtime_binding_test.
 */
static const NativeArcadeRaceTables practice_arcade_tables = {
    .identity = UINT64_C(0x946ae2b238a97b40),
    .schema_major = NATIVE_ARCADE_RUNTIME_SCHEMA_MAJOR,
    .schema_minor = NATIVE_ARCADE_RUNTIME_SCHEMA_MINOR,
    .components = NATIVE_ARCADE_RUNTIME_REGION |
                  NATIVE_ARCADE_RUNTIME_RESPAWN |
                  NATIVE_ARCADE_RUNTIME_DISPATCHER,
    .race = NATIVE_ARCADE_RACE_PRACTICE,
    .region = &native_arcade_region_practice,
    .respawn = &native_arcade_respawn_practice,
    .dispatcher = &native_arcade_dispatcher_practice,
    .landing = NULL,
};

static const NativeArcadeRaceTables beginner_arcade_tables = {
    .identity = UINT64_C(0xae8012fe85e99871),
    .schema_major = NATIVE_ARCADE_RUNTIME_SCHEMA_MAJOR,
    .schema_minor = NATIVE_ARCADE_RUNTIME_SCHEMA_MINOR,
    .components = NATIVE_ARCADE_RUNTIME_REGION |
                  NATIVE_ARCADE_RUNTIME_RESPAWN |
                  NATIVE_ARCADE_RUNTIME_DISPATCHER,
    .race = NATIVE_ARCADE_RACE_BEGINNER,
    .region = &native_arcade_region_beginner,
    .respawn = &native_arcade_respawn_beginner,
    .dispatcher = &native_arcade_dispatcher_beginner,
    .landing = NULL,
};

static const NativeArcadeRuntime practice_arcade_runtime = {
    .identity = UINT64_C(0xd4b496dc0d5a0a74),
    .schema_major = NATIVE_ARCADE_RUNTIME_SCHEMA_MAJOR,
    .schema_minor = NATIVE_ARCADE_RUNTIME_SCHEMA_MINOR,
    .components = NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS,
    .race = NATIVE_ARCADE_RACE_PRACTICE,
    .course_id = NATIVE_COURSE_ID_PRACTICE,
    .course_version_major = 1,
    .course_version_minor = 1,
    .course_content_hash = UINT64_C(0x61b4740925e5a40b),
    .stream = {-16144, 360, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
               NATIVE_ARCADE_STREAM_SELECT_MIN},
    .setup_previous_sector = NATIVE_ARCADE_SETUP_PREVIOUS_SECTOR,
    .setup_sector = NATIVE_ARCADE_SETUP_SECTOR,
    .dynamic = &native_course_arcade_preview_practice_dynamic,
    .dynamic_identity = NATIVE_ARCADE_PRACTICE_DYNAMIC_IDENTITY,
    .tables = &practice_arcade_tables,
    .tables_identity = UINT64_C(0x946ae2b238a97b40),
    .actor_tables_identity = UINT64_C(0xf5ac6be2b2edc7f3),
};

static const NativeArcadeRuntime beginner_arcade_runtime = {
    .identity = UINT64_C(0xb71cd5aef995c316),
    .schema_major = NATIVE_ARCADE_RUNTIME_SCHEMA_MAJOR,
    .schema_minor = NATIVE_ARCADE_RUNTIME_SCHEMA_MINOR,
    .components = NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS,
    .race = NATIVE_ARCADE_RACE_BEGINNER,
    .course_id = NATIVE_COURSE_ID_BEGINNER,
    .course_version_major = 1,
    .course_version_minor = 1,
    .course_content_hash = UINT64_C(0xc55dfb5534fab531),
    .stream = {-16152, 920, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
               NATIVE_ARCADE_STREAM_SELECT_MIN},
    .setup_previous_sector = NATIVE_ARCADE_SETUP_PREVIOUS_SECTOR,
    .setup_sector = NATIVE_ARCADE_SETUP_SECTOR,
    .dynamic = &native_course_arcade_preview_beginner_dynamic,
    .dynamic_identity = NATIVE_ARCADE_BEGINNER_DYNAMIC_IDENTITY,
    .tables = &beginner_arcade_tables,
    .tables_identity = UINT64_C(0xae8012fe85e99871),
    .actor_tables_identity = UINT64_C(0xc1b6a55ebf2554ad),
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
    "ROM-free stream/dynamic evidence and the immutable 13-record dispatcher "
    "descriptor are attached but not production-ticked; no live arcade "
    "objects, dispatcher slots or timers, and no landing table",
    "terrain dynamics frozen at reviewed Beginner B0 (mostly raw -120); "
    "route/goal center, materials/fascia and 0.155 radius are estimates; legacy "
    "motion remains pending live B0-B6 scheduling and an arcade-authored route; "
    "local respawn is active; Beginner has no proxy bars; no live arcade "
    "objects; ROM-free stream/dynamic evidence and the immutable 9-record "
    "dispatcher descriptor are attached but not production-ticked; no "
    "dispatcher slots, timers or landing table",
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
