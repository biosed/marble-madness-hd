#include "levels.h"

#include "native_arcade_dispatch_tables.h"
#include "native_arcade_later_tables.h"
#include "native_arcade_progress.h"
#include "native_arcade_respawn.h"
#include "native_course_arcade_aerial.h"
#include "native_course_arcade_beginner.h"
#include "native_course_arcade_dynamic.h"
#include "native_course_arcade_intermediate.h"
#include "native_course_arcade_practice.h"
#include "native_course_arcade_silly.h"
#include "native_course_arcade_ultimate.h"

static const NativeFinishLine practice_finish_lines[] = {
    {NATIVE_FINISH_AXIS_Y, 1, 16.0f, 18.0f, 20.0f},
    {NATIVE_FINISH_AXIS_Y, -1, 17.25f, 18.0f, 20.0f},
    {NATIVE_FINISH_AXIS_X, 1, 18.0f, 16.0f, 17.0f},
};

static const NativeFinishLine beginner_finish_lines[] = {
    {NATIVE_FINISH_AXIS_Y, 1, 27.25f, 27.5f, 28.5f},
};

static const NativeHazardSpec intermediate_hazards[] = {
    {
        .type = HAZARD_POPUP_BUMPER,
        .home = {5.875f, 6.375f, -0.30f},
        .radius = 0.18f,
        .windup_duration = 0.25f,
        .flight_duration = 0.70f,
        .recover_duration = 0.35f,
        .path_end = {5.875f, 6.375f, 0.35f},
        .hold_duration = 1.10f,
        .impulse = 6.5f,
    },
    {
        .type = HAZARD_MARBLE_MUNCHER,
        .home = {10.125f, 12.375f, -1.75f},
        .radius = 0.18f,
        .activation_radius = 0.65f,
        .chase_radius = 0.85f,
        .hop_distance = 0.24f,
        .hop_height = 0.40f,
        .windup_duration = 0.25f,
        .flight_duration = 0.45f,
        .recover_duration = 0.35f,
        .capture_duration = 0.55f,
    },
    {
        .type = HAZARD_ACID_OOZE,
        .home = {18.625f, 20.625f, -1.97f},
        .radius = 0.18f,
        .windup_duration = 0.50f,
        .flight_duration = 1.20f,
        .recover_duration = 0.45f,
        .capture_duration = 0.50f,
        .path_end = {18.875f, 20.875f, -1.97f},
        .hold_duration = 0.90f,
        .dissolve_duration = 0.30f,
    },
};

static const NativeHazardSpec aerial_hazards[] = {
    {
        .type = HAZARD_POPUP_BUMPER,
        .home = {8.375f, 8.125f, -2.625f},
        .radius = 0.18f,
        .windup_duration = 0.25f,
        .flight_duration = 0.70f,
        .recover_duration = 0.35f,
        .path_end = {8.375f, 8.125f, -1.975f},
        .hold_duration = 1.00f,
        .impulse = 6.5f,
    },
    {
        .type = HAZARD_ACID_OOZE,
        .home = {16.375f, 12.375f, -2.595f},
        .radius = 0.18f,
        .windup_duration = 0.50f,
        .flight_duration = 1.30f,
        .recover_duration = 0.45f,
        .capture_duration = 0.50f,
        .path_end = {17.125f, 13.125f, -2.595f},
        .hold_duration = 0.85f,
        .dissolve_duration = 0.30f,
    },
};

static const NativeHazardSpec silly_hazards[] = {
    {
        .type = HAZARD_MARBLE_MUNCHER,
        .home = {23.875f, 23.125f, -4.3225f},
        .radius = 0.18f,
        .activation_radius = 0.65f,
        .chase_radius = 0.85f,
        .hop_distance = 0.24f,
        .hop_height = 0.40f,
        .windup_duration = 0.25f,
        .flight_duration = 0.45f,
        .recover_duration = 0.35f,
        .capture_duration = 0.55f,
    },
    {
        .type = HAZARD_MARBLE_MUNCHER,
        .home = {13.875f, 11.875f, -1.135f},
        .radius = 0.18f,
        .activation_radius = 0.65f,
        .chase_radius = 0.85f,
        .hop_distance = 0.24f,
        .hop_height = 0.40f,
        .windup_duration = 0.25f,
        .flight_duration = 0.45f,
        .recover_duration = 0.35f,
        .capture_duration = 0.55f,
    },
    {
        .type = HAZARD_MARBLE_MUNCHER,
        .home = {8.625f, 8.375f, -0.26f},
        .radius = 0.18f,
        .activation_radius = 0.65f,
        .chase_radius = 0.85f,
        .hop_distance = 0.24f,
        .hop_height = 0.40f,
        .windup_duration = 0.25f,
        .flight_duration = 0.45f,
        .recover_duration = 0.35f,
        .capture_duration = 0.55f,
    },
};

static const NativeHazardSpec ultimate_hazards[] = {
    {
        .type = HAZARD_ACID_OOZE,
        .home = {12.625f, 9.375f, 0.03f},
        .radius = 0.18f,
        .windup_duration = 0.45f,
        .flight_duration = 1.10f,
        .recover_duration = 0.40f,
        .capture_duration = 0.50f,
        .path_end = {12.875f, 9.375f, 0.03f},
        .hold_duration = 0.80f,
        .dissolve_duration = 0.25f,
    },
    {
        .type = HAZARD_POPUP_BUMPER,
        .home = {19.125f, 18.875f, -1.25f},
        .radius = 0.18f,
        .windup_duration = 0.20f,
        .flight_duration = 0.65f,
        .recover_duration = 0.35f,
        .path_end = {19.125f, 18.875f, -0.68f},
        .hold_duration = 0.90f,
        .impulse = 6.5f,
    },
};

static const NativeLevel arcade_practice_level = {
    .name = "PRACTICE RACE",
    .spawn = {4.375f, 4.375f, 0.0f},
    .goal = {18.875f, 16.375f, -1.359375f},
    .goal_radius = 0.8515625f,
    .time_limit = 60.0f,
    .course = &native_course_arcade_practice,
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
    .dynamic_sidecar = &native_course_arcade_practice_dynamic,
    .has_arcade_race = true,
    .arcade_race = 0,
    .arcade_region = &native_arcade_region_practice,
    .arcade_respawn = &native_arcade_respawn_practice,
    .arcade_dispatcher = &native_arcade_dispatcher_practice,
};

static const NativeLevel arcade_beginner_level = {
    .name = "BEGINNER RACE",
    .spawn = {6.875f, 3.375f, -0.1875f},
    .goal = {27.875f, 27.375f, -8.375f},
    .goal_radius = 0.44921875f,
    .time_limit = 65.0f,
    .course = &native_course_arcade_beginner,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = true,
    .local_respawn_enabled = true,
    .finish_rollthrough_enabled = true,
    .finish_lines = beginner_finish_lines,
    .finish_line_count = sizeof(beginner_finish_lines) /
                         sizeof(beginner_finish_lines[0]),
    .arcade_finish_velocity_x_q19 = 0x18000,
    .arcade_finish_velocity_y_q19 = 0x18000,
    .arcade_finish_body_steps = 24,
    .dynamic_sidecar = &native_course_arcade_beginner_dynamic,
    .has_arcade_race = true,
    .arcade_race = 1,
    .arcade_region = &native_arcade_region_beginner,
    .arcade_respawn = &native_arcade_respawn_beginner,
    .arcade_dispatcher = &native_arcade_dispatcher_beginner,
};

static const NativeLevel arcade_intermediate_level = {
    .name = "INTERMEDIATE RACE",
    .spawn = {5.625f, 2.375f, 0.75f},
    .goal = {23.375f, 25.375f, -8.875f},
    .goal_radius = 0.5f,
    .time_limit = 65.0f,
    .hazards = intermediate_hazards,
    .hazard_count = sizeof(intermediate_hazards) /
                    sizeof(intermediate_hazards[0]),
    .course = &native_course_arcade_intermediate,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = true,
    .local_respawn_enabled = true,
    .finish_rollthrough_enabled = true,
    .arcade_finish_velocity_x_q19 = 0x18000,
    .arcade_finish_velocity_y_q19 = 0x18000,
    .arcade_finish_body_steps = 24,
    .has_arcade_race = true,
    .arcade_race = 2,
    .arcade_region = &native_arcade_region_intermediate,
    .arcade_respawn = &native_arcade_respawn_intermediate,
};

static const NativeLevel arcade_aerial_level = {
    .name = "AERIAL RACE",
    .spawn = {2.625f, 5.875f, -0.03125f},
    .goal = {28.625f, 26.125f, -4.875f},
    .goal_radius = 0.5f,
    .time_limit = 50.0f,
    .hazards = aerial_hazards,
    .hazard_count = sizeof(aerial_hazards) / sizeof(aerial_hazards[0]),
    .course = &native_course_arcade_aerial,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = true,
    .local_respawn_enabled = true,
    .finish_rollthrough_enabled = true,
    .arcade_finish_velocity_x_q19 = 0x18000,
    .arcade_finish_velocity_y_q19 = 0x18000,
    .arcade_finish_body_steps = 24,
    .has_arcade_race = true,
    .arcade_race = 3,
    .arcade_region = &native_arcade_region_aerial,
    .arcade_respawn = &native_arcade_respawn_aerial,
};

static const NativeLevel arcade_silly_level = {
    .name = "SILLY RACE",
    .spawn = {31.375f, 31.125f, -6.75f},
    .goal = {5.125f, 4.625f, -0.5f},
    .goal_radius = 0.5f,
    .time_limit = 55.0f,
    .hazards = silly_hazards,
    .hazard_count = sizeof(silly_hazards) / sizeof(silly_hazards[0]),
    .course = &native_course_arcade_silly,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = true,
    .local_respawn_enabled = true,
    .finish_rollthrough_enabled = true,
    .arcade_finish_velocity_x_q19 = -0x18000,
    .arcade_finish_velocity_y_q19 = -0x18000,
    .arcade_finish_body_steps = 24,
    .has_arcade_race = true,
    .arcade_race = 4,
    .arcade_region = &native_arcade_region_silly,
    .arcade_respawn = &native_arcade_respawn_silly,
};

static const NativeLevel arcade_ultimate_level = {
    .name = "ULTIMATE RACE",
    .spawn = {2.875f, 4.125f, 0.0f},
    .goal = {22.125f, 22.375f, -1.0f},
    .goal_radius = 0.5f,
    .time_limit = 80.0f,
    .hazards = ultimate_hazards,
    .hazard_count = sizeof(ultimate_hazards) / sizeof(ultimate_hazards[0]),
    .course = &native_course_arcade_ultimate,
    .marble_radius = 0.155f,
    .arcade_physics_enabled = true,
    .local_respawn_enabled = true,
    .finish_rollthrough_enabled = true,
    .arcade_finish_velocity_x_q19 = 0x18000,
    .arcade_finish_velocity_y_q19 = 0x18000,
    .arcade_finish_body_steps = 24,
    .dynamic_sidecar = &native_course_arcade_ultimate_dynamic,
    .has_arcade_race = true,
    .arcade_race = 5,
    .arcade_region = &native_arcade_region_ultimate,
    .arcade_respawn = &native_arcade_respawn_ultimate,
};

static const NativeLevel *const arcade_levels[] = {
    &arcade_practice_level,
    &arcade_beginner_level,
    &arcade_intermediate_level,
    &arcade_aerial_level,
    &arcade_silly_level,
    &arcade_ultimate_level,
};

size_t native_level_count(void)
{
    return sizeof(arcade_levels) / sizeof(arcade_levels[0]);
}

const NativeLevel *native_level_by_index(size_t index)
{
    if (index >= native_level_count()) {
        return NULL;
    }
    return arcade_levels[index];
}
