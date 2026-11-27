#include "native_game.h"
#include "native_course.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static Vec3 vec3_add(Vec3 a, Vec3 b)
{
    return (Vec3){a.x + b.x, a.y + b.y, a.z + b.z};
}

static Vec3 vec3_sub(Vec3 a, Vec3 b)
{
    return (Vec3){a.x - b.x, a.y - b.y, a.z - b.z};
}

static Vec3 vec3_scale(Vec3 value, float scale)
{
    return (Vec3){value.x * scale, value.y * scale, value.z * scale};
}

static float vec3_dot(Vec3 a, Vec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static Vec3 vec3_cross(Vec3 a, Vec3 b)
{
    return (Vec3){
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

static float vec3_length(Vec3 value)
{
    return sqrtf(vec3_dot(value, value));
}

static Vec3 vec3_normalize(Vec3 value)
{
    float length = vec3_length(value);
    return length > 0.000001f ? vec3_scale(value, 1.0f / length)
                             : (Vec3){0, 0, 1};
}

static Quaternion quaternion_normalize(Quaternion value)
{
    float length = sqrtf(value.x * value.x + value.y * value.y +
                         value.z * value.z + value.w * value.w);
    if (length <= 0.000001f) return (Quaternion){0, 0, 0, 1};
    return (Quaternion){value.x / length, value.y / length,
                        value.z / length, value.w / length};
}

static Quaternion quaternion_integrate(Quaternion orientation, Vec3 angular,
                                       float dt)
{
    Quaternion derivative = {
        0.5f * ( angular.x * orientation.w + angular.y * orientation.z -
                 angular.z * orientation.y),
        0.5f * (-angular.x * orientation.z + angular.y * orientation.w +
                 angular.z * orientation.x),
        0.5f * ( angular.x * orientation.y - angular.y * orientation.x +
                 angular.z * orientation.w),
        0.5f * (-angular.x * orientation.x - angular.y * orientation.y -
                 angular.z * orientation.z),
    };
    orientation.x += derivative.x * dt;
    orientation.y += derivative.y * dt;
    orientation.z += derivative.z * dt;
    orientation.w += derivative.w * dt;
    return quaternion_normalize(orientation);
}

static Vec3 surface_normal(const CourseSurface *surface)
{
    return vec3_normalize((Vec3){-surface->slope_x, -surface->slope_y, 1.0f});
}

static float surface_signed_distance(const CourseSurface *surface, Vec3 position)
{
    Vec3 normal = surface_normal(surface);
    float height = surface->z + surface->slope_x * (position.x - surface->x0) +
                   surface->slope_y * (position.y - surface->y0);
    Vec3 plane_point = {position.x, position.y, height};
    return vec3_dot(vec3_sub(position, plane_point), normal);
}

static float material_acceleration(SurfaceMaterial material)
{
    return material == SURFACE_ICE ? 13.0f : 22.0f;
}

static float material_rolling_drag(SurfaceMaterial material)
{
    switch (material) {
    case SURFACE_ICE: return 0.08f;
    case SURFACE_RUBBER: return 0.90f;
    case SURFACE_GOAL: return 0.55f;
    case SURFACE_STONE: return 0.42f;
    }
    return 0.42f;
}

static float material_grip(SurfaceMaterial material)
{
    switch (material) {
    case SURFACE_ICE: return 2.5f;
    case SURFACE_RUBBER: return 20.0f;
    case SURFACE_GOAL: return 14.0f;
    case SURFACE_STONE: return 12.0f;
    }
    return 12.0f;
}

static float material_restitution(SurfaceMaterial material)
{
    switch (material) {
    case SURFACE_ICE: return 0.08f;
    case SURFACE_RUBBER: return 0.18f;
    case SURFACE_GOAL: return 0.10f;
    case SURFACE_STONE: return 0.12f;
    }
    return 0.12f;
}

/*
 * The arcade's stun (ROM 0x25C74, 0x25776, 0x18054), confirmed in MAME: severity
 * is abs(saved-grounded-Z - landing-Z) >> 15.  Bytes $56/$57 form the exact
 * rise/fall envelope, including the entry body, and scale input by
 * (31 - $56) / 32 without rotation.  The floating constants below belong only
 * to levels that have not opted into the fixed-point adapter.
 */
static const float dizzy_severity_per_unit = 11.5f;
static const float dizzy_min_drop = 1.4f;
static const float dizzy_max_severity = 62.0f;
/* Only a real fall stuns: flying down a ramp at speed stays close to the course
 * and lands hard, but it's the route, not a mistake. */
static const float real_fall_height = 2.8f;
static const float real_flight_clearance = 3.6f;
static const float shatter_duration = 0.65f;
static const float respawn_cue_duration = 0.45f;
static const float arcade_respawn_cue_duration = 1.6f;
static const float shatter_impact_speed = 14.0f;
static const float shatter_min_downward_speed = 12.0f;
static const float shatter_min_air_time = 0.65f;
static const float arcade_support_drop_raw = 8.0f;
static const float steelie_spawn_x = 22.6f;
static const float steelie_spawn_y = 6.2f;
static const float steelie_wake_delay = 0.55f;
static const float steelie_max_speed = 5.0f;
/* Hit and back off: it charges, bumps once, then regroups instead of pushing. */
static const float steelie_recoil_time = 0.70f;
static const float steelie_recoil_speed = 2.2f;

/*
 * The authored arcade grid is one quarter of a native world unit per cell.
 * The 68010 advances one signed 19-fractional-bit planar body at 30 Hz; the
 * adapter spreads each exact fixed-point displacement across four 120 Hz
 * simulation ticks while retaining the integer body as authoritative state.
 */
static const float arcade_body_seconds = 1.0f / 30.0f;
/* Full keyboard/gamepad deflection represents a fast 32-count body sweep. */
static const float arcade_normalized_input_counts = 32.0f;
static const double arcade_position_units_per_world =
    4.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT);
static const double arcade_velocity_units_per_world_second =
    (double)(UINT32_C(1) << ARCADE_PHYSICS_XY_SHIFT) /
    (0.25 * 30.0);
static const double arcade_z_units_per_world =
    32.0 * (double)(UINT32_C(1) << ARCADE_PHYSICS_Z_SHIFT);
static const double arcade_z_velocity_units_per_world_second =
    arcade_z_units_per_world * (1.0 / 30.0);
static const int32_t arcade_z_origin_q16 = INT32_C(0x40000000);

static int32_t rounded_i32(double value)
{
    if (!isfinite(value)) return 0;
    if (value <= (double)INT32_MIN) return INT32_MIN;
    if (value >= (double)INT32_MAX) return INT32_MAX;
    return (int32_t)llround(value);
}

static int8_t clamped_i8(int32_t value)
{
    if (value < INT8_MIN) return INT8_MIN;
    if (value > INT8_MAX) return INT8_MAX;
    return (int8_t)value;
}

static int16_t signed_high_word(int32_t value)
{
    uint16_t bits = (uint16_t)((uint32_t)value >> 16);
    return bits < UINT16_C(0x8000)
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int16_t arcade_gradient_from_normal(float horizontal, float vertical)
{
    long gradient;
    if (!isfinite(horizontal) || !isfinite(vertical) ||
        !(vertical > 0.000001f)) {
        return 0;
    }
    gradient = lroundf((-horizontal / vertical) * 8.0f);
    if (gradient < INT16_MIN) return INT16_MIN;
    if (gradient > INT16_MAX) return INT16_MAX;
    return (int16_t)gradient;
}

static float arcade_position_to_world(int32_t position)
{
    return (float)((double)position / arcade_position_units_per_world);
}

static float arcade_z_position_to_world(int32_t position)
{
    return (float)((double)position / arcade_z_units_per_world);
}

static float arcade_contact_z_position_to_world(int32_t position)
{
    return (float)(((double)position - (double)arcade_z_origin_q16) /
                   arcade_z_units_per_world);
}

static int32_t arcade_contact_z_from_world(double contact_z)
{
    return rounded_i32((double)arcade_z_origin_q16 +
                       contact_z * arcade_z_units_per_world);
}

static int16_t arcade_q19_to_cell(int32_t value)
{
    const int32_t divisor = INT32_C(1) << 19;
    int32_t cell = value / divisor;
    if (value < 0 && value % divisor != 0) --cell;
    return (int16_t)cell;
}

static bool arcade_stream_spec_for_level(const NativeLevel *level,
                                         NativeArcadeStreamSpec *spec)
{
    if (level == NULL || !level->has_arcade_race || spec == NULL) {
        return false;
    }
    if (level->arcade_race == NATIVE_ARCADE_RACE_PRACTICE) {
        *spec = native_arcade_stream_practice_spec();
        return true;
    }
    if (level->arcade_race == NATIVE_ARCADE_RACE_BEGINNER) {
        *spec = native_arcade_stream_beginner_spec();
        return true;
    }
    return false;
}

static void sync_arcade_vertical_body(NativeGame *game)
{
    if (game->level->course != NULL &&
        native_course_arcade_support_available(game->level->course)) {
        game->arcade_vertical_body.position_z = arcade_contact_z_from_world(
            (double)game->marble_position.z - game->marble_radius);
    } else {
        game->arcade_vertical_body.position_z = rounded_i32(
            (double)game->marble_position.z * arcade_z_units_per_world);
    }
    game->arcade_vertical_body.velocity_z = 0;
    game->arcade_vertical_airborne = false;
}

static void begin_arcade_vertical_airborne(NativeGame *game,
                                           bool preserve_launch_velocity)
{
    if (game->level->course != NULL &&
        native_course_arcade_support_available(game->level->course)) {
        game->arcade_vertical_body.position_z = arcade_contact_z_from_world(
            (double)game->marble_position.z - game->marble_radius);
    } else {
        game->arcade_vertical_body.position_z = rounded_i32(
            (double)game->marble_position.z * arcade_z_units_per_world);
    }
    game->arcade_vertical_body.velocity_z = preserve_launch_velocity
        ? rounded_i32((double)game->marble_velocity.z *
                      arcade_z_velocity_units_per_world_second)
        : 0;
    game->arcade_vertical_airborne = true;
}

static void reset_arcade_planar_body(NativeGame *game)
{
    game->arcade_planar_body = (ArcadePlanarBody){
        rounded_i32((double)game->marble_position.x *
                    arcade_position_units_per_world),
        rounded_i32((double)game->marble_position.y *
                    arcade_position_units_per_world),
        0,
        0,
    };
    game->arcade_body_start_x_q19 =
        game->arcade_planar_body.position_x;
    game->arcade_body_start_y_q19 =
        game->arcade_planar_body.position_y;
    game->arcade_body_time = 0;
    game->arcade_trackball_x = 0;
    game->arcade_trackball_y = 0;
    sync_arcade_vertical_body(game);
    game->arcade_body_start_z_q16 =
        game->arcade_vertical_body.position_z;
    game->arcade_grounded_z_q16 =
        game->arcade_vertical_body.position_z;
    game->arcade_stun = (ArcadeStunState){0};
    game->arcade_support_state = game->grounded
        ? ARCADE_SUPPORT_GROUNDED
        : ARCADE_SUPPORT_AIRBORNE;
    game->arcade_support_saved_mask = 0;
    game->arcade_support_saved_grid_x = 0;
    game->arcade_support_saved_grid_y = 0;
    game->arcade_support_surface_tag = 0;
}

static void sync_arcade_planar_body(NativeGame *game)
{
    game->arcade_planar_body.position_x = rounded_i32(
        (double)game->marble_position.x * arcade_position_units_per_world);
    game->arcade_planar_body.position_y = rounded_i32(
        (double)game->marble_position.y * arcade_position_units_per_world);
    game->arcade_planar_body.velocity_x = rounded_i32(
        (double)game->marble_velocity.x *
        arcade_velocity_units_per_world_second);
    game->arcade_planar_body.velocity_y = rounded_i32(
        (double)game->marble_velocity.y *
        arcade_velocity_units_per_world_second);
}

static void update_arcade_planar_body(NativeGame *game, float dt,
                                      float input_x, float input_y,
                                      bool preserve_launch_velocity)
{
    if (game->arcade_body_time <= 0.000001f) {
        int32_t trackball_x = game->arcade_trackball_x;
        int32_t trackball_y = game->arcade_trackball_y;
        ArcadePlanarStep step = {0};
        float target_x;
        float target_y;
        float target_z;
        game->arcade_body_start_x_q19 =
            game->arcade_planar_body.position_x;
        game->arcade_body_start_y_q19 =
            game->arcade_planar_body.position_y;
        game->arcade_body_start_z_q16 =
            game->arcade_vertical_body.position_z;
        trackball_x += (int32_t)lroundf(
            fmaxf(-1.0f, fminf(1.0f, input_x)) *
            arcade_normalized_input_counts);
        trackball_y -= (int32_t)lroundf(
            fmaxf(-1.0f, fminf(1.0f, input_y)) *
            arcade_normalized_input_counts);
        game->arcade_trackball_x = 0;
        game->arcade_trackball_y = 0;
        step.trackball_x = clamped_i8(trackball_x);
        step.trackball_y = clamped_i8(trackball_y);
        step.input_enabled =
            game->level->arcade_dispatcher == NULL ||
            native_arcade_dispatch_input_enabled(
                (uint8_t)game->arcade_support_state,
                game->arcade_support_surface_tag);
        step.drag_mode = ARCADE_DRAG_DEFAULT;
        if (game->level->arcade_dispatcher != NULL) {
            ArcadeDragMode dispatch_drag = ARCADE_DRAG_DEFAULT;
            if (native_arcade_dispatch_drag(
                    (uint8_t)game->arcade_support_state,
                    game->arcade_support_surface_tag, &dispatch_drag)) {
                step.drag_mode = dispatch_drag;
            }
        }
        if (game->arcade_stun.active) {
            step.player_state = 1;
            step.loss_of_control_counter =
                (int8_t)game->arcade_stun.level;
        }
        if (game->arcade_support_state == ARCADE_SUPPORT_GROUNDED) {
            game->arcade_grounded_z_q16 =
                game->arcade_vertical_body.position_z;
            game->arcade_vertical_body.velocity_z = 0;
            game->arcade_vertical_airborne = false;
        }
        arcade_physics_begin_planar_body(
            &game->arcade_planar_body, &step,
            game->arcade_support_state);
        if (game->mode == GAME_FINISHED &&
            game->arcade_finish_body_steps_remaining > 0) {
            --game->arcade_finish_body_steps_remaining;
        }
        target_x = arcade_position_to_world(
            game->arcade_planar_body.position_x);
        target_y = arcade_position_to_world(
            game->arcade_planar_body.position_y);
        game->marble_velocity.x =
            (target_x - game->marble_position.x) / arcade_body_seconds;
        game->marble_velocity.y =
            (target_y - game->marble_position.y) / arcade_body_seconds;
        if (game->arcade_support_state != ARCADE_SUPPORT_GROUNDED) {
            if (!game->arcade_vertical_airborne) {
                begin_arcade_vertical_airborne(
                    game, preserve_launch_velocity);
            }
            if (game->arcade_support_state == ARCADE_SUPPORT_EDGE) {
                arcade_physics_vertical_edge_step(
                    &game->arcade_vertical_body);
            } else {
                arcade_physics_vertical_air_step(
                    &game->arcade_vertical_body);
            }
            target_z = arcade_z_position_to_world(
                game->arcade_vertical_body.position_z);
            if (game->level->course != NULL &&
                native_course_arcade_support_available(game->level->course)) {
                target_z = arcade_contact_z_position_to_world(
                    game->arcade_vertical_body.position_z) + game->marble_radius;
            }
            game->marble_velocity.z =
                (target_z - game->marble_position.z) /
                arcade_body_seconds;
        }
        game->arcade_body_time += arcade_body_seconds;
    }
    game->arcade_body_time -= dt;
}

static void finish_arcade_planar_body_gradients(
    NativeGame *game, ArcadeSupportState support_state,
    int16_t gradient_x, int16_t gradient_y)
{
    const bool reverse_slope =
        game->level != NULL && game->level->has_arcade_race &&
        game->level->arcade_race == 4u;
    ArcadeDragMode drag_mode = ARCADE_DRAG_DEFAULT;
    bool apply_drag = true;
    ArcadePlanarStep step = {
        .drag_mode = ARCADE_DRAG_DEFAULT,
        .gradient_x = gradient_x,
        .gradient_y = gradient_y,
        .reverse_slope = reverse_slope,
    };
    if (game->level->arcade_dispatcher != NULL) {
        apply_drag = native_arcade_dispatch_drag(
            (uint8_t)support_state, game->arcade_support_surface_tag,
            &drag_mode);
        step.drag_mode = drag_mode;
    }
    if (apply_drag || support_state != ARCADE_SUPPORT_GROUNDED) {
        arcade_physics_finish_planar_body(
            &game->arcade_planar_body, &step, support_state);
    } else {
        arcade_physics_apply_slope(
            &game->arcade_planar_body, gradient_x, gradient_y, reverse_slope);
    }
    game->arcade_support_state = support_state;
    game->grounded = support_state == ARCADE_SUPPORT_GROUNDED;
    game->arcade_vertical_airborne = !game->grounded;
    game->marble_velocity.x = (float)(
        (double)game->arcade_planar_body.velocity_x /
        arcade_velocity_units_per_world_second);
    game->marble_velocity.y = (float)(
        (double)game->arcade_planar_body.velocity_y /
        arcade_velocity_units_per_world_second);
}

static void finish_arcade_planar_body(
    NativeGame *game, const NativeSurfaceSample *sample,
    ArcadeSupportState support_state)
{
    int16_t gradient_x = 0;
    int16_t gradient_y = 0;
    if (support_state == ARCADE_SUPPORT_GROUNDED && sample != NULL) {
        gradient_x = arcade_gradient_from_normal(
            sample->normal.x, sample->normal.z);
        gradient_y = arcade_gradient_from_normal(
            sample->normal.y, sample->normal.z);
    }
    finish_arcade_planar_body_gradients(
        game, support_state, gradient_x, gradient_y);
}

static void update_arcade_stun_presentation(NativeGame *game)
{
    unsigned remaining =
        arcade_physics_stun_visible_bodies(&game->arcade_stun);
    if (remaining == 0) {
        game->dizzy_time = 0;
        game->dizzy_severity = 0;
        return;
    }
    game->dizzy_severity =
        (float)((unsigned)game->arcade_stun.level +
                (unsigned)game->arcade_stun.target);
    game->dizzy_time = (float)remaining / 30.0f;
}

static bool surface_is_safe_checkpoint(const CourseSurface *surface)
{
    const float minimum_deck_span = 4.0f;
    return fabsf(surface->slope_x) < 0.01f &&
           fabsf(surface->slope_y) < 0.01f &&
           surface->x1 - surface->x0 >= minimum_deck_span &&
           surface->y1 - surface->y0 >= minimum_deck_span;
}

static void emit_event(NativeGame *game, NativeGameEventType type, Vec3 position,
                       Vec3 normal, float strength, unsigned surface_index,
                       SurfaceMaterial material)
{
    NativeGameEvent *event;
    if (game->event_count >= NATIVE_GAME_MAX_EVENTS) return;
    event = &game->events[game->event_count++];
    *event = (NativeGameEvent){
        .type = type,
        .position = position,
        .normal = normal,
        .strength = strength,
        .surface_index = surface_index,
        .material = material,
        .actor_index = NATIVE_GAME_NO_ACTOR,
        .hazard_type = HAZARD_MARBLE_MUNCHER,
        .hazard_phase = HAZARD_DORMANT,
    };
}

static void emit_hazard_phase_event(NativeGame *game, size_t index)
{
    const NativeHazardSpec *spec;
    const NativeHazardState *state;
    SurfaceMaterial material;
    NativeGameEvent *event;
    Vec3 direction;

    if (index >= game->hazard_count ||
        game->event_count >= NATIVE_GAME_MAX_EVENTS ||
        game->level->hazards == NULL ||
        index >= game->level->hazard_count) {
        return;
    }
    spec = &game->level->hazards[index];
    state = &game->hazards[index];
    if (game->level->surfaces != NULL &&
        state->surface_index < game->level->surface_count) {
        material = game->level->surfaces[state->surface_index].material;
    } else if (game->level->course != NULL) {
        NativeSurfaceSample sample;
        if (native_level_surface_sample(game->level, NULL, 0,
                                        state->position.x,
                                        state->position.y, &sample)) {
            material = sample.material;
        } else {
            material = SURFACE_STONE;
        }
    } else {
        return;
    }
    direction = vec3_normalize(vec3_sub(state->hop_target, state->position));
    event = &game->events[game->event_count++];
    *event = (NativeGameEvent){
        .type = GAME_EVENT_HAZARD_PHASE,
        .position = state->position,
        .normal = direction,
        .strength = spec->radius,
        .surface_index = state->surface_index,
        .material = material,
        .actor_index = (uint32_t)index,
        .hazard_type = state->type,
        .hazard_phase = state->phase,
    };
}

static const CourseSurface practice_surfaces[] = {
    {0, 0, 8, 6, 14, 0, 0, SURFACE_STONE, {77, 181, 221}},
    {8, 1, 16, 5, 14, -0.50f, 0, SURFACE_STONE, {231, 106, 165}},
    {16, 0, 25, 8, 10, 0, 0, SURFACE_STONE, {236, 171, 73}},
    {18, 8, 23, 16, 10, 0, -0.625f, SURFACE_RUBBER, {112, 208, 146}},
    {14, 16, 25, 23, 5, 0, 0, SURFACE_ICE, {115, 183, 236}},
    {8, 18, 14, 22, 2, 0.50f, 0, SURFACE_STONE, {185, 136, 231}},
    {0, 16, 8, 24, 2, 0, 0, SURFACE_STONE, {238, 117, 94}},
    {1, 24, 7, 32, 2, 0, -0.50f, SURFACE_STONE, {229, 208, 91}},
    {0, 32, 12, 38, -2, 0, 0, SURFACE_GOAL, {102, 224, 170}},
};

static const Bumper practice_bumpers[] = {
    {20.5f, 3.0f, 0.65f, 11.0f, {244, 83, 106}},
    {22.5f, 19.0f, 0.75f, 13.0f, {255, 202, 74}},
    {4.0f, 20.0f, 0.55f, 10.0f, {116, 244, 181}},
};

static const NativeLevel practice_level = {
    "PRACTICE RACE",
    practice_surfaces,
    sizeof(practice_surfaces) / sizeof(practice_surfaces[0]),
    practice_bumpers,
    sizeof(practice_bumpers) / sizeof(practice_bumpers[0]),
    {3.0f, 3.0f, 14.8f},
    {6.0f, 35.0f, -1.2f},
    1.15f,
    75.0f,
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
    false,
    0,
    NULL,
    NULL,
    NULL,
};

const NativeLevel *native_practice_level(void)
{
    return &practice_level;
}

static float surface_height(const CourseSurface *surface, float x, float y)
{
    return surface->z + surface->slope_x * (x - surface->x0) +
           surface->slope_y * (y - surface->y0);
}

static const NativeCourseType *course_type_by_id(
    const NativeCourseAsset *course, uint16_t type_id)
{
    size_t i;
    if (course == NULL) return NULL;
    for (i = 0; i < course->type_count; ++i) {
        if (course->types[i].id == type_id) return &course->types[i];
    }
    return NULL;
}

static SurfaceMaterial course_sample_material(
    const NativeCourseAsset *course, const NativeCourseTopSample *top)
{
    const NativeCourseType *type = course_type_by_id(course, top->type_id);
    if ((top->type_flags & NATIVE_COURSE_TYPE_GOAL) != 0) {
        return SURFACE_GOAL;
    }
    if (type != NULL && type->material_id == 1) return SURFACE_ICE;
    if (type != NULL && type->material_id == 2) return SURFACE_RUBBER;
    return SURFACE_STONE;
}

typedef struct NativeGameCourseOverlays {
    const NativeCourseDynamicSidecar *sidecar;
    NativeCourseCornerOverlay current;
    NativeCourseCornerOverlay previous;
    bool active;
} NativeGameCourseOverlays;

static NativeGameCourseOverlays game_course_overlays(const NativeGame *game)
{
    NativeGameCourseOverlays views = {0};
    const NativeCourseAsset *course;
    const NativeCourseDynamicRuntime *runtime;
    const NativeCourseDynamicSidecar *sidecar;
    if (game == NULL || game->level == NULL || game->level->course == NULL) {
        return views;
    }
    course = game->level->course;
    runtime = &game->course_dynamic;
    sidecar = runtime->sidecar;
    /*
     * sidecar_identity is installed only by native_course_dynamic_setup()
     * after full validation (including every target).  Sidecars/assets are
     * immutable after setup; recheck the semantic token and asset identity
     * here so a retained runtime can never bleed into a different course.
     */
    if (sidecar == NULL || runtime->sidecar_identity == 0 ||
        runtime->sidecar_identity != sidecar->identity ||
        sidecar->asset_content_hash != course->content_hash ||
        sidecar->course_id != course->course_id ||
        sidecar->asset_version_major != course->version_major ||
        sidecar->asset_version_minor != course->version_minor ||
        runtime->owner_count != sidecar->program_count) {
        return views;
    }
    views.sidecar = sidecar;
    views.current = native_course_dynamic_overlay_current(runtime);
    views.previous = native_course_dynamic_overlay_previous(runtime);
    views.active = views.current.identity == sidecar->identity &&
                   views.previous.identity == sidecar->identity;
    return views;
}

static bool course_dynamic_cell_bound(
    const NativeCourseDynamicSidecar *sidecar, NativeFaceRef face)
{
    size_t i;
    if (sidecar == NULL || !native_course_face_ref_valid(face)) return false;
    for (i = 0; i < sidecar->binding_count; ++i) {
        const NativeCourseDynamicCornerBinding *binding =
            &sidecar->bindings[i];
        if (binding->patch_id == face.patch_id &&
            binding->cell_index == face.cell_index) {
            return true;
        }
    }
    return false;
}

static bool course_surface_sample(const NativeLevel *level,
                                  const NativeCourseCornerOverlay *overlay,
                                  float x, float y,
                                  float probe_z, float max_above,
                                  float max_below, NativeFaceRef preferred,
                                  NativeSurfaceSample *sample)
{
    NativeCourseSupportQuery query;
    NativeCourseTopSample top;
    if (level == NULL || level->course == NULL || sample == NULL) return false;
    query = (NativeCourseSupportQuery){
        .x = x,
        .y = y,
        .probe_z = probe_z,
        .max_above = max_above,
        .max_below = max_below,
        .preferred_skin = max_above + 0.06f,
        .preferred = preferred,
        .forbidden_type_flags = 0,
    };
    if (!native_course_find_support_with_overlay(
            level->course, overlay, &query, &top)) {
        return false;
    }
    *sample = (NativeSurfaceSample){
        .height = (float)top.height,
        .normal = {top.normal.x, top.normal.y, top.normal.z},
        .surface_velocity = {0, 0, 0},
        .surface_index = top.region_id,
        .wave_ramp_index = NATIVE_GAME_MAX_WAVE_RAMPS,
        .material = course_sample_material(level->course, &top),
        .type_flags = top.type_flags,
        .cell_flags = top.cell_flags,
        .region_id = top.region_id,
        .course_face = top.ref,
        .dynamic = false,
        .course_asset = true,
    };
    return true;
}

static bool game_course_surface_sample(const NativeGame *game,
                                       bool previous_tick,
                                       float x, float y, float probe_z,
                                       float max_above, float max_below,
                                       NativeFaceRef preferred,
                                       NativeSurfaceSample *sample)
{
    NativeGameCourseOverlays views = game_course_overlays(game);
    const NativeCourseCornerOverlay *selected = NULL;
    if (views.active) {
        selected = previous_tick ? &views.previous : &views.current;
    }
    if (!course_surface_sample(game->level, selected, x, y, probe_z,
                               max_above, max_below, preferred, sample)) {
        return false;
    }
    if (views.active &&
        course_dynamic_cell_bound(views.sidecar, sample->course_face)) {
        NativeCourseTopSample current;
        NativeCourseTopSample previous;
        sample->dynamic = true;
        if (native_course_sample_top_with_overlay(
                game->level->course, &views.current, sample->course_face,
                x, y, &current) &&
            native_course_sample_top_with_overlay(
                game->level->course, &views.previous, sample->course_face,
                x, y, &previous) &&
            native_course_face_ref_compare(current.ref, previous.ref) == 0) {
            sample->surface_velocity.z =
                (float)((current.height - previous.height) * 120.0);
        }
    }
    return true;
}

static bool sample_is_safe_checkpoint(const NativeLevel *level,
                                      const NativeSurfaceSample *sample)
{
    if (sample->course_asset) {
        return (sample->cell_flags &
                (NATIVE_COURSE_CELL_CHECKPOINT_SAFE |
                 NATIVE_COURSE_CELL_RESPAWN_SAFE)) != 0;
    }
    return sample->surface_index < level->surface_count &&
           surface_is_safe_checkpoint(&level->surfaces[sample->surface_index]);
}

static bool local_respawn_position(const NativeGame *game,
                                   const NativeSurfaceSample *sample,
                                   Vec3 *position)
{
    NativeGameCourseOverlays views;
    const NativeCourseCornerOverlay *overlay = NULL;
    NativeCourseFace face;
    double x = 0;
    double y = 0;
    double z = 0;
    size_t vertex;

    if (!game->level->local_respawn_enabled || position == NULL ||
        !sample->course_asset || sample->dynamic ||
        sample->normal.z <= 0.000001f ||
        sample->course_face.face_kind != NATIVE_COURSE_FACE_TOP) {
        return false;
    }
    views = game_course_overlays(game);
    if (views.active) overlay = &views.current;
    if (!native_course_face_from_ref_with_overlay(
            game->level->course, overlay, sample->course_face, &face)) {
        return false;
    }
    for (vertex = 0; vertex < 3; ++vertex) {
        x += native_course_q_to_double(face.vertices_q[vertex].x);
        y += native_course_q_to_double(face.vertices_q[vertex].y);
        z += native_course_q_to_double(face.vertices_q[vertex].z);
    }
    *position = (Vec3){
        (float)(x / 3.0),
        (float)(y / 3.0),
        (float)(z / 3.0) + game->marble_radius / sample->normal.z,
    };
    return true;
}

static bool course_faces_share_cell(NativeFaceRef a, NativeFaceRef b)
{
    return native_course_face_ref_valid(a) &&
           native_course_face_ref_valid(b) &&
           a.patch_id == b.patch_id &&
           a.cell_index == b.cell_index;
}

static SurfaceMaterial game_surface_material(const NativeGame *game)
{
    NativeSurfaceSample sample;
    if (game->level->course != NULL &&
        game_course_surface_sample(
            game, false, game->marble_position.x, game->marble_position.y,
            game->marble_position.z - game->marble_radius,
            game->marble_radius + 0.12f, 256.0f,
            game->current_course_face, &sample)) {
        return sample.material;
    }
    if (game->level->surfaces != NULL &&
        game->current_surface < game->level->surface_count) {
        return game->level->surfaces[game->current_surface].material;
    }
    return SURFACE_STONE;
}

bool native_level_height(const NativeLevel *level, float x, float y,
                         float *height, unsigned *surface_index)
{
    bool found = false;
    float best = -1000000.0f;
    size_t i;
    if (level != NULL && level->course != NULL) {
        NativeSurfaceSample sample;
        float top = native_course_q_to_float(level->course->bounds_max_z_q);
        float bottom = native_course_q_to_float(level->course->bounds_min_z_q);
        if (!course_surface_sample(level, NULL, x, y, top + 1.0f, 0.0f,
                                   fmaxf(1.0f, top - bottom + 2.0f),
                                   native_course_invalid_face_ref(),
                                   &sample)) {
            return false;
        }
        if (height != NULL) *height = sample.height;
        if (surface_index != NULL) *surface_index = sample.surface_index;
        return true;
    }
    if (level == NULL || level->surfaces == NULL) return false;
    for (i = 0; i < level->surface_count; ++i) {
        const CourseSurface *surface = &level->surfaces[i];
        float candidate;
        if (x < surface->x0 - 0.001f || x > surface->x1 + 0.001f ||
            y < surface->y0 - 0.001f || y > surface->y1 + 0.001f) {
            continue;
        }
        candidate = surface_height(surface, x, y);
        if (!found || candidate > best) {
            best = candidate;
            if (surface_index != NULL) {
                *surface_index = (unsigned)i;
            }
            found = true;
        }
    }
    if (found && height != NULL) {
        *height = best;
    }
    return found;
}

static bool wave_ramp_spec_valid(const NativeLevel *level,
                                 const NativeWaveRampSpec *spec)
{
    const float pi = 3.14159265358979323846f;
    const CourseSurface *owner;
    bool along_x;
    float along_span;
    float cross_span;
    float max_along_slope;
    float max_cross_slope;
    float max_vertical_speed;
    if (level == NULL || spec == NULL ||
        spec->owner_surface_index >= level->surface_count ||
        !isfinite(spec->x0) || !isfinite(spec->y0) ||
        !isfinite(spec->x1) || !isfinite(spec->y1) ||
        !isfinite(spec->blend_width) || !isfinite(spec->amplitude) ||
        !isfinite(spec->launch_threshold) ||
        !isfinite(spec->launch_speed) || !isfinite(spec->cell_size) ||
        spec->x1 <= spec->x0 ||
        spec->y1 <= spec->y0 || spec->direction < WAVE_POS_X ||
        spec->direction > WAVE_NEG_Y || spec->blend_width <= 0 ||
        spec->amplitude <= 0 || spec->amplitude > 0.75f ||
        spec->period_ticks < 60 || spec->launch_threshold <= 0 ||
        spec->launch_speed <= 0 || spec->launch_speed > 4.0f ||
        spec->cell_size < 0.10f || spec->cell_size > 1.0f) {
        return false;
    }
    owner = &level->surfaces[spec->owner_surface_index];
    if (spec->x0 < owner->x0 || spec->x1 > owner->x1 ||
        spec->y0 < owner->y0 || spec->y1 > owner->y1) {
        return false;
    }
    along_x = spec->direction == WAVE_POS_X ||
              spec->direction == WAVE_NEG_X;
    along_span = along_x ? spec->x1 - spec->x0 : spec->y1 - spec->y0;
    cross_span = along_x ? spec->y1 - spec->y0 : spec->x1 - spec->x0;
    if (along_span < 4.0f || spec->blend_width < spec->cell_size ||
        cross_span - spec->blend_width * 2 < 1.5f ||
        fabsf(along_span / spec->cell_size -
              roundf(along_span / spec->cell_size)) > 0.0001f ||
        fabsf(cross_span / spec->cell_size -
              roundf(cross_span / spec->cell_size)) > 0.0001f) {
        return false;
    }
    max_along_slope =
        fabsf(along_x ? owner->slope_x : owner->slope_y) +
        spec->amplitude * 3 * pi / along_span;
    max_cross_slope =
        fabsf(along_x ? owner->slope_y : owner->slope_x) +
        spec->amplitude * 1.5f / spec->blend_width;
    if (!isfinite(max_along_slope) || !isfinite(max_cross_slope) ||
        hypotf(max_along_slope, max_cross_slope) > 1.5f) {
        return false;
    }
    max_vertical_speed = spec->amplitude * 2 * pi * 120.0f /
                         (float)spec->period_ticks;
    return isfinite(max_vertical_speed) && max_vertical_speed <= 2.0f &&
           spec->launch_threshold <= max_vertical_speed;
}

static void smoothstep_sample(float t, float *value, float *derivative)
{
    if (t <= 0) {
        *value = 0;
        *derivative = 0;
    } else if (t >= 1) {
        *value = 1;
        *derivative = 0;
    } else {
        *value = t * t * (3 - 2 * t);
        *derivative = 6 * t * (1 - t);
    }
}

bool native_wave_ramp_sample(const NativeLevel *level,
                             const NativeWaveRampSpec *spec, double tick,
                             float x, float y, NativeSurfaceSample *sample)
{
    const float pi = 3.14159265358979323846f;
    const CourseSurface *owner;
    bool along_x;
    bool positive;
    float along;
    float along0;
    float along1;
    float cross;
    float cross0;
    float cross1;
    float u;
    float signed_u;
    float envelope;
    float envelope_derivative;
    float left;
    float left_derivative;
    float right;
    float right_derivative;
    float cross_envelope;
    float cross_derivative;
    float theta;
    float sine;
    float cosine;
    float delta;
    float along_slope;
    float cross_slope;
    float slope_x;
    float slope_y;
    float wrapped_tick;
    if (sample == NULL || !isfinite(tick) ||
        !wave_ramp_spec_valid(level, spec) || x < spec->x0 || x > spec->x1 ||
        y < spec->y0 || y > spec->y1) {
        return false;
    }

    owner = &level->surfaces[spec->owner_surface_index];
    along_x = spec->direction == WAVE_POS_X ||
              spec->direction == WAVE_NEG_X;
    positive = spec->direction == WAVE_POS_X ||
               spec->direction == WAVE_POS_Y;
    along = along_x ? x : y;
    along0 = along_x ? spec->x0 : spec->y0;
    along1 = along_x ? spec->x1 : spec->y1;
    cross = along_x ? y : x;
    cross0 = along_x ? spec->y0 : spec->x0;
    cross1 = along_x ? spec->y1 : spec->x1;
    u = (along - along0) / (along1 - along0);
    signed_u = positive ? u : 1 - u;
    envelope = sinf(pi * u);
    envelope *= envelope;
    envelope_derivative = pi * sinf(2 * pi * u) / (along1 - along0);

    smoothstep_sample((cross - cross0) / spec->blend_width,
                      &left, &left_derivative);
    smoothstep_sample((cross1 - cross) / spec->blend_width,
                      &right, &right_derivative);
    left_derivative /= spec->blend_width;
    right_derivative /= -spec->blend_width;
    cross_envelope = left * right;
    cross_derivative = left_derivative * right + left * right_derivative;
    wrapped_tick = (float)fmod(tick, (double)spec->period_ticks);
    if (wrapped_tick < 0) wrapped_tick += (float)spec->period_ticks;
    theta = 2 * pi *
            (signed_u - wrapped_tick / (float)spec->period_ticks);
    sine = sinf(theta);
    cosine = cosf(theta);
    delta = spec->amplitude * cross_envelope * envelope * sine;
    along_slope = spec->amplitude * cross_envelope *
                  (envelope_derivative * sine +
                   envelope * cosine * 2 * pi *
                       (positive ? 1 : -1) / (along1 - along0));
    cross_slope = spec->amplitude * cross_derivative * envelope * sine;
    slope_x = owner->slope_x + (along_x ? along_slope : cross_slope);
    slope_y = owner->slope_y + (along_x ? cross_slope : along_slope);

    *sample = (NativeSurfaceSample){
        .height = surface_height(owner, x, y) + delta,
        .normal = vec3_normalize((Vec3){-slope_x, -slope_y, 1}),
        .surface_velocity = {
            0,
            0,
            -spec->amplitude * cross_envelope * envelope * cosine *
                2 * pi * 120.0f / (float)spec->period_ticks,
        },
        .surface_index = spec->owner_surface_index,
        .wave_ramp_index = NATIVE_GAME_MAX_WAVE_RAMPS,
        .material = owner->material,
        .dynamic = true,
    };
    return true;
}

bool native_level_surface_sample(const NativeLevel *level,
                                 const NativeWaveRampState *wave_ramps,
                                 size_t wave_ramp_count, float x, float y,
                                 NativeSurfaceSample *sample)
{
    float height;
    unsigned surface_index;
    size_t count;
    if (sample == NULL || level == NULL) return false;
    if (level->course != NULL) {
        float top = native_course_q_to_float(level->course->bounds_max_z_q);
        float bottom = native_course_q_to_float(level->course->bounds_min_z_q);
        return course_surface_sample(level, NULL, x, y, top + 1.0f, 0.0f,
                                     fmaxf(1.0f, top - bottom + 2.0f),
                                     native_course_invalid_face_ref(),
                                     sample);
    }
    if (sample == NULL ||
        !native_level_height(level, x, y, &height, &surface_index)) {
        return false;
    }
    *sample = (NativeSurfaceSample){
        .height = height,
        .normal = surface_normal(&level->surfaces[surface_index]),
        .surface_velocity = {0, 0, 0},
        .surface_index = surface_index,
        .wave_ramp_index = NATIVE_GAME_MAX_WAVE_RAMPS,
        .material = level->surfaces[surface_index].material,
        .dynamic = false,
    };
    if (wave_ramps == NULL || level->wave_ramps == NULL) return true;
    count = wave_ramp_count < level->wave_ramp_count
                ? wave_ramp_count : level->wave_ramp_count;
    for (size_t i = 0; i < count; ++i) {
        NativeSurfaceSample dynamic_sample;
        if (wave_ramps[i].active &&
            level->wave_ramps[i].owner_surface_index == surface_index &&
            native_wave_ramp_sample(level, &level->wave_ramps[i],
                                    (double)wave_ramps[i].tick, x, y,
                                    &dynamic_sample)) {
            dynamic_sample.wave_ramp_index = (unsigned)i;
            *sample = dynamic_sample;
            break;
        }
    }
    return true;
}

static bool native_game_surface_sample(const NativeGame *game,
                                       bool previous_tick, float x, float y,
                                       NativeSurfaceSample *sample)
{
    NativeWaveRampState states[NATIVE_GAME_MAX_WAVE_RAMPS];
    if (game->level->course != NULL) {
        float probe_z = game->marble_position.z - game->marble_radius;
        float top = native_course_q_to_float(game->level->course->bounds_max_z_q);
        float bottom = native_course_q_to_float(game->level->course->bounds_min_z_q);
        return game_course_surface_sample(
            game, previous_tick, x, y, probe_z,
            game->marble_radius + 0.12f,
            fmaxf(2.0f, top - bottom + 2.0f),
            game->current_course_face, sample);
    }
    if (!previous_tick) {
        return native_level_surface_sample(
            game->level, game->wave_ramps, game->wave_ramp_count, x, y, sample);
    }
    memcpy(states, game->wave_ramps, sizeof(states));
    for (size_t i = 0; i < game->wave_ramp_count; ++i) {
        states[i].tick = states[i].previous_tick;
    }
    return native_level_surface_sample(game->level, states,
                                       game->wave_ramp_count, x, y, sample);
}

bool native_game_surface_sample_at(const NativeGame *game, bool previous_tick,
                                   float x, float y,
                                   NativeSurfaceSample *sample)
{
    if (game == NULL || game->level == NULL || sample == NULL) return false;
    return native_game_surface_sample(game, previous_tick, x, y, sample);
}

static void reset_wave_ramps(NativeGame *game)
{
    if (game->level->arcade_physics_enabled) {
        game->wave_ramp_count = 0;
        memset(game->wave_ramps, 0, sizeof(game->wave_ramps));
        return;
    }
    game->wave_ramp_count = game->level->wave_ramps != NULL
                                ? game->level->wave_ramp_count
                                : 0;
    if (game->wave_ramp_count > NATIVE_GAME_MAX_WAVE_RAMPS) {
        game->wave_ramp_count = NATIVE_GAME_MAX_WAVE_RAMPS;
    }
    memset(game->wave_ramps, 0, sizeof(game->wave_ramps));
    for (size_t i = 0; i < game->wave_ramp_count; ++i) {
        game->wave_ramps[i].active =
            wave_ramp_spec_valid(game->level, &game->level->wave_ramps[i]);
    }
}

static void update_wave_ramps(NativeGame *game)
{
    if (game->respawn_cue_time > 0) return;
    for (size_t i = 0; i < game->wave_ramp_count; ++i) {
        NativeWaveRampState *state = &game->wave_ramps[i];
        if (!state->active) continue;
        ++state->tick;
        if (state->launch_cooldown_ticks > 0) {
            --state->launch_cooldown_ticks;
        }
    }
}

static void reset_steelie(NativeGame *game)
{
    float ground = 0;
    unsigned surface = 0;
    game->steelie_active = !game->level->arcade_physics_enabled &&
                           game->level == native_practice_level();
    game->steelie_chasing = false;
    game->steelie_grounded = game->steelie_active;
    game->steelie_touching_player = false;
    game->steelie_radius = 0.72f;
    game->steelie_fall_time = 0;
    game->steelie_wake_time = steelie_wake_delay;
    game->steelie_recoil = 0;
    game->steelie_velocity = (Vec3){0, 0, 0};
    game->steelie_angular_velocity = (Vec3){0, 0, 0};
    game->steelie_orientation = (Quaternion){0, 0, 0, 1};
    game->previous_steelie_orientation = game->steelie_orientation;
    game->steelie_position = game->steelie_active
                                 ? (Vec3){steelie_spawn_x, steelie_spawn_y, 0}
                                 : (Vec3){0, 0, 0};
    if (game->steelie_active &&
        native_level_height(game->level, steelie_spawn_x, steelie_spawn_y,
                            &ground, &surface)) {
        Vec3 normal = surface_normal(&game->level->surfaces[surface]);
        game->steelie_position.z = ground + game->steelie_radius / normal.z;
        game->steelie_surface = surface;
    } else {
        game->steelie_surface = 0;
    }
    game->previous_steelie_position = game->steelie_position;
    game->steelie2_active = false;
    game->steelie2_position = (Vec3){0, 0, 0};
    game->previous_steelie2_position = (Vec3){0, 0, 0};
    game->steelie2_radius = 0.155f;
}

static bool hazard_surface_height(const NativeLevel *level,
                                  unsigned surface_index,
                                  float x, float y, float *height)
{
    if (level->course != NULL) {
        return native_level_height(level, x, y, height, NULL);
    }
    if (surface_index >= level->surface_count) return false;
    *height = surface_height(&level->surfaces[surface_index], x, y);
    return true;
}

static void reset_hazards(NativeGame *game)
{
    size_t i;
    const bool allow_hazards =
        !game->level->arcade_physics_enabled || game->level->has_arcade_race;
    game->hazard_count = (allow_hazards && game->level->hazards != NULL)
                             ? game->level->hazard_count
                             : 0;
    if (game->hazard_count > NATIVE_GAME_MAX_HAZARDS) {
        game->hazard_count = NATIVE_GAME_MAX_HAZARDS;
    }
    memset(game->hazards, 0, sizeof(game->hazards));
    for (i = 0; i < game->hazard_count; ++i) {
        const NativeHazardSpec *spec = &game->level->hazards[i];
        NativeHazardState *state = &game->hazards[i];
        float home_ground = 0.0f;
        float path_ground = 0.0f;
        bool valid_surface =
            game->level->course != NULL
                ? native_level_height(game->level, spec->home.x, spec->home.y,
                                      &home_ground, NULL)
                : spec->surface_index < game->level->surface_count;
        state->type = spec->type;
        state->phase = HAZARD_DORMANT;
        state->surface_index = spec->surface_index;
        state->active = valid_surface &&
                        isfinite(spec->home.x) && isfinite(spec->home.y) &&
                        isfinite(spec->home.z) &&
                        isfinite(spec->radius) && spec->radius > 0 &&
                        isfinite(spec->capture_duration);
        if (state->active && spec->type == HAZARD_MARBLE_MUNCHER) {
            state->active = spec->capture_duration > 0 &&
                            isfinite(spec->activation_radius) &&
                            spec->activation_radius > 0 &&
                            isfinite(spec->chase_radius) &&
                            spec->chase_radius > 0 &&
                            isfinite(spec->hop_distance) &&
                            spec->hop_distance > 0 &&
                            isfinite(spec->hop_height) && spec->hop_height >= 0 &&
                            isfinite(spec->windup_duration) &&
                            spec->windup_duration > 0 &&
                            isfinite(spec->flight_duration) &&
                            spec->flight_duration > 0 &&
                            isfinite(spec->recover_duration) &&
                            spec->recover_duration > 0;
        } else if (state->active && spec->type == HAZARD_ACID_OOZE) {
            state->active = isfinite(spec->path_end.x) &&
                            isfinite(spec->path_end.y) &&
                            isfinite(spec->path_end.z) &&
                            spec->capture_duration > 0 &&
                            isfinite(spec->hold_duration) &&
                            spec->hold_duration > 0 &&
                            isfinite(spec->windup_duration) &&
                            spec->windup_duration > 0 &&
                            isfinite(spec->dissolve_duration) &&
                            spec->dissolve_duration > 0 &&
                            isfinite(spec->flight_duration) &&
                            spec->flight_duration > 0 &&
                            isfinite(spec->recover_duration) &&
                            spec->recover_duration > 0;
        } else if (state->active && spec->type == HAZARD_POPUP_BUMPER) {
            state->active = isfinite(spec->path_end.x) &&
                            isfinite(spec->path_end.y) &&
                            isfinite(spec->path_end.z) &&
                            isfinite(spec->path_end.z - spec->home.z) &&
                            isfinite(spec->hold_duration) &&
                            spec->hold_duration > 0 &&
                            isfinite(spec->windup_duration) &&
                            spec->windup_duration > 0 &&
                            isfinite(spec->flight_duration) &&
                            spec->flight_duration > 0 &&
                            isfinite(spec->recover_duration) &&
                            spec->recover_duration > 0 &&
                            isfinite(spec->impulse) && spec->impulse > 0 &&
                            fabsf(spec->path_end.x - spec->home.x) <= 0.0001f &&
                            fabsf(spec->path_end.y - spec->home.y) <= 0.0001f &&
                            spec->path_end.z > spec->home.z;
        } else {
            state->active = false;
        }
        state->position = spec->home;
        if (state->active && game->level->course == NULL) {
            const CourseSurface *surface =
                &game->level->surfaces[state->surface_index];
            float margin = spec->radius + 0.15f;
            state->active = state->position.x >= surface->x0 + margin &&
                            state->position.x <= surface->x1 - margin &&
                            state->position.y >= surface->y0 + margin &&
                            state->position.y <= surface->y1 - margin;
            if (state->active && (spec->type == HAZARD_ACID_OOZE ||
                                  spec->type == HAZARD_POPUP_BUMPER)) {
                state->active = spec->path_end.x >= surface->x0 + margin &&
                                spec->path_end.x <= surface->x1 - margin &&
                                spec->path_end.y >= surface->y0 + margin &&
                                spec->path_end.y <= surface->y1 - margin;
            }
            home_ground = surface_height(
                surface, state->position.x, state->position.y);
            path_ground = surface_height(
                surface, spec->path_end.x, spec->path_end.y);
        } else if (state->active && (spec->type == HAZARD_ACID_OOZE ||
                                     spec->type == HAZARD_POPUP_BUMPER)) {
            state->active = native_level_height(
                game->level, spec->path_end.x, spec->path_end.y,
                &path_ground, NULL);
        }
        if (state->active && spec->type == HAZARD_POPUP_BUMPER) {
            state->active = state->position.z + spec->radius <=
                                home_ground + 0.001f &&
                            spec->path_end.z - spec->radius >=
                                path_ground - 0.001f;
        }
        if (state->active) {
            if (spec->type == HAZARD_ACID_OOZE) {
                state->position.z = home_ground + 0.03f;
            } else if (spec->type == HAZARD_MARBLE_MUNCHER) {
                state->position.z = home_ground + spec->radius;
            }
        }
        state->previous_position = state->position;
        state->hop_start = state->position;
        state->hop_target = state->position;
        if (state->active && (spec->type == HAZARD_ACID_OOZE ||
                              spec->type == HAZARD_POPUP_BUMPER)) {
            state->hop_target = spec->path_end;
            if (spec->type == HAZARD_ACID_OOZE) {
                state->hop_target.z = path_ground + 0.03f;
            }
        }
        state->effective_radius = state->active ? spec->radius : 0;
    }
    game->hazard_capture_time = 0;
    game->hazard_capture_duration = 0;
    game->hazard_capture_start = game->marble_position;
    game->capturing_hazard = NATIVE_GAME_MAX_HAZARDS;
    game->player_captured = false;
}

static void build_arcade_stream_players(
    const NativeGame *game,
    NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT])
{
    int32_t pos_x_q19 = game->level->arcade_physics_enabled
                            ? game->arcade_planar_body.position_x
                            : rounded_i32((double)game->marble_position.x *
                                          arcade_position_units_per_world);
    int32_t pos_y_q19 = game->level->arcade_physics_enabled
                            ? game->arcade_planar_body.position_y
                            : rounded_i32((double)game->marble_position.y *
                                          arcade_position_units_per_world);
    int32_t pos_z_q16 = game->level->arcade_physics_enabled
                            ? game->arcade_vertical_body.position_z
                            : arcade_contact_z_from_world(
                                  (double)game->marble_position.z -
                                  game->marble_radius);
    memset(players, 0, sizeof(*players) * NATIVE_ARCADE_STREAM_PLAYER_COUNT);
    players[0].present = true;
    players[0].active_byte =
        (game->shatter_time <= 0.0f && !game->player_captured &&
         game->respawn_cue_time <= 0.0f)
            ? 1u
            : 0u;
    players[0].state_byte =
        game->arcade_player_state != 0
            ? game->arcade_player_state
            : (game->arcade_stun.active ? NATIVE_ARCADE_MARBLE_RECOVERING
                                        : NATIVE_ARCADE_MARBLE_NORMAL);
    players[0].x_high = signed_high_word(pos_x_q19);
    players[0].y_high = signed_high_word(pos_y_q19);
    players[0].z_high = signed_high_word(pos_z_q16);
    players[0].velocity_x_q19 = game->arcade_planar_body.velocity_x;
}

static NativeCourseDynamicInput arcade_dynamic_input_from_game(
    const NativeGame *game, const NativeArcadeStreamPlan *plan)
{
    NativeCourseDynamicInput input = {0};
    if (plan != NULL && plan->prepared) {
        input.player_x[0] = plan->output.player_cell_x[0];
        input.player_y[0] = plan->output.player_cell_y[0];
        input.player_position_valid[0] = plan->output.player_position_valid[0];
        input.stream_position = plan->output.stream_position;
        input.stream_position_valid = plan->output.stream_position_valid;
        return input;
    }
    input.player_x[0] = arcade_q19_to_cell(
        rounded_i32((double)game->marble_position.x *
                    arcade_position_units_per_world));
    input.player_y[0] = arcade_q19_to_cell(
        rounded_i32((double)game->marble_position.y *
                    arcade_position_units_per_world));
    input.player_position_valid[0] =
        game->shatter_time <= 0.0f && !game->player_captured &&
        game->respawn_cue_time <= 0.0f;
    return input;
}

static int32_t game_arcade_ground_q16(void *context, int32_t x_q19, int32_t y_q19)
{
    const NativeGame *game = context;
    NativeSurfaceSample sample;
    float x = arcade_position_to_world(x_q19);
    float y = arcade_position_to_world(y_q19);
    if (game == NULL || game->level == NULL) return 0;
    if (game->level->course != NULL) {
        float top = native_course_q_to_float(game->level->course->bounds_max_z_q);
        float bottom = native_course_q_to_float(game->level->course->bounds_min_z_q);
        if (game_course_surface_sample(
                game, false, x, y, top + 1.0f, 0.0f,
                fmaxf(2.0f, top - bottom + 4.0f),
                native_course_invalid_face_ref(), &sample)) {
            return arcade_contact_z_from_world(sample.height);
        }
        return 0;
    }
    if (native_level_surface_sample(game->level, NULL, 0, x, y, &sample)) {
        return arcade_contact_z_from_world(sample.height);
    }
    return 0;
}

static NativeArcadeBody player_body_from_game(const NativeGame *game)
{
    uint8_t state = game->arcade_player_state;
    if (state == 0 && game->arcade_stun.active) {
        state = NATIVE_ARCADE_MARBLE_RECOVERING;
    }
    return (NativeArcadeBody){
        .velocity_x = game->arcade_planar_body.velocity_x,
        .velocity_y = game->arcade_planar_body.velocity_y,
        .velocity_z = game->arcade_vertical_body.velocity_z,
        .x = game->arcade_planar_body.position_x,
        .y = game->arcade_planar_body.position_y,
        .z = game->arcade_vertical_body.position_z,
        .previous_x = game->arcade_body_start_x_q19,
        .previous_y = game->arcade_body_start_y_q19,
        .previous_z = game->arcade_body_start_z_q16,
        .last_ground_z = game->arcade_grounded_z_q16,
        .active = (game->respawn_cue_time <= 0.0f &&
                   game->shatter_time <= 0.0f &&
                   !game->player_captured)
                      ? NATIVE_ARCADE_BODY_LIVE
                      : NATIVE_ARCADE_BODY_ABSENT,
        .index = 0,
        .state = state,
        .layer = game->arcade_progress.live_layer,
        .support = (uint8_t)game->arcade_support_state,
        .counter_56 = game->arcade_stun.active
                          ? (int8_t)game->arcade_stun.level
                          : 0,
        .counter_57 = game->arcade_stun.active
                          ? (int8_t)game->arcade_stun.target
                          : 0,
        .surface_tag = game->arcade_support_surface_tag,
    };
}

static void sync_arcade_actors_presentation(NativeGame *game)
{
    if (game->level == NULL || !game->level->has_arcade_race ||
        game->level->arcade_race > NATIVE_ARCADE_RACE_BEGINNER) {
        return;
    }
    {
        const NativeArcadeSteelie *s0 = &game->arcade_actors.steelies[0];
        bool prev_active = game->steelie_active;
        game->steelie_active = s0->body.active != NATIVE_ARCADE_BODY_ABSENT;
        game->steelie_radius = 0.155f;
        if (game->steelie_active) {
            Vec3 pos = {
                arcade_position_to_world(s0->body.x),
                arcade_position_to_world(s0->body.y),
                arcade_contact_z_position_to_world(s0->body.z) + 0.155f,
            };
            game->steelie_position = pos;
            if (!prev_active) {
                game->previous_steelie_position = pos;
            }
            game->steelie_velocity = (Vec3){
                (float)((double)s0->body.velocity_x /
                        arcade_velocity_units_per_world_second),
                (float)((double)s0->body.velocity_y /
                        arcade_velocity_units_per_world_second),
                (float)((double)s0->body.velocity_z /
                        arcade_z_velocity_units_per_world_second),
            };
            game->steelie_chasing =
                s0->body.state == NATIVE_ARCADE_STEELIE_CHASE ||
                s0->body.state == NATIVE_ARCADE_STEELIE_SEEK;
            game->steelie_grounded =
                s0->body.support == NATIVE_ARCADE_SUPPORT_GROUNDED;
        }
    }
    {
        const NativeArcadeSteelie *s1 = &game->arcade_actors.steelies[1];
        bool prev_active = game->steelie2_active;
        game->steelie2_active = s1->body.active != NATIVE_ARCADE_BODY_ABSENT;
        game->steelie2_radius = 0.155f;
        if (game->steelie2_active) {
            Vec3 pos = {
                arcade_position_to_world(s1->body.x),
                arcade_position_to_world(s1->body.y),
                arcade_contact_z_position_to_world(s1->body.z) + 0.155f,
            };
            game->steelie2_position = pos;
            if (!prev_active) {
                game->previous_steelie2_position = pos;
            }
        }
    }
    if (game->level->hazards == NULL) {
        size_t i;
        game->hazard_count = NATIVE_ARCADE_SLINKY_SLOTS;
        for (i = 0; i < NATIVE_ARCADE_SLINKY_SLOTS; ++i) {
            const NativeArcadeSlinky *sl = &game->arcade_actors.slinkies[i];
            NativeHazardState *hs = &game->hazards[i];
            bool was_active = hs->active;
            hs->type = HAZARD_MARBLE_MUNCHER;
            hs->active = sl->active != 0;
            hs->effective_radius = 0.22f;
            if (hs->active) {
                Vec3 pos = {
                    arcade_position_to_world(sl->x),
                    arcade_position_to_world(sl->y),
                    arcade_contact_z_position_to_world(sl->z) + 0.22f,
                };
                hs->position = pos;
                if (!was_active) {
                    hs->previous_position = pos;
                }
                hs->hop_start = pos;
                hs->hop_target = (Vec3){
                    pos.x + (float)sl->velocity_x /
                                (float)arcade_velocity_units_per_world_second *
                                0.15f,
                    pos.y + (float)sl->velocity_y /
                                (float)arcade_velocity_units_per_world_second *
                                0.15f,
                    pos.z,
                };
                if (sl->state == NATIVE_ARCADE_SLINKY_LUNGE) {
                    hs->phase = HAZARD_AIRBORNE;
                } else if (sl->state == NATIVE_ARCADE_SLINKY_SWALLOW) {
                    hs->phase = HAZARD_CAPTURE;
                } else if (sl->state == NATIVE_ARCADE_SLINKY_RECOIL ||
                           sl->state == NATIVE_ARCADE_SLINKY_PUSHED) {
                    hs->phase = HAZARD_RECOVER;
                } else {
                    hs->phase = HAZARD_DORMANT;
                }
            }
        }
    }
}

static void setup_arcade_level_systems(NativeGame *game, bool carry_advance)
{
    NativeArcadeStreamSpec stream_spec;
    bool has_stream = arcade_stream_spec_for_level(game->level, &stream_spec);

    if (!carry_advance) {
        native_arcade_progress_power_on(&game->arcade_progress);
        native_arcade_stream_power_on(&game->arcade_stream);
        native_arcade_dispatch_timers_power_on(&game->arcade_dispatch_timers);
        game->arcade_stream_frame_counter = 0;
    } else {
        native_arcade_dispatch_timer_write(
            &game->arcade_dispatch_timers,
            NATIVE_ARCADE_DISPATCH_TIMER_PLAYER, 0, 0);
        native_arcade_dispatch_timer_write(
            &game->arcade_dispatch_timers,
            NATIVE_ARCADE_DISPATCH_TIMER_STEELIE, 0, 0);
        native_arcade_dispatch_timer_write(
            &game->arcade_dispatch_timers,
            NATIVE_ARCADE_DISPATCH_TIMER_STEELIE, 1, 0);
    }
    native_arcade_progress_setup(&game->arcade_progress);
    native_arcade_player_lifecycle_init(&game->arcade_lifecycle);
    game->arcade_player_state = 0;
    game->arcade_silly_catapult_cooldown = 0;
    game->arcade_intermediate_warp_hold = 0;
    game->arcade_region_finished = false;
    game->marble_hidden = false;

    if (has_stream) {
        native_arcade_stream_setup(
            &game->arcade_stream, &stream_spec, stream_spec.axis_min,
            carry_advance ? NATIVE_ARCADE_STREAM_CARRY_COUNTER
                          : NATIVE_ARCADE_STREAM_CLEAR_COUNTER);
    }
    if (game->level->has_arcade_race &&
        game->level->dynamic_sidecar != NULL && game->level->course != NULL) {
        NativeCourseDynamicInput setup_input = {0};
        if (!carry_advance && game->level->has_arcade_race &&
            game->level->arcade_race == NATIVE_ARCADE_RACE_BEGINNER &&
            game->level->dynamic_sidecar->program_count > 0 &&
            game->level->dynamic_sidecar->programs[0].state_count > 0 &&
            game->level->dynamic_sidecar->programs[0].states[0].span_count > 0) {
            const NativeCourseDynamicWordSpan *span =
                &game->level->dynamic_sidecar->programs[0].states[0].spans[0];
            uint16_t k;
            for (k = 0;
                 k < span->word_count &&
                 span->first_word + k < NATIVE_COURSE_DYNAMIC_WORD_COUNT;
                 ++k) {
                uint16_t word = span->words[k];
                game->course_dynamic.words[span->first_word + k] = word;
                game->course_dynamic.previous_words[span->first_word + k] =
                    word;
            }
        }
        setup_input.player_x[0] = arcade_q19_to_cell(rounded_i32(
            (double)game->level->spawn.x * arcade_position_units_per_world));
        setup_input.player_y[0] = arcade_q19_to_cell(rounded_i32(
            (double)game->level->spawn.y * arcade_position_units_per_world));
        setup_input.player_position_valid[0] = true;
        setup_input.stream_position = 0;
        setup_input.stream_position_valid = has_stream;
        native_course_dynamic_setup(&game->course_dynamic, game->level->course,
                                    game->level->dynamic_sidecar, setup_input);
    }
    if (game->level->has_arcade_race &&
        game->level->arcade_race <= NATIVE_ARCADE_RACE_BEGINNER) {
        NativeArcadeActorEvents actor_events = {0};
        native_arcade_actors_init(&game->arcade_actors, game->level->arcade_race,
                                  game_arcade_ground_q16, game);
        if (game->level->arcade_dispatcher != NULL) {
            native_arcade_dispatch_slots_setup(&game->arcade_dispatch_slots,
                                               game->level->arcade_dispatcher);
        }
        native_arcade_actors_stream(&game->arcade_actors, -2, 0, &actor_events);
    }
}

static void native_game_start_with_carry_internal(NativeGame *game,
                                                  float carried_time,
                                                  bool carry_advance)
{
    float ground;
    unsigned surface = 0;
    NativeSurfaceSample start_sample;
    bool has_start_sample;
    if (!isfinite(carried_time) || carried_time < 0) carried_time = 0;
    game->mode = GAME_PLAYING;
    game->marble_position = game->level->spawn;
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->marble_angular_velocity = (Vec3){0, 0, 0};
    game->marble_orientation = (Quaternion){0, 0, 0, 1};
    game->previous_marble_orientation = game->marble_orientation;
    game->checkpoint = game->level->spawn;
    game->local_respawn_candidate = game->level->spawn;
    game->local_respawn_previous = game->level->spawn;
    game->current_course_face = native_course_invalid_face_ref();
    game->checkpoint_course_face = native_course_invalid_face_ref();
    game->local_respawn_candidate_face =
        native_course_invalid_face_ref();
    game->local_respawn_previous_face =
        native_course_invalid_face_ref();
    game->time_carried = carried_time;
    game->time_bonus = fmaxf(0, game->level->time_limit);
    game->time_remaining = game->time_carried + game->time_bonus;
    game->elapsed = 0;
    game->countdown_time = 3.0f;
    game->race_start_cue_time = 0;
    game->respawn_cue_time = 0;
    game->dizzy_time = 0;
    game->dizzy_severity = 0;
    game->shatter_time = 0;
    game->shatter_position = game->marble_position;
    game->fall_time = 0;
    game->finish_time = 0;
    game->arcade_finish_body_steps_remaining = 0;
    game->arcade_bonus_score = 0;
    game->falls = 0;
    game->event_count = 0;
    game->grounded = true;
    setup_arcade_level_systems(game, carry_advance);
    if (game->level->course != NULL) {
        float top = native_course_q_to_float(
            game->level->course->bounds_max_z_q);
        float bottom = native_course_q_to_float(
            game->level->course->bounds_min_z_q);
        has_start_sample = game_course_surface_sample(
            game, false, game->marble_position.x, game->marble_position.y,
            game->marble_position.z - game->marble_radius,
            game->marble_radius + 0.12f,
            fmaxf(2.0f, top - bottom + 2.0f),
            native_course_invalid_face_ref(), &start_sample);
    } else {
        has_start_sample = native_level_surface_sample(
            game->level, NULL, 0, game->marble_position.x,
            game->marble_position.y, &start_sample);
    }
    if (has_start_sample) {
        ground = start_sample.height;
        surface = start_sample.surface_index;
        game->marble_position.z = ground +
                                  game->marble_radius / start_sample.normal.z;
        game->current_surface = surface;
        if (start_sample.course_asset) {
            game->current_course_face = start_sample.course_face;
            game->checkpoint_course_face = start_sample.course_face;
        }
        game->checkpoint = game->marble_position;
        if (local_respawn_position(
                game, &start_sample, &game->local_respawn_candidate)) {
            game->local_respawn_candidate_face = start_sample.course_face;
            game->local_respawn_previous = game->local_respawn_candidate;
            game->local_respawn_previous_face = start_sample.course_face;
        }
    } else {
        game->grounded = false;
    }
    game->camera_x = game->marble_position.x;
    game->camera_y = game->marble_position.y;
    reset_arcade_planar_body(game);
    if (game->level->has_arcade_race) {
        NativeArcadeStreamSpec spec;
        native_arcade_progress_save_if_safe(
            &game->arcade_progress, 0, 0,
            game->arcade_planar_body.position_x,
            game->arcade_planar_body.position_y,
            game->arcade_vertical_body.position_z);
        if (arcade_stream_spec_for_level(game->level, &spec)) {
            NativeArcadeStreamPlayer sp[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
            build_arcade_stream_players(game, sp);
            native_arcade_stream_refresh_projections(&game->arcade_stream, sp);
        }
    }
    reset_steelie(game);
    reset_hazards(game);
    sync_arcade_actors_presentation(game);
    reset_wave_ramps(game);
}

void native_game_start_with_carry(NativeGame *game, float carried_time)
{
    native_game_start_with_carry_internal(game, carried_time, false);
}

void native_game_start(NativeGame *game)
{
    native_game_start_with_carry_internal(game, 0, false);
}

void native_game_init(NativeGame *game, const NativeLevel *level)
{
    memset(game, 0, sizeof(*game));
    native_course_dynamic_power_on(&game->course_dynamic);
    game->level = level;
    game->marble_radius = isfinite(level->marble_radius) &&
                                  level->marble_radius > 0.0f
                              ? level->marble_radius
                              : 0.72f;
    game->mode = GAME_TITLE;
    game->marble_position = level->spawn;
    game->previous_marble_position = game->marble_position;
    game->marble_orientation = (Quaternion){0, 0, 0, 1};
    game->previous_marble_orientation = game->marble_orientation;
    game->checkpoint = level->spawn;
    game->local_respawn_candidate = level->spawn;
    game->local_respawn_previous = level->spawn;
    game->current_course_face = native_course_invalid_face_ref();
    game->checkpoint_course_face = native_course_invalid_face_ref();
    game->local_respawn_candidate_face =
        native_course_invalid_face_ref();
    game->local_respawn_previous_face =
        native_course_invalid_face_ref();
    game->camera_x = level->spawn.x;
    game->camera_y = level->spawn.y;
    setup_arcade_level_systems(game, false);
    reset_arcade_planar_body(game);
    reset_steelie(game);
    reset_hazards(game);
    sync_arcade_actors_presentation(game);
    reset_wave_ramps(game);
}

bool native_game_advance_level(NativeGame *game, const NativeLevel *next_level)
{
    float carried_time;
    uint16_t dynamic_words[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
    uint64_t dynamic_generation;
    uint64_t dynamic_geometry_epoch;
    NativeArcadeProgress saved_progress;
    NativeArcadeStreamController saved_stream;
    uint32_t saved_stream_counter;
    if (game->mode != GAME_FINISHED || next_level == NULL) return false;
    carried_time = game->time_remaining;
    memcpy(dynamic_words, game->course_dynamic.words, sizeof(dynamic_words));
    dynamic_generation = game->course_dynamic.generation;
    dynamic_geometry_epoch = game->course_dynamic.geometry_epoch;
    saved_progress = game->arcade_progress;
    saved_stream = game->arcade_stream;
    saved_stream_counter = game->arcade_stream_frame_counter;
    native_game_init(game, next_level);
    memcpy(game->course_dynamic.words, dynamic_words, sizeof(dynamic_words));
    memcpy(game->course_dynamic.previous_words, dynamic_words,
           sizeof(dynamic_words));
    game->course_dynamic.generation = dynamic_generation;
    game->course_dynamic.previous_generation = dynamic_generation;
    game->course_dynamic.geometry_epoch = dynamic_geometry_epoch;
    game->course_dynamic.previous_geometry_epoch = dynamic_geometry_epoch;
    game->arcade_progress = saved_progress;
    game->arcade_stream = saved_stream;
    game->arcade_stream_frame_counter = saved_stream_counter;
    native_game_start_with_carry_internal(game, carried_time, true);
    return true;
}

static void respawn(NativeGame *game, bool emit_fall)
{
    unsigned checkpoint_surface = game->current_surface;
    NativeSurfaceSample checkpoint_sample;
    NativeGameCourseOverlays views = game_course_overlays(game);
    bool resample_dynamic_checkpoint =
        views.active && course_dynamic_cell_bound(
                            views.sidecar, game->checkpoint_course_face);
    float ref_x = game->checkpoint.x;
    float ref_y = game->checkpoint.y;
    float ref_z = game->checkpoint.z - game->marble_radius;
    NativeArcadeRespawnOccupancy r_occ = {
        .player_count = 1,
        .self_index = 0,
    };
    bool has_r_occ = false;
    if (emit_fall) {
        emit_event(game, GAME_EVENT_FALL, game->marble_position,
                   (Vec3){0, 0, 1}, game->fall_time,
                   game->current_surface, game_surface_material(game));
    }
    if (game->level->arcade_respawn != NULL && game->level->course != NULL) {
        NativeArcadeRespawnQuery rq = {
            .saved_cell_x = game->arcade_progress.saved_cell_x,
            .saved_cell_y = game->arcade_progress.saved_cell_y,
            .saved_layer = game->arcade_progress.saved_layer,
        };
        NativeArcadeRespawnTarget target = {0};
        if (game->level->has_arcade_race &&
            game->level->arcade_race <= NATIVE_ARCADE_RACE_BEGINNER) {
            NativeArcadeBody player_body = player_body_from_game(game);
            NativeArcadeOccupancySnapshot snap;
            player_body.active = NATIVE_ARCADE_BODY_ABSENT;
            if (native_arcade_occupancy_capture(
                    &player_body, 1, &game->arcade_actors, &snap)) {
                native_arcade_occupancy_respawn_view(&snap, 0, &r_occ);
                has_r_occ = true;
            }
        }
        if (game->level->arcade_physics_enabled) {
            float saved_x = ((float)game->arcade_progress.saved_cell_x + 0.5f) * 0.25f;
            float saved_y = ((float)game->arcade_progress.saved_cell_y + 0.5f) * 0.25f;
            float saved_z = arcade_contact_z_position_to_world(
                game->arcade_progress.saved_z_q16);
            if (hypotf(saved_x - ref_x, saved_y - ref_y) > 2.50f ||
                fabsf(saved_z - ref_z) > 1.75f) {
                NativeSurfaceSample saved_sample = {0};
                if (game_course_surface_sample(
                        game, false, saved_x, saved_y, saved_z, 0.75f, 256.0f,
                        native_course_invalid_face_ref(), &saved_sample) &&
                    fabsf(saved_sample.height - saved_z) <= 0.50f) {
                    game->checkpoint = (Vec3){
                        saved_x,
                        saved_y,
                        saved_sample.height +
                            game->marble_radius / saved_sample.normal.z,
                    };
                    game->checkpoint_course_face = saved_sample.course_face;
                    resample_dynamic_checkpoint = false;
                    ref_x = saved_x;
                    ref_y = saved_y;
                    ref_z = saved_sample.height;
                }
            }
        }
        if (native_arcade_respawn_select(
                game->level->arcade_respawn->bytes,
                game->level->arcade_respawn->byte_count,
                &rq, &r_occ, &target) &&
            target.source == NATIVE_ARCADE_RESPAWN_NEAREST) {
            float tx = arcade_position_to_world(target.position_x);
            float ty = arcade_position_to_world(target.position_y);
            float dx = tx - ref_x;
            float dy = ty - ref_y;
            float dist = sqrtf(dx * dx + dy * dy);
            float dir = (game->level->has_arcade_race &&
                         game->level->arcade_race == 4u) ? -1.0f : 1.0f;
            float fwd = (dx + dy) * dir;
            NativeSurfaceSample target_sample = {0};
            if (dist <= 2.00f && fwd <= 0.50f &&
                game_course_surface_sample(
                    game, false, tx, ty, ref_z, 3.5f, 256.0f,
                    native_course_invalid_face_ref(), &target_sample) &&
                fabsf(target_sample.height - ref_z) <= 1.75f) {
                float hint_z = arcade_contact_z_position_to_world(
                    game->arcade_progress.saved_z_q16);
                game->checkpoint = (Vec3){tx, ty, hint_z + game->marble_radius};
                game->checkpoint_course_face = native_course_invalid_face_ref();
                native_arcade_progress_place(&game->arcade_progress, target.layer);
                resample_dynamic_checkpoint = false;
            }
        }
        if (has_r_occ && game->level->local_respawn_enabled) {
            int16_t cp_wx = signed_high_word(
                (int32_t)llround((double)game->checkpoint.x *
                                 arcade_position_units_per_world));
            int16_t cp_wy = signed_high_word(
                (int32_t)llround((double)game->checkpoint.y *
                                 arcade_position_units_per_world));
            if (native_arcade_respawn_occupied(
                    &r_occ, cp_wx, cp_wy,
                    NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS)) {
                int16_t alt_wx = signed_high_word(
                    (int32_t)llround((double)game->local_respawn_candidate.x *
                                     arcade_position_units_per_world));
                int16_t alt_wy = signed_high_word(
                    (int32_t)llround((double)game->local_respawn_candidate.y *
                                     arcade_position_units_per_world));
                float adx = game->local_respawn_candidate.x - ref_x;
                float ady = game->local_respawn_candidate.y - ref_y;
                if (sqrtf(adx * adx + ady * ady) <= 2.00f &&
                    fabsf((game->local_respawn_candidate.z -
                           game->marble_radius) - ref_z) <= 1.75f &&
                    !native_arcade_respawn_occupied(
                        &r_occ, alt_wx, alt_wy,
                        NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS)) {
                    game->checkpoint = game->local_respawn_candidate;
                    game->checkpoint_course_face =
                        game->local_respawn_candidate_face;
                }
            }
        }
    }
    game->marble_position = game->checkpoint;
    game->previous_marble_position = game->checkpoint;
    if (game->level->course != NULL &&
        game_course_surface_sample(
            game, false, game->checkpoint.x, game->checkpoint.y,
            game->checkpoint.z - game->marble_radius,
            resample_dynamic_checkpoint
                ? 256.0f : (game->level->arcade_respawn != NULL ? 16.0f : game->marble_radius + 0.12f),
            256.0f,
            game->checkpoint_course_face, &checkpoint_sample)) {
        if ((resample_dynamic_checkpoint &&
             native_course_face_ref_compare(
                 checkpoint_sample.course_face,
                 game->checkpoint_course_face) == 0) ||
            game->level->arcade_respawn != NULL) {
            float current_z = checkpoint_sample.height +
                              game->marble_radius /
                                  checkpoint_sample.normal.z;
            game->marble_position.z = current_z;
            game->previous_marble_position.z = current_z;
            if (game->level->arcade_respawn != NULL) {
                game->checkpoint = game->marble_position;
            }
        }
        game->current_surface = checkpoint_sample.surface_index;
        game->current_course_face = checkpoint_sample.course_face;
        game->checkpoint_course_face = checkpoint_sample.course_face;
    } else if (game->level->course == NULL &&
               native_level_height(game->level,
                                   game->checkpoint.x,
                                   game->checkpoint.y,
                                   NULL,
                                   &checkpoint_surface)) {
        game->current_surface = checkpoint_surface;
        game->current_course_face = native_course_invalid_face_ref();
    } else {
        game->current_course_face = native_course_invalid_face_ref();
    }
    if (game->level->local_respawn_enabled) {
        game->local_respawn_candidate = game->marble_position;
        game->local_respawn_candidate_face = game->current_course_face;
        game->local_respawn_previous = game->marble_position;
        game->local_respawn_previous_face = game->current_course_face;
    }
    game->marble_velocity = (Vec3){0, 0, 0};
    game->marble_angular_velocity = (Vec3){0, 0, 0};
    game->grounded = true;
    reset_arcade_planar_body(game);
    if (game->level->arcade_respawn != NULL &&
        game->level->arcade_physics_enabled) {
        native_arcade_progress_save_if_safe(
            &game->arcade_progress, 0u,
            (uint8_t)game->arcade_support_state,
            game->arcade_planar_body.position_x,
            game->arcade_planar_body.position_y,
            game->arcade_vertical_body.position_z);
    }
    game->dizzy_time = 0;
    game->dizzy_severity = 0;
    game->shatter_time = 0;
    game->fall_time = 0;
    game->arcade_player_state = 0;
    game->arcade_intermediate_warp_hold = 0;
    game->marble_hidden = false;
    game->arcade_region_finished = false;
    native_arcade_dispatch_timer_write(
        &game->arcade_dispatch_timers,
        NATIVE_ARCADE_DISPATCH_TIMER_PLAYER, 0, 0);
    game->respawn_cue_time = game->level->arcade_physics_enabled
                                 ? arcade_respawn_cue_duration
                                 : respawn_cue_duration;
    if (!game->level->has_arcade_race) {
        reset_steelie(game);
        reset_hazards(game);
    } else {
        game->player_captured = false;
        game->hazard_capture_time = 0;
        game->capturing_hazard = NATIVE_GAME_MAX_HAZARDS;
        for (size_t hi = 0; hi < game->hazard_count; ++hi) {
            if (game->hazards[hi].phase == HAZARD_CAPTURE) {
                game->hazards[hi].phase = HAZARD_RECOVER;
                game->hazards[hi].phase_time = 0;
            }
        }
    }
    reset_wave_ramps(game);
    ++game->falls;
}

static void advance_race_clock(NativeGame *game, float dt)
{
    game->time_remaining -= dt;
    game->elapsed += dt;
    if (game->time_remaining <= 0) {
        game->time_remaining = 0;
        game->mode = GAME_TIME_UP;
    }
}

static Vec3 hazard_hop_target(const NativeGame *game, size_t index,
                              Vec3 desired)
{
    const NativeHazardSpec *spec = &game->level->hazards[index];
    const NativeHazardState *state = &game->hazards[index];
    float dx;
    float dy;
    float distance;
    float ground = desired.z;
    if (game->level->course != NULL) {
        Vec3 clamped = desired;
        float home_z = spec->home.z;
        hazard_surface_height(game->level, state->surface_index,
                              spec->home.x, spec->home.y, &home_z);
        dx = desired.x - state->position.x;
        dy = desired.y - state->position.y;
        distance = hypotf(dx, dy);
        if (distance > spec->hop_distance && distance > 0.0001f) {
            clamped.x = state->position.x + dx / distance * spec->hop_distance;
            clamped.y = state->position.y + dy / distance * spec->hop_distance;
        }
        dx = clamped.x - spec->home.x;
        dy = clamped.y - spec->home.y;
        distance = hypotf(dx, dy);
        if (distance > 0.45f && distance > 0.0001f) {
            clamped.x = spec->home.x + dx / distance * 0.45f;
            clamped.y = spec->home.y + dy / distance * 0.45f;
        }
        if (native_level_height(game->level, clamped.x, clamped.y,
                                &ground, NULL) &&
            fabsf(ground - home_z) <= 0.15f) {
            clamped.z = ground + spec->radius;
            return clamped;
        }
        return (Vec3){spec->home.x, spec->home.y, home_z + spec->radius};
    } else {
        const CourseSurface *surface =
            &game->level->surfaces[state->surface_index];
        float margin = spec->radius + 0.15f;
        desired.x = fmaxf(surface->x0 + margin,
                          fminf(surface->x1 - margin, desired.x));
        desired.y = fmaxf(surface->y0 + margin,
                          fminf(surface->y1 - margin, desired.y));
        dx = desired.x - state->position.x;
        dy = desired.y - state->position.y;
        distance = hypotf(dx, dy);
        if (distance > spec->hop_distance && distance > 0.0001f) {
            desired.x = state->position.x + dx / distance * spec->hop_distance;
            desired.y = state->position.y + dy / distance * spec->hop_distance;
        }
        desired.x = fmaxf(surface->x0 + margin,
                          fminf(surface->x1 - margin, desired.x));
        desired.y = fmaxf(surface->y0 + margin,
                          fminf(surface->y1 - margin, desired.y));
        desired.z = surface_height(surface, desired.x, desired.y) + spec->radius;
        return desired;
    }
}

static bool hazard_on_same_deck(const NativeGame *game,
                                  const NativeHazardState *state)
{
    if (!game->grounded) return false;
    if (game->level->course != NULL) {
        return fabsf(game->marble_position.z - state->position.z) <= 0.65f;
    }
    return game->current_surface == state->surface_index;
}

static bool hazard_player_in_range(const NativeGame *game, size_t index,
                                   float range)
{
    const NativeHazardState *state = &game->hazards[index];
    float dx;
    float dy;
    if (!hazard_on_same_deck(game, state)) {
        return false;
    }
    dx = game->marble_position.x - state->position.x;
    dy = game->marble_position.y - state->position.y;
    return dx * dx + dy * dy <= range * range;
}

static void begin_hazard_windup(NativeGame *game, size_t index,
                                bool target_player)
{
    NativeHazardState *state = &game->hazards[index];
    const NativeHazardSpec *spec = &game->level->hazards[index];
    Vec3 desired = spec->home;
    if (target_player) {
        desired = vec3_add(game->marble_position,
                           vec3_scale(game->marble_velocity, 0.12f));
    }
    state->phase = HAZARD_WINDUP;
    state->phase_time = 0;
    state->hop_start = state->position;
    state->hop_target = hazard_hop_target(game, index, desired);
    emit_hazard_phase_event(game, index);
}

static void begin_hazard_capture(NativeGame *game, size_t index)
{
    const NativeHazardSpec *spec = &game->level->hazards[index];
    NativeHazardState *state = &game->hazards[index];
    state->phase = HAZARD_CAPTURE;
    state->phase_time = 0;
    game->player_captured = true;
    game->capturing_hazard = (unsigned)index;
    game->hazard_capture_duration = spec->capture_duration;
    game->hazard_capture_time = spec->capture_duration;
    game->hazard_capture_start = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->marble_angular_velocity = (Vec3){0, 0, 0};
    game->grounded = false;
    game->dizzy_time = 0;
    game->fall_time = 0;
    emit_hazard_phase_event(game, index);
}

static bool update_marble_muncher(NativeGame *game, size_t index, float dt)
{
    const float transition_epsilon = 0.00001f;
    const NativeHazardSpec *spec = &game->level->hazards[index];
    NativeHazardState *state = &game->hazards[index];
    if (!state->active || state->phase == HAZARD_CAPTURE) return false;

    switch (state->phase) {
    case HAZARD_DORMANT:
        if (hazard_player_in_range(game, index, spec->activation_radius)) {
            begin_hazard_windup(game, index, true);
        }
        break;
    case HAZARD_WINDUP:
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->windup_duration) {
            state->phase = HAZARD_AIRBORNE;
            state->phase_time = 0;
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_AIRBORNE: {
        float t;
        float smooth;
        float dx;
        float dy;
        state->phase_time += dt;
        t = fminf(1.0f, state->phase_time / spec->flight_duration);
        smooth = t * t * (3.0f - 2.0f * t);
        state->position.x = state->hop_start.x +
                            (state->hop_target.x - state->hop_start.x) * smooth;
        state->position.y = state->hop_start.y +
                            (state->hop_target.y - state->hop_start.y) * smooth;
        state->position.z = state->hop_start.z +
                            (state->hop_target.z - state->hop_start.z) * smooth +
                            sinf(3.14159265358979323846f * t) * spec->hop_height;
        dx = game->marble_position.x - state->position.x;
        dy = game->marble_position.y - state->position.y;
        {
            float capture_xy =
                fmaxf(0.30f, (spec->radius + game->marble_radius) * 0.90f);
            if (t >= 0.5f && hazard_on_same_deck(game, state) &&
                dx * dx + dy * dy <= capture_xy * capture_xy &&
                fabsf(game->marble_position.z - state->position.z) <= 0.60f) {
                begin_hazard_capture(game, index);
                return true;
            }
        }
        if (state->phase_time + transition_epsilon >= spec->flight_duration) {
            state->position = state->hop_target;
            state->phase = HAZARD_RECOVER;
            state->phase_time = 0;
            emit_hazard_phase_event(game, index);
        }
        break;
    }
    case HAZARD_RECOVER:
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->recover_duration) {
            float home_dx = state->position.x - spec->home.x;
            float home_dy = state->position.y - spec->home.y;
            if (hazard_player_in_range(game, index, spec->chase_radius)) {
                begin_hazard_windup(game, index, true);
            } else if (home_dx * home_dx + home_dy * home_dy > 0.01f) {
                begin_hazard_windup(game, index, false);
            } else {
                state->phase = HAZARD_DORMANT;
                state->phase_time = 0;
                emit_hazard_phase_event(game, index);
            }
        }
        break;
    case HAZARD_CAPTURE:
    case HAZARD_DISSOLVE:
    case HAZARD_MOVING:
        break;
    }
    return false;
}

static float acid_ooze_effective_radius(const NativeHazardSpec *spec,
                                        const NativeHazardState *state)
{
    float t;
    switch (state->phase) {
    case HAZARD_DISSOLVE:
        t = fminf(1.0f, state->phase_time / spec->dissolve_duration);
        return spec->radius * (1.0f - 0.5f * t);
    case HAZARD_MOVING:
        return spec->radius * 0.5f;
    case HAZARD_RECOVER:
        t = fminf(1.0f, state->phase_time / spec->recover_duration);
        return spec->radius * (0.5f + 0.5f * t);
    case HAZARD_DORMANT:
    case HAZARD_WINDUP:
    case HAZARD_AIRBORNE:
    case HAZARD_CAPTURE:
        return spec->radius;
    }
    return spec->radius;
}

static bool update_acid_ooze(NativeGame *game, size_t index, float dt)
{
    const float transition_epsilon = 0.00001f;
    const NativeHazardSpec *spec = &game->level->hazards[index];
    NativeHazardState *state = &game->hazards[index];
    float effective_radius;
    float dx;
    float dy;
    if (!state->active || state->phase == HAZARD_CAPTURE) return false;

    switch (state->phase) {
    case HAZARD_DORMANT:
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->hold_duration) {
            state->phase = HAZARD_WINDUP;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->hold_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_WINDUP:
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->windup_duration) {
            state->phase = HAZARD_DISSOLVE;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->windup_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_DISSOLVE:
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->dissolve_duration) {
            state->phase = HAZARD_MOVING;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->dissolve_duration);
            state->hop_start = state->position;
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_MOVING: {
        float t;
        float smooth;
        state->phase_time += dt;
        t = fminf(1.0f, state->phase_time / spec->flight_duration);
        smooth = t * t * (3.0f - 2.0f * t);
        state->position.x = state->hop_start.x +
                            (state->hop_target.x - state->hop_start.x) * smooth;
        state->position.y = state->hop_start.y +
                            (state->hop_target.y - state->hop_start.y) * smooth;
        state->position.z = state->hop_start.z +
                            (state->hop_target.z - state->hop_start.z) * smooth;
        if (state->phase_time + transition_epsilon >= spec->flight_duration) {
            state->position = state->hop_target;
            state->phase = HAZARD_RECOVER;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->flight_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    }
    case HAZARD_RECOVER:
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->recover_duration) {
            Vec3 return_target = state->hop_start;
            state->hop_start = state->position;
            state->hop_target = return_target;
            state->phase = HAZARD_DORMANT;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->recover_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_AIRBORNE:
    case HAZARD_CAPTURE:
        break;
    }

    effective_radius = acid_ooze_effective_radius(spec, state);
    state->effective_radius = effective_radius;
    dx = game->marble_position.x - state->position.x;
    dy = game->marble_position.y - state->position.y;
    if (hazard_on_same_deck(game, state) &&
        dx * dx + dy * dy <=
            (effective_radius + game->marble_radius) *
                (effective_radius + game->marble_radius)) {
        begin_hazard_capture(game, index);
        return true;
    }
    return false;
}

static void update_popup_bumper(NativeGame *game, size_t index, float dt)
{
    const float transition_epsilon = 0.00001f;
    const NativeHazardSpec *spec = &game->level->hazards[index];
    NativeHazardState *state = &game->hazards[index];
    float t;
    float smooth;
    float dx;
    float dy;
    float dz;
    float distance_squared;
    float minimum;
    float rearm_distance;
    if (!state->active) return;

    switch (state->phase) {
    case HAZARD_DORMANT:
        state->position = spec->home;
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->hold_duration) {
            state->phase = HAZARD_WINDUP;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->hold_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_WINDUP:
        state->phase_time += dt;
        t = fminf(1, state->phase_time / spec->windup_duration);
        smooth = t * t * (3 - 2 * t);
        state->position = vec3_add(
            spec->home,
            vec3_scale(vec3_sub(spec->path_end, spec->home), smooth));
        if (state->phase_time + transition_epsilon >= spec->windup_duration) {
            state->position = spec->path_end;
            state->phase = HAZARD_MOVING;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->windup_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_MOVING:
        state->position = spec->path_end;
        state->phase_time += dt;
        if (state->phase_time + transition_epsilon >= spec->flight_duration) {
            state->phase = HAZARD_RECOVER;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->flight_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_RECOVER:
        state->phase_time += dt;
        t = fminf(1, state->phase_time / spec->recover_duration);
        smooth = t * t * (3 - 2 * t);
        state->position = vec3_add(
            spec->path_end,
            vec3_scale(vec3_sub(spec->home, spec->path_end), smooth));
        if (state->phase_time + transition_epsilon >= spec->recover_duration) {
            state->position = spec->home;
            state->phase = HAZARD_DORMANT;
            state->phase_time =
                fmaxf(0, state->phase_time - spec->recover_duration);
            emit_hazard_phase_event(game, index);
        }
        break;
    case HAZARD_AIRBORNE:
    case HAZARD_CAPTURE:
    case HAZARD_DISSOLVE:
        break;
    }

    state->effective_radius = spec->radius;
    if (state->phase != HAZARD_MOVING) {
        state->touching_player = false;
        return;
    }

    dx = game->marble_position.x - state->position.x;
    dy = game->marble_position.y - state->position.y;
    dz = game->marble_position.z - state->position.z;
    distance_squared = dx * dx + dy * dy + dz * dz;
    minimum = game->marble_radius + spec->radius;
    rearm_distance = minimum + 0.08f;
    if (distance_squared > rearm_distance * rearm_distance) {
        state->touching_player = false;
    }
    if (!hazard_on_same_deck(game, state) ||
        distance_squared >= minimum * minimum) {
        return;
    }

    {
        Vec3 normal = {0, 0, 1};
        float distance = 0;
        float penetration;
        float normal_speed;
        float kick;
        if (distance_squared > 0.000001f) {
            distance = sqrtf(distance_squared);
            normal = (Vec3){dx / distance, dy / distance, dz / distance};
        }
        penetration = minimum - distance + 0.002f;
        game->marble_position = vec3_add(
            game->marble_position, vec3_scale(normal, penetration));
        if (!state->touching_player) {
            normal_speed = vec3_dot(game->marble_velocity, normal);
            kick = fmaxf(0, spec->impulse * 0.5f - normal_speed);
            game->marble_velocity = vec3_add(
                game->marble_velocity, vec3_scale(normal, kick));
            if (game->level->arcade_physics_enabled) {
                game->arcade_planar_body.position_x = rounded_i32(
                    (double)game->marble_position.x *
                    arcade_position_units_per_world);
                game->arcade_planar_body.position_y = rounded_i32(
                    (double)game->marble_position.y *
                    arcade_position_units_per_world);
                game->arcade_planar_body.velocity_x = rounded_i32(
                    (double)game->marble_velocity.x *
                    arcade_velocity_units_per_world_second);
                game->arcade_planar_body.velocity_y = rounded_i32(
                    (double)game->marble_velocity.y *
                    arcade_velocity_units_per_world_second);
                if (game->marble_velocity.z > 0.45f) {
                    game->arcade_vertical_body.position_z =
                        arcade_contact_z_from_world(
                            (double)game->marble_position.z -
                            game->marble_radius);
                    game->arcade_vertical_body.velocity_z = rounded_i32(
                        (double)game->marble_velocity.z *
                        arcade_z_velocity_units_per_world_second);
                    game->arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
                    game->arcade_vertical_airborne = true;
                    game->grounded = false;
                }
            }
            emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
                       normal, kick, state->surface_index,
                       game_surface_material(game));
            state->touching_player = true;
            if (game->marble_velocity.z > 0.45f) {
                game->grounded = false;
            }
        }
    }
}

static bool update_hazards(NativeGame *game, float dt)
{
    size_t i;
    if (game->respawn_cue_time > 0 || game->level->hazards == NULL) return false;
    for (i = 0; i < game->hazard_count && i < game->level->hazard_count; ++i) {
        bool captured = false;
        if (game->hazards[i].type == HAZARD_MARBLE_MUNCHER) {
            captured = update_marble_muncher(game, i, dt);
        } else if (game->hazards[i].type == HAZARD_ACID_OOZE) {
            captured = update_acid_ooze(game, i, dt);
        } else if (game->hazards[i].type == HAZARD_POPUP_BUMPER) {
            update_popup_bumper(game, i, dt);
        }
        if (captured) {
            return true;
        }
    }
    return false;
}

static void update_hazard_capture(NativeGame *game, float dt)
{
    if (game->capturing_hazard < game->hazard_count) {
        const NativeHazardState *hazard =
            &game->hazards[game->capturing_hazard];
        float progress;
        float smooth;
        game->hazard_capture_time -= dt;
        if (game->hazard_capture_time <= 0.00001f) {
            game->hazard_capture_time = 0;
        }
        progress = game->hazard_capture_duration > 0
                       ? 1.0f - game->hazard_capture_time /
                                    game->hazard_capture_duration
                       : 1.0f;
        smooth = progress * progress * (3.0f - 2.0f * progress);
        game->marble_position.x = game->hazard_capture_start.x +
            (hazard->position.x - game->hazard_capture_start.x) * smooth;
        game->marble_position.y = game->hazard_capture_start.y +
            (hazard->position.y - game->hazard_capture_start.y) * smooth;
        game->marble_position.z = game->hazard_capture_start.z +
            (hazard->position.z - game->hazard_capture_start.z) * smooth;
    } else {
        game->hazard_capture_time = 0;
    }
    if (game->mode == GAME_PLAYING) {
        advance_race_clock(game, dt);
    }
    if (game->hazard_capture_time == 0) {
        if (game->mode == GAME_PLAYING) {
            respawn(game, true);
        }
    }
}

static void update_bumpers(NativeGame *game)
{
    size_t i;
    if (game->level->arcade_physics_enabled) return;
    for (i = 0; i < game->level->bumper_count; ++i) {
        const Bumper *bumper = &game->level->bumpers[i];
        float dx = game->marble_position.x - bumper->x;
        float dy = game->marble_position.y - bumper->y;
        float minimum = game->marble_radius + bumper->radius;
        float distance_squared = dx * dx + dy * dy;
        if (distance_squared < minimum * minimum && distance_squared > 0.00001f) {
            float distance = sqrtf(distance_squared);
            float nx = dx / distance;
            float ny = dy / distance;
            float overlap = minimum - distance;
            float normal_speed = game->marble_velocity.x * nx +
                                 game->marble_velocity.y * ny;
            float launch_speed = bumper->impulse * 0.50f;
            float impulse = fmaxf(0, launch_speed - normal_speed);
            game->marble_position.x += nx * overlap;
            game->marble_position.y += ny * overlap;
            game->marble_velocity.x += nx * impulse;
            game->marble_velocity.y += ny * impulse;
            emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
                       (Vec3){nx, ny, 0}, impulse,
                       game->current_surface,
                       game_surface_material(game));
        }
    }
}

static Vec3 steelie_target(const NativeGame *game)
{
    Vec3 to_player = vec3_sub(game->marble_position, game->steelie_position);
    if (game->steelie_surface == game->current_surface ||
        (hypotf(to_player.x, to_player.y) < 5.0f &&
         fabsf(to_player.z) < 2.5f)) {
        return vec3_add(game->marble_position,
                        vec3_scale(game->marble_velocity, 0.18f));
    } else {
        unsigned next_surface = game->steelie_surface;
        const CourseSurface *surface;
        if (next_surface < game->current_surface) {
            ++next_surface;
        } else if (next_surface > game->current_surface && next_surface > 0) {
            --next_surface;
        }
        if (next_surface >= game->level->surface_count) {
            next_surface = (unsigned)game->level->surface_count - 1;
        }
        surface = &game->level->surfaces[next_surface];
        return (Vec3){
            (surface->x0 + surface->x1) * 0.5f,
            (surface->y0 + surface->y1) * 0.5f,
            surface_height(surface, (surface->x0 + surface->x1) * 0.5f,
                           (surface->y0 + surface->y1) * 0.5f),
        };
    }
}

static void update_steelie_bumpers(NativeGame *game)
{
    size_t i;
    for (i = 0; i < game->level->bumper_count; ++i) {
        const Bumper *bumper = &game->level->bumpers[i];
        float dx = game->steelie_position.x - bumper->x;
        float dy = game->steelie_position.y - bumper->y;
        float minimum = game->steelie_radius + bumper->radius;
        float distance_squared = dx * dx + dy * dy;
        if (distance_squared < minimum * minimum) {
            float distance = sqrtf(distance_squared);
            float nx = distance > 0.00001f ? dx / distance : 1.0f;
            float ny = distance > 0.00001f ? dy / distance : 0.0f;
            float overlap = minimum - distance;
            float normal_speed = game->steelie_velocity.x * nx +
                                 game->steelie_velocity.y * ny;
            float launch_speed = bumper->impulse * 0.35f;
            float impulse = fmaxf(0, launch_speed - normal_speed);
            game->steelie_position.x += nx * overlap;
            game->steelie_position.y += ny * overlap;
            game->steelie_velocity.x += nx * impulse;
            game->steelie_velocity.y += ny * impulse;
        }
    }
}

static void clamp_steelie_horizontal_speed(NativeGame *game)
{
    float speed = hypotf(game->steelie_velocity.x, game->steelie_velocity.y);
    if (speed > steelie_max_speed) {
        float scale = steelie_max_speed / speed;
        game->steelie_velocity.x *= scale;
        game->steelie_velocity.y *= scale;
    }
}

static void update_steelie_player_collision(NativeGame *game)
{
    const float player_inverse_mass = 1.0f;
    const float steelie_inverse_mass = 1.0f / 1.4f;
    const float restitution = 0.25f;
    Vec3 difference;
    float minimum;
    float distance_squared;
    float distance;

    if (!game->steelie_active || game->level->has_arcade_race ||
        game->respawn_cue_time > 0) {
        game->steelie_touching_player = false;
        return;
    }
    difference = vec3_sub(game->marble_position, game->steelie_position);
    minimum = game->marble_radius + game->steelie_radius;
    distance_squared = vec3_dot(difference, difference);
    distance = sqrtf(distance_squared);
    if (distance > minimum + 0.04f) {
        game->steelie_touching_player = false;
    }
    if (distance < minimum) {
        Vec3 normal = distance > 0.00001f
                          ? vec3_scale(difference, 1.0f / distance)
                          : (Vec3){1, 0, 0};
        float overlap = minimum - distance;
        float inverse_mass_sum = player_inverse_mass + steelie_inverse_mass;
        Vec3 relative_velocity = vec3_sub(game->marble_velocity,
                                          game->steelie_velocity);
        float normal_speed = vec3_dot(relative_velocity, normal);
        float correction = fmaxf(0, overlap - 0.002f) / inverse_mass_sum;
        bool contact_began = !game->steelie_touching_player;

        game->marble_position = vec3_add(
            game->marble_position,
            vec3_scale(normal, correction * player_inverse_mass));
        game->steelie_position = vec3_sub(
            game->steelie_position,
            vec3_scale(normal, correction * steelie_inverse_mass));
        if (normal_speed < 0) {
            float impulse = -(1.0f + restitution) * normal_speed /
                            inverse_mass_sum;
            game->marble_velocity = vec3_add(
                game->marble_velocity,
                vec3_scale(normal, impulse * player_inverse_mass));
            game->steelie_velocity = vec3_sub(
                game->steelie_velocity,
                vec3_scale(normal, impulse * steelie_inverse_mass));
            if (contact_began && game->steelie_chasing) {
                float away = vec3_dot(game->steelie_velocity, normal);
                if (away > -steelie_recoil_speed) {
                    game->steelie_velocity = vec3_sub(
                        game->steelie_velocity,
                        vec3_scale(normal, away + steelie_recoil_speed));
                }
                game->steelie_recoil = steelie_recoil_time;
            }
            if (contact_began) {
                Vec3 midpoint = vec3_scale(
                    vec3_add(game->marble_position, game->steelie_position),
                    0.5f);
                emit_event(game, GAME_EVENT_BUMPER_HIT, midpoint, normal,
                           impulse * player_inverse_mass,
                           game->current_surface,
                           game_surface_material(game));
            }
            game->steelie_touching_player = true;
        }
        clamp_steelie_horizontal_speed(game);
    }
}

static bool update_steelie(NativeGame *game, float dt)
{
    const Vec3 gravity = {0, 0, -18.0f};
    const float contact_skin = 0.04f;
    float ground = 0;
    unsigned surface_index = game->steelie_surface;
    bool on_surface;
    bool supported = false;
    bool landed = false;

    if (!game->steelie_active || game->level->has_arcade_race ||
        game->level->surfaces == NULL) {
        return false;
    }
    if (!game->steelie_chasing && game->current_surface >= 2) {
        game->steelie_wake_time = fmaxf(0, game->steelie_wake_time - dt);
        if (game->steelie_wake_time == 0) game->steelie_chasing = true;
    }
    game->steelie_recoil = fmaxf(0, game->steelie_recoil - dt);

    on_surface = native_level_height(game->level, game->steelie_position.x,
                                     game->steelie_position.y, &ground,
                                     &surface_index);
    if (on_surface) {
        const CourseSurface *surface = &game->level->surfaces[surface_index];
        Vec3 normal = surface_normal(surface);
        float distance = surface_signed_distance(surface, game->steelie_position);
        float normal_speed = vec3_dot(game->steelie_velocity, normal);
        supported = game->steelie_grounded &&
                    distance <= game->steelie_radius + contact_skin &&
                    distance >= -game->steelie_radius && normal_speed < 1.0f;
        if (supported) {
            Vec3 acceleration = gravity;
            Vec3 tangent_velocity;
            Vec3 rolling_target;
            float rolling_blend;
            float spin;
            if (game->steelie_chasing && game->steelie_recoil == 0) {
                Vec3 target = steelie_target(game);
                Vec3 offset = vec3_sub(target, game->steelie_position);
                float distance_xy = hypotf(offset.x, offset.y);
                Vec3 desired_velocity = {0, 0, 0};
                Vec3 steering;
                if (distance_xy > 0.001f) {
                    float desired_speed = 4.6f;
                    desired_velocity.x = offset.x / distance_xy * desired_speed;
                    desired_velocity.y = offset.y / distance_xy * desired_speed;
                }
                steering = vec3_scale(
                    vec3_sub(desired_velocity, game->steelie_velocity), 3.0f);
                if (vec3_length(steering) > 9.0f) {
                    steering = vec3_scale(vec3_normalize(steering), 9.0f);
                }
                acceleration = vec3_add(acceleration, steering);
            }
            acceleration = vec3_sub(
                acceleration, vec3_scale(normal, vec3_dot(acceleration, normal)));
            game->steelie_velocity = vec3_add(
                game->steelie_velocity, vec3_scale(acceleration, dt));
            game->steelie_velocity = vec3_sub(
                game->steelie_velocity,
                vec3_scale(normal, vec3_dot(game->steelie_velocity, normal)));
            tangent_velocity = vec3_scale(
                game->steelie_velocity,
                expf(-material_rolling_drag(surface->material) * 0.65f * dt));
            game->steelie_velocity = tangent_velocity;
            rolling_target = vec3_scale(vec3_cross(normal, tangent_velocity),
                                        1.0f / game->steelie_radius);
            rolling_blend = 1.0f - expf(-material_grip(surface->material) * dt);
            game->steelie_angular_velocity = vec3_add(
                game->steelie_angular_velocity,
                vec3_scale(vec3_sub(rolling_target,
                                    game->steelie_angular_velocity),
                           rolling_blend));
            spin = vec3_dot(game->steelie_angular_velocity, normal);
            game->steelie_angular_velocity = vec3_sub(
                game->steelie_angular_velocity,
                vec3_scale(normal, spin * (1.0f - expf(-1.2f * dt))));
        }
    }

    if (!supported) {
        game->steelie_velocity = vec3_add(game->steelie_velocity,
                                          vec3_scale(gravity, dt));
        game->steelie_velocity = vec3_scale(game->steelie_velocity,
                                            expf(-0.025f * dt));
    }
    clamp_steelie_horizontal_speed(game);
    game->steelie_position = vec3_add(
        game->steelie_position, vec3_scale(game->steelie_velocity, dt));

    on_surface = native_level_height(game->level, game->steelie_position.x,
                                     game->steelie_position.y, &ground,
                                     &surface_index);
    if (on_surface) {
        const CourseSurface *surface = &game->level->surfaces[surface_index];
        Vec3 normal = surface_normal(surface);
        float distance = surface_signed_distance(surface, game->steelie_position);
        float penetration = game->steelie_radius - distance;
        float normal_speed = vec3_dot(game->steelie_velocity, normal);
        if (distance <= game->steelie_radius + contact_skin &&
            distance >= -game->steelie_radius && normal_speed <= 1.0f) {
            float impact_speed = fmaxf(0, -normal_speed);
            float restitution = impact_speed > 0.9f
                                    ? material_restitution(surface->material) : 0;
            if (penetration > 0) {
                game->steelie_position = vec3_add(
                    game->steelie_position, vec3_scale(normal, penetration));
            }
            if (normal_speed < 0) {
                game->steelie_velocity = vec3_sub(
                    game->steelie_velocity,
                    vec3_scale(normal, (1.0f + restitution) * normal_speed));
            }
            landed = impact_speed <= 0.9f ||
                     vec3_dot(game->steelie_velocity, normal) < 0.45f;
            game->steelie_grounded = landed;
            game->steelie_fall_time = 0;
            game->steelie_surface = surface_index;
        }
    }
    if (!landed && !supported) {
        game->steelie_grounded = false;
        game->steelie_fall_time += dt;
    }
    update_steelie_bumpers(game);
    clamp_steelie_horizontal_speed(game);
    if (game->steelie_position.z < -14.0f ||
        game->steelie_fall_time > 1.10f) {
        reset_steelie(game);
        return true;
    }
    game->steelie_orientation = quaternion_integrate(
        game->steelie_orientation, game->steelie_angular_velocity, dt);
    return false;
}

static bool wave_launch_ready(const NativeGame *game,
                              const NativeSurfaceSample *sample)
{
    const NativeWaveRampSpec *spec;
    const NativeWaveRampState *state;
    float along;
    float along0;
    float along1;
    float cross;
    float cross0;
    float cross1;
    float u;
    bool along_x;
    if (!sample->dynamic || sample->wave_ramp_index >= game->wave_ramp_count) {
        return false;
    }
    spec = &game->level->wave_ramps[sample->wave_ramp_index];
    state = &game->wave_ramps[sample->wave_ramp_index];
    if (!state->active || state->launch_cooldown_ticks > 0 ||
        sample->surface_velocity.z < spec->launch_threshold) {
        return false;
    }
    along_x = spec->direction == WAVE_POS_X ||
              spec->direction == WAVE_NEG_X;
    along = along_x ? game->marble_position.x : game->marble_position.y;
    along0 = along_x ? spec->x0 : spec->y0;
    along1 = along_x ? spec->x1 : spec->y1;
    cross = along_x ? game->marble_position.y : game->marble_position.x;
    cross0 = along_x ? spec->y0 : spec->x0;
    cross1 = along_x ? spec->y1 : spec->x1;
    u = (along - along0) / (along1 - along0);
    return u >= 0.25f && u <= 0.75f &&
           cross >= cross0 + spec->blend_width &&
           cross <= cross1 - spec->blend_width;
}

/*
 * Support comes from the marble's centre, as in the arcade. The arcade then hides
 * the drop by drawing the marble behind the scenery; in 3D the marble would sink
 * through the corner, so once unsupported it rolls off the edge as a sphere.
 */
static void resolve_edge_contacts(NativeGame *game)
{
    const float radius = game->marble_radius;
    size_t i;
    if (game->level->course != NULL) {
        /* Course-v1 support is triangle-exact; unsupported centres roll free. */
        return;
    }
    for (i = 0; i < game->level->surface_count; ++i) {
        const CourseSurface *surface = &game->level->surfaces[i];
        const Vec3 p = game->marble_position;
        const float x = fminf(fmaxf(p.x, surface->x0), surface->x1);
        const float y = fminf(fmaxf(p.y, surface->y0), surface->y1);
        Vec3 away;
        float distance, speed;
        /* Only outside the surface: inside it, ordinary support and landing apply. */
        if (x == p.x && y == p.y) continue;
        away = vec3_sub(p, (Vec3){x, y, surface_height(surface, x, y)});
        distance = vec3_length(away);
        if (distance >= radius || distance < 0.0001f) continue;
        away = vec3_scale(away, 1.0f / distance);
        game->marble_position = vec3_add(p, vec3_scale(away, radius - distance));
        speed = vec3_dot(game->marble_velocity, away);
        if (speed < 0) {
            game->marble_velocity = vec3_sub(game->marble_velocity,
                                             vec3_scale(away, speed));
        }
    }
}

static bool finish_line_crossed(const NativeGame *game,
                                const NativeFinishLine *line)
{
    float body_start_x = game->level->arcade_physics_enabled
        ? arcade_position_to_world(game->arcade_body_start_x_q19)
        : game->previous_marble_position.x;
    float body_start_y = game->level->arcade_physics_enabled
        ? arcade_position_to_world(game->arcade_body_start_y_q19)
        : game->previous_marble_position.y;
    float previous_axis;
    float current_axis;
    float previous_tangent;
    float current_tangent;
    float fraction;
    float tangent;

    if (line->axis == NATIVE_FINISH_AXIS_X) {
        previous_axis = body_start_x;
        current_axis = game->marble_position.x;
        previous_tangent = body_start_y;
        current_tangent = game->marble_position.y;
    } else if (line->axis == NATIVE_FINISH_AXIS_Y) {
        previous_axis = body_start_y;
        current_axis = game->marble_position.y;
        previous_tangent = body_start_x;
        current_tangent = game->marble_position.x;
    } else {
        return false;
    }

    if (line->direction > 0) {
        if (!(previous_axis < line->coordinate &&
              current_axis >= line->coordinate)) {
            return false;
        }
    } else if (line->direction < 0) {
        if (!(previous_axis >= line->coordinate &&
              current_axis < line->coordinate)) {
            return false;
        }
    } else {
        return false;
    }

    fraction = (line->coordinate - previous_axis) /
               (current_axis - previous_axis);
    tangent = previous_tangent +
              (current_tangent - previous_tangent) * fraction;
    return tangent >= line->tangent_min && tangent < line->tangent_max;
}

static bool finish_triggered(const NativeGame *game)
{
    size_t i;
    if (game->arcade_region_finished) return true;
    if (!game->grounded) return false;
    if (game->level->finish_lines != NULL &&
        game->level->finish_line_count > 0) {
        for (i = 0; i < game->level->finish_line_count; ++i) {
            if (finish_line_crossed(game, &game->level->finish_lines[i])) {
                return true;
            }
        }
        return false;
    }
    {
        float dx = game->marble_position.x - game->level->goal.x;
        float dy = game->marble_position.y - game->level->goal.y;
        return dx * dx + dy * dy <=
               game->level->goal_radius * game->level->goal_radius;
    }
}

static bool arcade_finish_script_configured(const NativeGame *game)
{
    return game->level->finish_rollthrough_enabled &&
           game->level->arcade_physics_enabled &&
           game->level->arcade_finish_body_steps > 0;
}

static void begin_arcade_finish_script(NativeGame *game)
{
    if (!arcade_finish_script_configured(game)) return;
    sync_arcade_planar_body(game);
    game->arcade_planar_body.velocity_x =
        game->level->arcade_finish_velocity_x_q19;
    game->arcade_planar_body.velocity_y =
        game->level->arcade_finish_velocity_y_q19;
    game->marble_velocity.x = (float)(
        (double)game->arcade_planar_body.velocity_x /
        arcade_velocity_units_per_world_second);
    game->marble_velocity.y = (float)(
        (double)game->arcade_planar_body.velocity_y /
        arcade_velocity_units_per_world_second);
    game->arcade_body_time = 0;
    game->arcade_trackball_x = 0;
    game->arcade_trackball_y = 0;
    game->arcade_finish_body_steps_remaining =
        game->level->arcade_finish_body_steps;
}

static void stop_arcade_finish_script(NativeGame *game)
{
    game->arcade_planar_body.velocity_x = 0;
    game->arcade_planar_body.velocity_y = 0;
    game->marble_velocity.x = 0;
    game->marble_velocity.y = 0;
    game->marble_velocity.z = 0;
    game->marble_angular_velocity = (Vec3){0, 0, 0};
}

/* The exact arcade course skips the generic surface contact, which is the only
 * other place spin is set. Presentation only: position and velocity never read
 * it. Spin follows the planar speed on the ground and is kept in the air. */
static void update_exact_course_rolling(NativeGame *game, float dt)
{
    const float rolling_rate = 12.0f;
    Vec3 rolling_target;
    float rolling_blend;

    if (game->level == NULL || game->level->course == NULL ||
        !game->level->arcade_physics_enabled ||
        !native_course_arcade_support_available(game->level->course) ||
        !game->grounded || game->marble_radius <= 0) {
        return;
    }
    rolling_target = (Vec3){
        -game->marble_velocity.y / game->marble_radius,
        game->marble_velocity.x / game->marble_radius,
        0,
    };
    rolling_blend = 1.0f - expf(-rolling_rate * dt);
    game->marble_angular_velocity = vec3_add(
        game->marble_angular_velocity,
        vec3_scale(vec3_sub(rolling_target, game->marble_angular_velocity),
                   rolling_blend));
}

static void apply_player_body_to_game(NativeGame *game,
                                      const NativeArcadeBody *body)
{
    game->arcade_planar_body.position_x = body->x;
    game->arcade_planar_body.position_y = body->y;
    game->arcade_planar_body.velocity_x = body->velocity_x;
    game->arcade_planar_body.velocity_y = body->velocity_y;
    game->arcade_vertical_body.position_z = body->z;
    game->arcade_vertical_body.velocity_z = body->velocity_z;
    game->arcade_support_state = (ArcadeSupportState)body->support;
    game->arcade_support_surface_tag = body->surface_tag;
    game->grounded = body->support == NATIVE_ARCADE_SUPPORT_GROUNDED;
    game->arcade_vertical_airborne = !game->grounded;
    game->marble_position.x = arcade_position_to_world(body->x);
    game->marble_position.y = arcade_position_to_world(body->y);
    game->marble_position.z =
        arcade_contact_z_position_to_world(body->z) + game->marble_radius;
    game->marble_velocity.x = (float)(
        (double)body->velocity_x / arcade_velocity_units_per_world_second);
    game->marble_velocity.y = (float)(
        (double)body->velocity_y / arcade_velocity_units_per_world_second);
    game->marble_velocity.z = (float)(
        (double)body->velocity_z / arcade_z_velocity_units_per_world_second);
}

static void trigger_arcade_shatter(NativeGame *game)
{
    game->dizzy_time = 0;
    game->dizzy_severity = 0;
    game->arcade_stun = (ArcadeStunState){0};
    game->shatter_time = shatter_duration;
    game->shatter_position = game->marble_position;
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->marble_angular_velocity = (Vec3){0, 0, 0};
    game->grounded = false;
    game->marble_hidden = false;
    game->arcade_player_state = NATIVE_ARCADE_MARBLE_SHATTERING;
    emit_event(game, GAME_EVENT_SHATTER, game->marble_position,
               (Vec3){0, 0, 1}, 8.0f, game->current_surface,
               game_surface_material(game));
}

static void handle_actor_events(NativeGame *game,
                                const NativeArcadeActorEvents *events)
{
    size_t i;
    if (events == NULL) return;
    for (i = 0; i < events->count; ++i) {
        const NativeArcadeActorEvent *ev = &events->items[i];
        if (ev->type == NATIVE_ARCADE_ACTOR_EVENT_MARBLE_SHATTER ||
            ev->type == NATIVE_ARCADE_ACTOR_EVENT_MARBLE_RESPAWN) {
            if (game->shatter_time <= 0.0f && game->mode == GAME_PLAYING) {
                trigger_arcade_shatter(game);
            }
        } else if (ev->type == NATIVE_ARCADE_ACTOR_EVENT_AWARD) {
            if (game->mode == GAME_PLAYING && ev->value == 3u) {
                game->arcade_bonus_score += 1000u;
            }
        } else if (ev->type == NATIVE_ARCADE_ACTOR_EVENT_SOUND) {
            emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
                       (Vec3){0, 0, 1}, 4.5f, game->current_surface,
                       game_surface_material(game));
        }
    }
}

static void step_arcade_steelie_physics(NativeGame *game, size_t slot,
                                        NativeArcadeBody *players,
                                        NativeArcadeActorEvents *events)
{
    NativeArcadeSteelie *steelie;
    NativeArcadeBody *body;
    ArcadePlanarBody planar;
    ArcadeVerticalBody vertical;
    NativeGameCourseOverlays views;
    const NativeCourseCornerOverlay *overlay;
    NativeCourseArcadeSupportEvidence evidence;
    ArcadeSupportBodyInput support_in;
    ArcadeSupportBodyResult support_res;
    bool evidence_valid;
    NativeCourseVec3 pos;
    NativeCourseVec3 prev;
    NativeCourseVec3 vel;
    NativeCourseBarrierResult barrier = {0};

    if (!native_arcade_steelie_think(&game->arcade_actors, slot, players, 1,
                                     events)) {
        return;
    }
    steelie = &game->arcade_actors.steelies[slot];
    body = &steelie->body;
    body->previous_x = body->x;
    body->previous_y = body->y;
    body->previous_z = body->z;

    planar = (ArcadePlanarBody){body->x, body->y, body->velocity_x, body->velocity_y};
    arcade_physics_integrate(&planar);
    arcade_physics_apply_confinement(&planar, body->previous_x, body->previous_y);
    body->x = planar.position_x;
    body->y = planar.position_y;

    vertical = (ArcadeVerticalBody){body->z, body->velocity_z};
    if (body->support == NATIVE_ARCADE_SUPPORT_EDGE) {
        arcade_physics_vertical_edge_step(&vertical);
    } else if (body->support == NATIVE_ARCADE_SUPPORT_AIRBORNE) {
        arcade_physics_vertical_air_step(&vertical);
    }
    body->z = vertical.position_z;
    body->velocity_z = vertical.velocity_z;

    views = game_course_overlays(game);
    overlay = views.active ? &views.current : NULL;
    if (game->level->course != NULL &&
        native_course_arcade_support_available(game->level->course)) {
        pos = (NativeCourseVec3){
            arcade_position_to_world(body->x),
            arcade_position_to_world(body->y),
            arcade_contact_z_position_to_world(body->z) + 0.155f,
        };
        prev = (NativeCourseVec3){
            arcade_position_to_world(body->previous_x),
            arcade_position_to_world(body->previous_y),
            arcade_contact_z_position_to_world(body->previous_z) + 0.155f,
        };
        vel = (NativeCourseVec3){
            (float)((double)body->velocity_x /
                    arcade_velocity_units_per_world_second),
            (float)((double)body->velocity_y /
                    arcade_velocity_units_per_world_second),
            0.0f,
        };
        if (native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
                game->level->course, overlay, &prev, &pos, &vel, 0.155f,
                signed_high_word(body->z), &barrier)) {
            body->x = rounded_i32((double)pos.x * arcade_position_units_per_world);
            body->y = rounded_i32((double)pos.y * arcade_position_units_per_world);
            body->velocity_x = rounded_i32(
                (double)vel.x * arcade_velocity_units_per_world_second);
            body->velocity_y = rounded_i32(
                (double)vel.y * arcade_velocity_units_per_world_second);
        }

        memset(&evidence, 0, sizeof(evidence));
        evidence_valid = native_course_arcade_support_evidence(
            game->level->course, overlay,
            signed_high_word(body->x), signed_high_word(body->y),
            signed_high_word(body->previous_x),
            signed_high_word(body->previous_y),
            signed_high_word(body->z), &evidence);
        memset(&support_in, 0, sizeof(support_in));
        support_in.memory = (ArcadeSupportMemory){
            (ArcadeSupportState)body->support, 0, 0, 0, body->surface_tag,
        };
        support_in.vertical = (ArcadeVerticalBody){body->z, body->velocity_z};
        support_in.body_start_z = body->previous_z;
        support_in.grounded_z = body->last_ground_z;
        support_in.x_word = signed_high_word(body->x);
        support_in.y_word = signed_high_word(body->y);
        support_in.body_start_x_word = signed_high_word(body->previous_x);
        support_in.body_start_y_word = signed_high_word(body->previous_y);
        if (evidence_valid) {
            memcpy(support_in.terrain.edge_flag, evidence.terrain.edge_flag,
                   sizeof(support_in.terrain.edge_flag));
            memcpy(support_in.terrain.edge_height, evidence.terrain.edge_height,
                   sizeof(support_in.terrain.edge_height));
            support_in.terrain.corner_bits = evidence.terrain.corner_bits;
            memcpy(support_in.terrain.corner_height,
                   evidence.terrain.corner_height,
                   sizeof(support_in.terrain.corner_height));
            support_in.terrain.floor_z = evidence.floor_z;
            support_in.terrain.gradient_x = evidence.gradient_x;
            support_in.terrain.gradient_y = evidence.gradient_y;
        }
        support_res = arcade_physics_resolve_support_body(&support_in);
        body->z = support_res.vertical.position_z;
        body->velocity_z = support_res.vertical.velocity_z;
        body->support = (uint8_t)support_res.memory.state;
        body->surface_tag = support_res.memory.surface_tag;
        planar = (ArcadePlanarBody){body->x, body->y, body->velocity_x,
                                    body->velocity_y};
        if (evidence_valid) {
            arcade_physics_apply_terrain_push(
                &planar, &support_in.terrain,
                support_in.x_word, support_in.y_word);
        }
        if (support_res.memory.state == ARCADE_SUPPORT_GROUNDED) {
            ArcadePlanarStep step = {
                .drag_mode = ARCADE_DRAG_DEFAULT,
                .gradient_x = evidence_valid ? evidence.gradient_x : 0,
                .gradient_y = evidence_valid ? evidence.gradient_y : 0,
            };
            arcade_physics_finish_planar_body(
                &planar, &step, ARCADE_SUPPORT_GROUNDED);
            body->last_ground_z = body->z;
        }
        body->velocity_x = planar.velocity_x;
        body->velocity_y = planar.velocity_y;

        native_arcade_marble_contact(&game->arcade_actors, body, players, 1,
                                     events);
        if (support_res.landed) {
            native_arcade_steelie_landed(
                &game->arcade_actors, slot,
                (int16_t)support_res.landing_severity, players, 1, events);
        } else if (body->support != NATIVE_ARCADE_SUPPORT_GROUNDED) {
            native_arcade_steelie_check_fall(&game->arcade_actors, slot,
                                             players, 1, events);
        }
    }
}

static bool step_arcade_dispatch_pre_support(NativeGame *game, bool *held_out)
{
    NativeArcadeBody player_body;
    NativeArcadeOccupancySnapshot snap;
    NativeArcadeDispatchOccupant occupants[NATIVE_ARCADE_OCCUPANCY_DISPATCH_CAPACITY];
    size_t occupant_count = 0;
    NativeArcadeDispatchSlotSnapshot slot_snap;
    NativeArcadeDispatchWorld world;
    NativeArcadeDispatchResult res;
    NativeArcadeActorEvents actor_events = {0};

    *held_out = false;
    if (game->level->arcade_dispatcher == NULL) return false;

    player_body = player_body_from_game(game);
    if (game->arcade_player_state == NATIVE_ARCADE_DISPATCH_STATE_HOLD) {
        NativeArcadePlayerActionResult lres;
        if (native_arcade_dispatch_hold_body(
                &player_body, &game->arcade_dispatch_timers.players[0], &res)) {
            if (res.hold_released) {
                size_t ei;
                for (ei = 0; ei < res.event_count; ++ei) {
                    if (res.events[ei].type ==
                            NATIVE_ARCADE_DISPATCH_EVENT_AWARD &&
                        res.events[ei].value > 0) {
                        game->arcade_bonus_score +=
                            (uint32_t)res.events[ei].value;
                    }
                }
                native_arcade_player_lifecycle_hold_release(
                    &player_body, &game->arcade_lifecycle, &res, &lres);
                game->arcade_player_state = 0;
                game->marble_hidden = false;
                apply_player_body_to_game(game, &player_body);
                game->arcade_grounded_z_q16 = player_body.z;
                game->arcade_body_start_z_q16 = player_body.z;
                game->arcade_body_start_x_q19 = player_body.x;
                game->arcade_body_start_y_q19 = player_body.y;
                game->previous_marble_position = game->marble_position;
                game->checkpoint = game->marble_position;
                game->checkpoint_course_face = native_course_invalid_face_ref();
                game->local_respawn_candidate = game->marble_position;
                game->local_respawn_candidate_face =
                    native_course_invalid_face_ref();
                game->local_respawn_previous = game->marble_position;
                game->local_respawn_previous_face =
                    native_course_invalid_face_ref();
                emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
                           (Vec3){0, 0, 1}, 6.0f, game->current_surface,
                           game_surface_material(game));
                return false;
            }
            game->marble_hidden = true;
            *held_out = true;
            return false;
        }
        game->arcade_player_state = 0;
        game->marble_hidden = false;
        return false;
    }

    if (!native_arcade_occupancy_capture(&player_body, 1, &game->arcade_actors,
                                         &snap) ||
        !native_arcade_occupancy_dispatch_view(
            &snap, NATIVE_ARCADE_OCCUPANCY_MOVER_PLAYER, 0, occupants,
            NATIVE_ARCADE_OCCUPANCY_DISPATCH_CAPACITY, &occupant_count) ||
        !native_arcade_dispatch_slots_snapshot(&game->arcade_dispatch_slots,
                                               &slot_snap)) {
        return false;
    }
    world = (NativeArcadeDispatchWorld){
        .objects = slot_snap.objects,
        .object_count = NATIVE_ARCADE_DISPATCH_SLOTS,
        .occupants = occupants,
        .occupant_count = occupant_count,
        .ground = game_arcade_ground_q16,
        .ground_context = game,
    };
    if (native_arcade_dispatch_body(
            &player_body, &game->arcade_dispatch_timers.players[0], true,
            &world, &res)) {
        size_t i;
        for (i = 0; i < res.event_count; ++i) {
            if (res.events[i].type == NATIVE_ARCADE_DISPATCH_EVENT_SOUND) {
                emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
                           (Vec3){0, 0, 1}, 5.0f, game->current_surface,
                           game_surface_material(game));
            }
        }
        if (res.end_body) {
            trigger_arcade_shatter(game);
            return true;
        }
        if (player_body.state == NATIVE_ARCADE_DISPATCH_STATE_HOLD) {
            game->arcade_player_state = NATIVE_ARCADE_DISPATCH_STATE_HOLD;
            game->marble_hidden = true;
            apply_player_body_to_game(game, &player_body);
            game->arcade_grounded_z_q16 = player_body.z;
            game->arcade_body_start_z_q16 = player_body.z;
            game->arcade_body_start_x_q19 = player_body.x;
            game->arcade_body_start_y_q19 = player_body.y;
            game->marble_velocity = (Vec3){0, 0, 0};
            game->previous_marble_position = game->marble_position;
            *held_out = true;
            return false;
        }
        if (res.restore_x || res.restore_y) {
            apply_player_body_to_game(game, &player_body);
        } else {
            game->arcade_support_surface_tag = player_body.surface_tag;
        }
    }

    if (native_arcade_marble_contact(&game->arcade_actors, &player_body,
                                     &player_body, 1, &actor_events)) {
        apply_player_body_to_game(game, &player_body);
    }
    if (native_arcade_slinky_contact(&game->arcade_actors, &player_body,
                                     &actor_events)) {
        apply_player_body_to_game(game, &player_body);
    }
    handle_actor_events(game, &actor_events);
    return game->shatter_time > 0.0f;
}

static void engage_intermediate_warp_tube(NativeGame *game)
{
    const float exit_x = 20.625f;
    const float exit_y = 19.375f;
    int32_t x_q19 = rounded_i32((double)exit_x * arcade_position_units_per_world);
    int32_t y_q19 = rounded_i32((double)exit_y * arcade_position_units_per_world);
    int32_t z_q16 = game_arcade_ground_q16(game, x_q19, y_q19);
    float exit_z = arcade_contact_z_position_to_world(z_q16) +
                   game->marble_radius;

    game->arcade_planar_body = (ArcadePlanarBody){x_q19, y_q19, 0, 0};
    game->arcade_vertical_body = (ArcadeVerticalBody){z_q16, 0};
    game->arcade_grounded_z_q16 = z_q16;
    game->arcade_body_start_x_q19 = x_q19;
    game->arcade_body_start_y_q19 = y_q19;
    game->arcade_body_start_z_q16 = z_q16;
    game->marble_position = (Vec3){exit_x, exit_y, exit_z};
    game->previous_marble_position = game->marble_position;
    game->checkpoint = game->marble_position;
    game->checkpoint_course_face = native_course_invalid_face_ref();
    game->local_respawn_candidate = game->marble_position;
    game->local_respawn_candidate_face = native_course_invalid_face_ref();
    game->local_respawn_previous = game->marble_position;
    game->local_respawn_previous_face = native_course_invalid_face_ref();
    game->marble_velocity = (Vec3){0, 0, 0};
    game->marble_angular_velocity = (Vec3){0, 0, 0};
    game->arcade_stun = (ArcadeStunState){0};
    game->dizzy_time = 0;
    game->dizzy_severity = 0;
    game->grounded = true;
    game->arcade_support_state = ARCADE_SUPPORT_GROUNDED;
    game->arcade_vertical_airborne = false;
    game->fall_time = 0;
    game->marble_hidden = true;
    game->arcade_intermediate_warp_hold = NATIVE_ARCADE_DISPATCH_HOLD_BODIES;
    native_arcade_progress_place(&game->arcade_progress, 9);
    native_arcade_progress_save_if_safe(&game->arcade_progress, 0, 0,
                                        x_q19, y_q19, z_q16);
    emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
               (Vec3){0, 0, 1}, 5.5f, game->current_surface,
               game_surface_material(game));
}

static void step_arcade_actors_and_post_body(NativeGame *game,
                                             bool arcade_exact_course)
{
    NativeArcadeActorEvents actor_events = {0};
    NativeArcadeBody players[1];

    if (game->mode == GAME_PLAYING && game->level->has_arcade_race &&
        game->level->arcade_race <= NATIVE_ARCADE_RACE_BEGINNER) {
        players[0] = player_body_from_game(game);
        step_arcade_steelie_physics(game, 0, players, &actor_events);
        step_arcade_steelie_physics(game, 1, players, &actor_events);
        native_arcade_slinkies_body(&game->arcade_actors, players, 1,
                                    &actor_events);
        if (players[0].velocity_x != game->arcade_planar_body.velocity_x ||
            players[0].velocity_y != game->arcade_planar_body.velocity_y ||
            players[0].x != game->arcade_planar_body.position_x ||
            players[0].y != game->arcade_planar_body.position_y) {
            apply_player_body_to_game(game, &players[0]);
        }
        handle_actor_events(game, &actor_events);
        native_arcade_dispatch_slots_publish_pending(
            &game->arcade_dispatch_slots);
        sync_arcade_actors_presentation(game);
    }

    /* Silly Race catapult pit launches the marble up onto the upper deck. */
    if (game->mode == GAME_PLAYING && game->level->has_arcade_race &&
        game->level->arcade_race == 4 && arcade_exact_course) {
        if (game->arcade_silly_catapult_cooldown > 0) {
            --game->arcade_silly_catapult_cooldown;
            if (game->arcade_silly_catapult_cooldown == 36 &&
                game->arcade_support_state == ARCADE_SUPPORT_AIRBORNE &&
                game->marble_position.z > -2.25f) {
                game->arcade_planar_body.velocity_x = -INT32_C(0x0b000);
                game->arcade_planar_body.velocity_y = -INT32_C(0x0e000);
                game->marble_velocity.x = (float)(
                    (double)game->arcade_planar_body.velocity_x /
                    arcade_velocity_units_per_world_second);
                game->marble_velocity.y = (float)(
                    (double)game->arcade_planar_body.velocity_y /
                    arcade_velocity_units_per_world_second);
            }
        } else if (game->arcade_support_state == ARCADE_SUPPORT_GROUNDED &&
                   game->marble_position.z < -4.0f) {
            int16_t cx = arcade_q19_to_cell(game->arcade_planar_body.position_x);
            int16_t cy = arcade_q19_to_cell(game->arcade_planar_body.position_y);
            if (cx >= 87 && cx <= 88 && cy >= 88 && cy <= 89) {
                game->arcade_silly_catapult_cooldown = 50;
                game->arcade_planar_body.velocity_x = 0;
                game->arcade_planar_body.velocity_y = 0;
                game->arcade_vertical_body.velocity_z = INT32_C(0x9a000);
                game->arcade_grounded_z_q16 =
                    arcade_contact_z_from_world(-2.375);
                game->arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
                game->grounded = false;
                game->arcade_vertical_airborne = true;
                game->marble_velocity.x = 0.0f;
                game->marble_velocity.y = 0.0f;
                game->marble_velocity.z = (float)(
                    (double)game->arcade_vertical_body.velocity_z /
                    arcade_z_velocity_units_per_world_second);
                emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
                           (Vec3){0, 0, 1}, 9.0f, game->current_surface,
                           game_surface_material(game));
            }
        }
    }

    /* Intermediate Race warp tubes transport from Wave Deck (-2.0m) to Lower Bridges (-7.375m). */
    if (game->mode == GAME_PLAYING && game->level->has_arcade_race &&
        game->level->arcade_race == 2u && arcade_exact_course &&
        game->arcade_intermediate_warp_hold == 0 &&
        game->shatter_time <= 0.0f && !game->player_captured) {
        float mx = game->marble_position.x;
        float my = game->marble_position.y;
        float contact_z = game->marble_position.z - game->marble_radius;
        int16_t cx = arcade_q19_to_cell(game->arcade_planar_body.position_x);
        int16_t cy = arcade_q19_to_cell(game->arcade_planar_body.position_y);
        bool in_upper_intake =
            contact_z >= -2.45f && contact_z <= -1.65f &&
            hypotf(mx - 18.875f, my - 18.375f) <= 0.38f;
        bool in_lower_intake =
            contact_z >= -2.45f && contact_z <= -1.65f &&
            hypotf(mx - 18.875f, my - 20.000f) <= 0.38f;
        bool in_pocket_chute =
            cx >= 75 && cx <= 80 && cy >= 69 && cy <= 86 &&
            contact_z < -2.15f && contact_z > -6.10f;
        if (in_upper_intake || in_lower_intake || in_pocket_chute) {
            engage_intermediate_warp_tube(game);
            return;
        }
    }

    if (game->mode == GAME_PLAYING && game->level->arcade_physics_enabled &&
        game->level->arcade_region != NULL &&
        game->arcade_player_state != NATIVE_ARCADE_DISPATCH_STATE_HOLD) {
        NativeArcadeRegionResult rstep = {0};
        int16_t sx = arcade_q19_to_cell(game->arcade_body_start_x_q19);
        int16_t sy = arcade_q19_to_cell(game->arcade_body_start_y_q19);
        int16_t cx = arcade_q19_to_cell(game->arcade_planar_body.position_x);
        int16_t cy = arcade_q19_to_cell(game->arcade_planar_body.position_y);
        int dx_cells = (int)cx - (int)sx;
        int dy_cells = (int)cy - (int)sy;
        int adx = dx_cells < 0 ? -dx_cells : dx_cells;
        int ady = dy_cells < 0 ? -dy_cells : dy_cells;
        int steps = adx > ady ? adx : ady;
        if (steps <= 1) {
            if (native_arcade_region_departure(
                    game->level->arcade_region, game->arcade_progress.live_layer,
                    sx, sy, cx, cy, &rstep)) {
                if (rstep.event == NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED) {
                    native_arcade_progress_place(&game->arcade_progress,
                                                 rstep.new_layer);
                } else if (rstep.event == NATIVE_ARCADE_REGION_EVENT_FINISH) {
                    game->arcade_region_finished = true;
                }
            }
        } else {
            int16_t prev_x = sx;
            int16_t prev_y = sy;
            for (int k = 1; k <= steps; ++k) {
                int16_t step_x = (int16_t)(sx + (dx_cells * k) / steps);
                int16_t step_y = (int16_t)(sy + (dy_cells * k) / steps);
                if (native_arcade_region_departure(
                        game->level->arcade_region,
                        game->arcade_progress.live_layer,
                        prev_x, prev_y, step_x, step_y, &rstep)) {
                    if (rstep.event == NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED) {
                        native_arcade_progress_place(&game->arcade_progress,
                                                     rstep.new_layer);
                    } else if (rstep.event == NATIVE_ARCADE_REGION_EVENT_FINISH) {
                        game->arcade_region_finished = true;
                        break;
                    }
                }
                prev_x = step_x;
                prev_y = step_y;
            }
        }
        native_arcade_progress_save_if_safe(
            &game->arcade_progress,
            game->arcade_stun.active ? 1u : 0u,
            (uint8_t)game->arcade_support_state,
            game->arcade_planar_body.position_x,
            game->arcade_planar_body.position_y,
            game->arcade_vertical_body.position_z);
    }
    if (game->level->has_arcade_race &&
        game->level->arcade_race <= NATIVE_ARCADE_RACE_BEGINNER) {
        NativeArcadeStreamPlayer sp[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
        build_arcade_stream_players(game, sp);
        native_arcade_stream_refresh_projections(&game->arcade_stream, sp);
    }
}

static void step_arcade_stream_and_dynamic_120hz(NativeGame *game)
{
    NativeArcadeStreamSpec spec;
    NativeArcadeStreamPlan plan = {0};
    bool has_stream = arcade_stream_spec_for_level(game->level, &spec);

    if (has_stream) {
        NativeArcadeStreamPlayer sp[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
        int8_t old_sector = (int8_t)native_arcade_stream_sector(
            game->arcade_stream.axis, spec.axis_min);
        build_arcade_stream_players(game, sp);
        ++game->arcade_stream_frame_counter;
        native_arcade_stream_inject_submitted_frame_counter(
            &game->arcade_stream, game->arcade_stream_frame_counter);
        if (native_arcade_stream_prepare(&game->arcade_stream, &spec, sp,
                                         &plan) &&
            native_arcade_stream_commit(&game->arcade_stream, &plan)) {
            int8_t new_sector = (int8_t)native_arcade_stream_sector(
                game->arcade_stream.axis, spec.axis_min);
            if (new_sector != old_sector && game->level->has_arcade_race &&
                game->level->arcade_race <= NATIVE_ARCADE_RACE_BEGINNER) {
                NativeArcadeActorEvents actor_events = {0};
                int8_t dir = new_sector > old_sector ? 1 : -1;
                int8_t s;
                for (s = old_sector; s != new_sector; s = (int8_t)(s + dir)) {
                    int8_t next = (int8_t)(s + dir);
                    native_arcade_actors_stream(&game->arcade_actors, s, next,
                                                &actor_events);
                    if (game->level->arcade_dispatcher != NULL) {
                        native_arcade_dispatch_slots_transition(
                            &game->arcade_dispatch_slots, s, next);
                    }
                }
                handle_actor_events(game, &actor_events);
                sync_arcade_actors_presentation(game);
            }
        }
    }
    if (game->level->has_arcade_race && game->course_dynamic.sidecar != NULL) {
        NativeCourseDynamicInput dyn_in = arcade_dynamic_input_from_game(
            game, plan.prepared ? &plan : NULL);
        native_course_dynamic_set_input(&game->course_dynamic, dyn_in);
        native_course_dynamic_tick_120hz(&game->course_dynamic);
    }
}

static void update_playing(NativeGame *game, float dt, float input_x,
                           float input_y)
{
    const Vec3 gravity = {0, 0, -18.0f};
    const float contact_skin = 0.04f;
    NativeSurfaceSample sample;
    unsigned surface_index = game->current_surface;
    unsigned previous_surface = game->current_surface;
    NativeFaceRef previous_course_face = game->current_course_face;
    NativeCourseBarrierResult barrier_result = {0};
    bool on_surface;
    bool supported = false;
    bool landed = false;
    bool was_grounded = game->grounded;
    bool shattered = false;
    bool launched = false;
    bool arcade_planar_updated = false;
    bool arcade_body_completed = false;
    bool arcade_stun_added = false;
    bool arcade_exact_landing = false;
    const bool arcade_exact_course =
        game->level->arcade_physics_enabled && game->level->course != NULL &&
        native_course_arcade_support_available(game->level->course);
    ArcadeSupportBodyResult arcade_exact_result = {0};
    const bool arcade_stun_was_active = game->arcade_stun.active;
    ArcadeSupportState arcade_previous_support =
        game->arcade_support_state;

    if (game->arcade_player_state == NATIVE_ARCADE_DISPATCH_STATE_HOLD &&
        game->level->arcade_dispatcher != NULL) {
        if (game->arcade_body_time <= 0.000001f) {
            bool held = false;
            game->arcade_body_time += arcade_body_seconds;
            step_arcade_dispatch_pre_support(game, &held);
            step_arcade_actors_and_post_body(game, arcade_exact_course);
            if (!held) {
                game->arcade_body_time -= dt;
                advance_race_clock(game, dt);
                return;
            }
        }
        game->arcade_body_time -= dt;
        advance_race_clock(game, dt);
        return;
    }

    if (game->arcade_intermediate_warp_hold > 0 &&
        game->level->has_arcade_race && game->level->arcade_race == 2u) {
        if (game->arcade_body_time <= 0.000001f) {
            game->arcade_body_time += arcade_body_seconds;
            --game->arcade_intermediate_warp_hold;
            if (game->arcade_intermediate_warp_hold == 0) {
                game->marble_hidden = false;
                game->arcade_planar_body.velocity_x = 0;
                game->arcade_planar_body.velocity_y = INT32_C(0x14000);
                game->marble_velocity.x = 0.0f;
                game->marble_velocity.y = (float)(
                    (double)game->arcade_planar_body.velocity_y /
                    arcade_velocity_units_per_world_second);
                game->marble_velocity.z = 0.0f;
                game->previous_marble_position = game->marble_position;
                game->arcade_grounded_z_q16 =
                    game->arcade_vertical_body.position_z;
                game->arcade_body_start_x_q19 =
                    game->arcade_planar_body.position_x;
                game->arcade_body_start_y_q19 =
                    game->arcade_planar_body.position_y;
                game->arcade_body_start_z_q16 =
                    game->arcade_vertical_body.position_z;
                emit_event(game, GAME_EVENT_BUMPER_HIT, game->marble_position,
                           (Vec3){0, 0, 1}, 6.0f, game->current_surface,
                           game_surface_material(game));
            }
        }
        game->arcade_body_time -= dt;
        advance_race_clock(game, dt);
        return;
    }

    update_wave_ramps(game);

    if (game->dizzy_time > 0 &&
        !game->level->arcade_physics_enabled) {
        const float elapsed = game->dizzy_severity / 30.0f - game->dizzy_time;
        const float level = fminf(31.0f, 30.0f * fminf(fmaxf(elapsed, 0), game->dizzy_time));
        const float authority = (31.0f - level) / 32.0f;
        input_x *= authority;
        input_y *= authority;
    }

    on_surface = !arcade_exact_course && native_game_surface_sample(
        game, true, game->marble_position.x, game->marble_position.y, &sample);
    if (on_surface) {
        surface_index = sample.surface_index;
        SurfaceMaterial material = sample.material;
        Vec3 normal = sample.normal;
        Vec3 relative_velocity = vec3_sub(
            game->marble_velocity, sample.surface_velocity);
        float distance =
            (game->marble_position.z - sample.height) * normal.z;
        float normal_speed = vec3_dot(relative_velocity, normal);
        float dynamic_skin = contact_skin +
                             fabsf(sample.surface_velocity.z) * dt;
        if (game->level->arcade_physics_enabled) {
            dynamic_skin = fmaxf(
                dynamic_skin,
                (arcade_support_drop_raw / 32.0f) * normal.z);
        }
        supported = game->grounded &&
                    distance <= game->marble_radius + dynamic_skin &&
                    distance >= -game->marble_radius && normal_speed < 1.0f;
        if (supported) {
            Vec3 control = {input_x * material_acceleration(material),
                            input_y * material_acceleration(material), 0};
            Vec3 acceleration = vec3_add(gravity, control);
            Vec3 tangent_velocity;
            Vec3 rolling_target;
            float rolling_blend;
            float spin;

            if (sample.dynamic) {
                game->marble_position.z =
                    sample.height + game->marble_radius / normal.z;
            }
            if (wave_launch_ready(game, &sample)) {
                const NativeWaveRampSpec *spec =
                    &game->level->wave_ramps[sample.wave_ramp_index];
                float launch_delta = spec->launch_speed - normal_speed;
                if (launch_delta > 0) {
                    game->marble_velocity = vec3_add(
                        game->marble_velocity,
                        vec3_scale(normal, launch_delta));
                }
                game->wave_ramps[sample.wave_ramp_index]
                    .launch_cooldown_ticks = 90;
                game->grounded = false;
                supported = false;
                launched = true;
            } else if (game->level->arcade_physics_enabled) {
                float slope_x = -normal.x / normal.z;
                float slope_y = -normal.y / normal.z;
                update_arcade_planar_body(game, dt, input_x, input_y,
                                          false);
                arcade_planar_updated = true;
                game->marble_velocity.z = sample.surface_velocity.z +
                    slope_x * (game->marble_velocity.x -
                               sample.surface_velocity.x) +
                    slope_y * (game->marble_velocity.y -
                               sample.surface_velocity.y);
                tangent_velocity = vec3_sub(
                    game->marble_velocity, sample.surface_velocity);
                rolling_target = vec3_scale(
                    vec3_cross(normal, tangent_velocity),
                    1.0f / game->marble_radius);
                rolling_blend =
                    1.0f - expf(-material_grip(material) * dt);
                game->marble_angular_velocity = vec3_add(
                    game->marble_angular_velocity,
                    vec3_scale(vec3_sub(rolling_target,
                                        game->marble_angular_velocity),
                               rolling_blend));
                spin = vec3_dot(game->marble_angular_velocity, normal);
                game->marble_angular_velocity = vec3_sub(
                    game->marble_angular_velocity,
                    vec3_scale(normal,
                               spin * (1.0f - expf(-1.2f * dt))));
            } else {
                acceleration = vec3_sub(
                    acceleration,
                    vec3_scale(normal, vec3_dot(acceleration, normal)));
                relative_velocity = vec3_add(
                    relative_velocity, vec3_scale(acceleration, dt));
                relative_velocity = vec3_sub(
                    relative_velocity,
                    vec3_scale(normal, vec3_dot(relative_velocity, normal)));
                tangent_velocity = vec3_scale(
                    relative_velocity,
                    expf(-material_rolling_drag(material) * dt));
                game->marble_velocity = vec3_add(
                    tangent_velocity, sample.surface_velocity);

                rolling_target = vec3_scale(
                    vec3_cross(normal, tangent_velocity),
                    1.0f / game->marble_radius);
                rolling_blend =
                    1.0f - expf(-material_grip(material) * dt);
                game->marble_angular_velocity = vec3_add(
                    game->marble_angular_velocity,
                    vec3_scale(vec3_sub(rolling_target,
                                        game->marble_angular_velocity),
                               rolling_blend));
                spin = vec3_dot(game->marble_angular_velocity, normal);
                game->marble_angular_velocity = vec3_sub(
                    game->marble_angular_velocity,
                    vec3_scale(normal,
                               spin * (1.0f - expf(-1.2f * dt))));
            }
        }
    }

    if (game->level->arcade_physics_enabled &&
        !arcade_planar_updated) {
        update_arcade_planar_body(game, dt, input_x, input_y,
                                  !was_grounded || launched);
    }
    if (!supported && !launched) {
        if (!game->level->arcade_physics_enabled) {
            game->marble_velocity = vec3_add(game->marble_velocity,
                                             vec3_scale(gravity, dt));
            game->marble_velocity = vec3_scale(game->marble_velocity,
                                               expf(-0.025f * dt));
        }
    }
    game->marble_position = vec3_add(game->marble_position,
                                     vec3_scale(game->marble_velocity, dt));

    if (game->level->arcade_physics_enabled) {
        arcade_body_completed = game->arcade_body_time <= 0.000001f;
        if (!arcade_body_completed) {
            goto arcade_interpolation_only;
        }
        game->marble_position.x = arcade_position_to_world(
            game->arcade_planar_body.position_x);
        game->marble_position.y = arcade_position_to_world(
            game->arcade_planar_body.position_y);
        if (arcade_previous_support != ARCADE_SUPPORT_GROUNDED) {
            game->marble_position.z = arcade_exact_course
                ? arcade_contact_z_position_to_world(
                      game->arcade_vertical_body.position_z) +
                      game->marble_radius
                : arcade_z_position_to_world(
                      game->arcade_vertical_body.position_z);
        }
        supported = false;
    }

    if (game->level->course != NULL) {
        NativeGameCourseOverlays views = game_course_overlays(game);
        const NativeCourseCornerOverlay *overlay =
            views.active ? &views.current : NULL;
        NativeCourseVec3 position = {
            game->marble_position.x,
            game->marble_position.y,
            game->marble_position.z,
        };
        NativeCourseVec3 previous_position = {
            game->level->arcade_physics_enabled
                ? arcade_position_to_world(
                      game->arcade_body_start_x_q19)
                : game->previous_marble_position.x,
            game->level->arcade_physics_enabled
                ? arcade_position_to_world(
                      game->arcade_body_start_y_q19)
                : game->previous_marble_position.y,
            game->previous_marble_position.z,
        };
        NativeCourseVec3 velocity = {
            game->marble_velocity.x,
            game->marble_velocity.y,
            game->marble_velocity.z,
        };
        bool hit_barrier;
        if (arcade_exact_course) {
            hit_barrier =
                native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
                    game->level->course, overlay, &previous_position,
                    &position, &velocity, game->marble_radius,
                    signed_high_word(game->arcade_vertical_body.position_z),
                    &barrier_result);
        } else if (game->level->arcade_physics_enabled) {
            hit_barrier =
                native_course_resolve_arcade_sphere_barriers_with_overlay_result(
                    game->level->course, overlay, &previous_position,
                    &position, &velocity, game->marble_radius,
                    &barrier_result);
        } else {
            hit_barrier =
                native_course_resolve_sphere_barriers_with_overlay_result(
                    game->level->course, overlay, &position, &velocity,
                    game->marble_radius, &barrier_result);
        }
        if (hit_barrier) {
            game->marble_position = (Vec3){position.x, position.y, position.z};
            game->marble_velocity = (Vec3){velocity.x, velocity.y, velocity.z};
            if (game->level->arcade_physics_enabled) {
                sync_arcade_planar_body(game);
            }
        }
    }

    if (game->level->arcade_dispatcher != NULL) {
        bool held = false;
        if (step_arcade_dispatch_pre_support(game, &held)) {
            if (game->mode == GAME_PLAYING) {
                advance_race_clock(game, dt);
            }
            return;
        }
        if (held) {
            step_arcade_actors_and_post_body(game, arcade_exact_course);
            if (game->mode == GAME_PLAYING) {
                advance_race_clock(game, dt);
            }
            return;
        }
    }

    if (arcade_exact_course) {
        NativeGameCourseOverlays views = game_course_overlays(game);
        const NativeCourseCornerOverlay *overlay =
            views.active ? &views.current : NULL;
        NativeCourseArcadeSupportEvidence evidence;
        ArcadeSupportBodyInput support_input;
        bool evidence_valid;

        memset(&evidence, 0, sizeof(evidence));
        evidence_valid = native_course_arcade_support_evidence(
            game->level->course, overlay,
            signed_high_word(game->arcade_planar_body.position_x),
            signed_high_word(game->arcade_planar_body.position_y),
            signed_high_word(game->arcade_body_start_x_q19),
            signed_high_word(game->arcade_body_start_y_q19),
            signed_high_word(game->arcade_vertical_body.position_z),
            &evidence);
        memset(&support_input, 0, sizeof(support_input));
        support_input.memory = (ArcadeSupportMemory){
            game->arcade_support_state,
            game->arcade_support_saved_mask,
            game->arcade_support_saved_grid_x,
            game->arcade_support_saved_grid_y,
            game->arcade_support_surface_tag,
        };
        if (game->level->has_arcade_race &&
            game->level->arcade_race == 2u &&
            game->arcade_support_state == ARCADE_SUPPORT_AIRBORNE) {
            int cx = arcade_q19_to_cell(game->arcade_planar_body.position_x);
            int cy = arcade_q19_to_cell(game->arcade_planar_body.position_y);
            /* Prevent shatter when entering Intermediate's warp chute pocket before post-body handoff. */
            if (cx >= 75 && cx <= 80 && cy >= 69 && cy <= 86 &&
                game->arcade_grounded_z_q16 >
                    game->arcade_vertical_body.position_z) {
                game->arcade_grounded_z_q16 =
                    game->arcade_vertical_body.position_z;
            }
        } else if (game->level->has_arcade_race &&
                   game->level->arcade_race == 5u &&
                   game->arcade_support_state == ARCADE_SUPPORT_AIRBORNE) {
            int cx = arcade_q19_to_cell(game->arcade_planar_body.position_x);
            int cy = arcade_q19_to_cell(game->arcade_planar_body.position_y);
            /* Cushion Ultimate's 4-keyframe discrete piston pocket drops without masking real void falls. */
            if (cx >= 81 && cx <= 106 && cy >= 81 && cy <= 107 &&
                evidence_valid && evidence.floor_z >= -INT32_C(0x480000) &&
                game->arcade_grounded_z_q16 -
                        game->arcade_vertical_body.position_z >
                    INT32_C(0x040000)) {
                game->arcade_grounded_z_q16 =
                    game->arcade_vertical_body.position_z + INT32_C(0x040000);
            }
        }
        support_input.vertical = game->arcade_vertical_body;
        support_input.body_start_z = game->arcade_body_start_z_q16;
        support_input.grounded_z = game->arcade_grounded_z_q16;
        support_input.x_word =
            signed_high_word(game->arcade_planar_body.position_x);
        support_input.y_word =
            signed_high_word(game->arcade_planar_body.position_y);
        support_input.body_start_x_word =
            signed_high_word(game->arcade_body_start_x_q19);
        support_input.body_start_y_word =
            signed_high_word(game->arcade_body_start_y_q19);
        if (evidence_valid) {
            memcpy(support_input.terrain.edge_flag,
                   evidence.terrain.edge_flag,
                   sizeof(support_input.terrain.edge_flag));
            memcpy(support_input.terrain.edge_height,
                   evidence.terrain.edge_height,
                   sizeof(support_input.terrain.edge_height));
            support_input.terrain.corner_bits = evidence.terrain.corner_bits;
            memcpy(support_input.terrain.corner_height,
                   evidence.terrain.corner_height,
                   sizeof(support_input.terrain.corner_height));
            support_input.terrain.floor_z = evidence.floor_z;
            support_input.terrain.gradient_x = evidence.gradient_x;
            support_input.terrain.gradient_y = evidence.gradient_y;
        }
        /* An unresolved bound corner is not void geometry: fail closed. */
        if (!evidence_valid) {
            support_input.terrain.floor_z = 0;
        }
        arcade_exact_result = arcade_physics_resolve_support_body(
            &support_input);
        game->arcade_vertical_body = arcade_exact_result.vertical;
        game->arcade_support_state = arcade_exact_result.memory.state;
        game->arcade_support_saved_mask =
            arcade_exact_result.memory.saved_mask;
        game->arcade_support_saved_grid_x =
            arcade_exact_result.memory.saved_grid_x;
        game->arcade_support_saved_grid_y =
            arcade_exact_result.memory.saved_grid_y;
        game->arcade_support_surface_tag =
            arcade_exact_result.memory.surface_tag;
        if (evidence_valid) {
            arcade_physics_apply_terrain_push(
                &game->arcade_planar_body, &support_input.terrain,
                support_input.x_word, support_input.y_word);
        }
        finish_arcade_planar_body_gradients(
            game, game->arcade_support_state,
            evidence_valid ? evidence.gradient_x : 0,
            evidence_valid ? evidence.gradient_y : 0);
        supported = game->arcade_support_state == ARCADE_SUPPORT_GROUNDED;
        landed = supported;
        arcade_exact_landing = arcade_exact_result.landed;
        game->marble_position.z = arcade_contact_z_position_to_world(
            game->arcade_vertical_body.position_z) + game->marble_radius;
    }

    on_surface = native_game_surface_sample(
        game, false, game->marble_position.x,
        game->marble_position.y, &sample);
    if (arcade_exact_course) {
        Vec3 normal = {0, 0, 1};
        Vec3 surface_velocity = {0, 0, 0};
        SurfaceMaterial material = SURFACE_STONE;
        float impact_speed;
        bool will_shatter = false;

        if (on_surface) {
            surface_index = sample.surface_index;
            normal = sample.normal;
            surface_velocity = sample.surface_velocity;
            material = sample.material;
        }
        impact_speed = fmaxf(
            0, -vec3_dot(vec3_sub(game->marble_velocity, surface_velocity),
                         normal));
        if (supported) {
            float normal_z = normal.z > 0.000001f ? normal.z : 1.0f;
            game->marble_position.z = arcade_contact_z_position_to_world(
                game->arcade_vertical_body.position_z) +
                game->marble_radius / normal_z;
            game->marble_velocity.z = 0;
            game->fall_time = 0;
            game->current_surface = surface_index;
            if (on_surface) {
                game->current_course_face = sample.course_asset
                                                ? sample.course_face
                                                : native_course_invalid_face_ref();
            }
        }
        if (arcade_exact_landing) {
            arcade_stun_added = true;
            will_shatter = !arcade_physics_add_stun(
                &game->arcade_stun,
                arcade_exact_result.landing_severity);
            if (!will_shatter && impact_speed > 1.25f) {
                emit_event(game, GAME_EVENT_IMPACT,
                           game->marble_position, normal, impact_speed,
                           surface_index, material);
            }
            if (will_shatter) {
                game->dizzy_time = 0;
                game->dizzy_severity = 0;
                game->arcade_stun = (ArcadeStunState){0};
                game->shatter_time = shatter_duration;
                game->shatter_position = game->marble_position;
                game->previous_marble_position = game->marble_position;
                game->marble_velocity = (Vec3){0, 0, 0};
                game->marble_angular_velocity = (Vec3){0, 0, 0};
                game->grounded = false;
                shattered = true;
                emit_event(game, GAME_EVENT_SHATTER,
                           game->marble_position, normal, impact_speed,
                           surface_index, material);
            } else if (!arcade_stun_was_active) {
                emit_event(game, GAME_EVENT_DIZZY,
                           game->marble_position, normal, impact_speed,
                           surface_index, material);
            }
        }
        if (!shattered && supported && on_surface &&
            (sample.course_asset
                 ? !course_faces_share_cell(sample.course_face,
                                            previous_course_face)
                 : surface_index != previous_surface)) {
            emit_event(game, GAME_EVENT_SURFACE_CHANGE,
                       game->marble_position, normal, impact_speed,
                       surface_index, material);
            if (!sample.dynamic && game->level->local_respawn_enabled) {
                Vec3 next_candidate;
                if (local_respawn_position(game, &sample, &next_candidate)) {
                    if (native_course_face_ref_valid(
                            game->local_respawn_previous_face) &&
                        !course_faces_share_cell(
                            game->local_respawn_previous_face,
                            sample.course_face)) {
                        game->checkpoint = game->local_respawn_previous;
                        game->checkpoint_course_face =
                            game->local_respawn_previous_face;
                    }
                    game->local_respawn_previous =
                        game->local_respawn_candidate;
                    game->local_respawn_previous_face =
                        game->local_respawn_candidate_face;
                    game->local_respawn_candidate = next_candidate;
                    game->local_respawn_candidate_face = sample.course_face;
                }
            } else if (!sample.dynamic &&
                       sample_is_safe_checkpoint(game->level, &sample)) {
                game->checkpoint = game->marble_position;
                game->checkpoint_course_face = sample.course_asset
                                                   ? sample.course_face
                                                   : native_course_invalid_face_ref();
                emit_event(game, GAME_EVENT_CHECKPOINT,
                           game->marble_position, normal, 0,
                           surface_index, material);
            }
        }
        goto arcade_contact_resolved;
    }
    if (on_surface) {
        surface_index = sample.surface_index;
        SurfaceMaterial material = sample.material;
        Vec3 normal = sample.normal;
        Vec3 relative_velocity = vec3_sub(
            game->marble_velocity, sample.surface_velocity);
        float distance =
            (game->marble_position.z - sample.height) * normal.z;
        float penetration = game->marble_radius - distance;
        float normal_speed = vec3_dot(relative_velocity, normal);
        float dynamic_skin = contact_skin +
                             fabsf(sample.surface_velocity.z) * dt;
        if (game->level->arcade_physics_enabled) {
            dynamic_skin = fmaxf(
                dynamic_skin,
                (arcade_support_drop_raw / 32.0f) * normal.z);
        }
        if (distance <= game->marble_radius + dynamic_skin &&
            distance >= -game->marble_radius && normal_speed <= 1.0f) {
            float impact_speed = fmaxf(0, -normal_speed);
            float downward_speed = fmaxf(
                0, -(game->marble_velocity.z - sample.surface_velocity.z));
            float air_time = game->fall_time;
            bool real_fall;
            bool will_shatter = false;
            float restitution;
            uint8_t arcade_severity = 0;
            if (game->level->arcade_physics_enabled &&
                arcade_previous_support == ARCADE_SUPPORT_AIRBORNE) {
                float landing_center_z =
                    sample.height + game->marble_radius / normal.z;
                int32_t landing_z_q16 = rounded_i32(
                    (double)landing_center_z * arcade_z_units_per_world);
                arcade_severity = arcade_physics_landing_severity(
                    game->arcade_grounded_z_q16, landing_z_q16);
                arcade_stun_added = true;
                will_shatter = !arcade_physics_add_stun(
                    &game->arcade_stun, arcade_severity);
            }
            real_fall = game->level->arcade_physics_enabled
                            ? arcade_stun_added
                            : game->air_max_clearance >=
                                  real_flight_clearance ||
                                  (game->air_over_void &&
                                   game->air_peak_z -
                                           game->marble_position.z >=
                                       real_fall_height);
            if (!game->level->arcade_physics_enabled) {
                will_shatter = !was_grounded && real_fall &&
                                     impact_speed >= shatter_impact_speed &&
                                     downward_speed >=
                                         shatter_min_downward_speed &&
                                     air_time >= shatter_min_air_time;
            }
            restitution = game->level->arcade_physics_enabled
                              ? 0
                              : impact_speed > 0.9f
                                    ? material_restitution(material) : 0;
            if (penetration > 0 ||
                game->level->arcade_physics_enabled) {
                game->marble_position = vec3_add(
                    game->marble_position, vec3_scale(normal, penetration));
                if ((barrier_result.terrain_step_axes &
                     NATIVE_COURSE_BARRIER_AXIS_X) != 0) {
                    game->marble_position.x =
                        barrier_result.terrain_step_position.x;
                }
                if ((barrier_result.terrain_step_axes &
                     NATIVE_COURSE_BARRIER_AXIS_Y) != 0) {
                    game->marble_position.y =
                        barrier_result.terrain_step_position.y;
                }
            }
            if (normal_speed < 0) {
                game->marble_velocity = vec3_sub(
                    game->marble_velocity,
                    vec3_scale(normal, (1.0f + restitution) * normal_speed));
            }
            landed = impact_speed <= 0.9f ||
                     vec3_dot(vec3_sub(game->marble_velocity,
                                       sample.surface_velocity), normal) < 0.45f;
            if (game->level->arcade_physics_enabled) {
                landed = true;
                sync_arcade_vertical_body(game);
                finish_arcade_planar_body(
                    game, &sample, ARCADE_SUPPORT_GROUNDED);
            }
            game->grounded = landed;
            game->fall_time = 0;
            game->current_surface = surface_index;
            game->current_course_face = sample.course_asset
                                            ? sample.course_face
                                            : native_course_invalid_face_ref();
            if (!will_shatter && impact_speed > 1.25f) {
                emit_event(game, GAME_EVENT_IMPACT, game->marble_position,
                           normal, impact_speed, surface_index, material);
            }
            if (will_shatter) {
                game->dizzy_time = 0;
                game->dizzy_severity = 0;
                game->arcade_stun = (ArcadeStunState){0};
                game->shatter_time = shatter_duration;
                game->shatter_position = game->marble_position;
                game->previous_marble_position = game->marble_position;
                game->marble_velocity = (Vec3){0, 0, 0};
                game->marble_angular_velocity = (Vec3){0, 0, 0};
                game->grounded = false;
                shattered = true;
                emit_event(game, GAME_EVENT_SHATTER, game->marble_position,
                           normal, impact_speed, surface_index, material);
            } else if ((game->level->arcade_physics_enabled
                            ? arcade_stun_added
                            : !was_grounded && real_fall) &&
                       (game->level->arcade_physics_enabled ||
                        game->air_start_z - game->marble_position.z >=
                            dizzy_min_drop)) {
                const bool already_dizzy =
                    game->level->arcade_physics_enabled
                        ? arcade_stun_was_active
                        : game->dizzy_time > 0;
                if (!game->level->arcade_physics_enabled) {
                    float added_severity =
                        (game->air_start_z - game->marble_position.z) *
                        dizzy_severity_per_unit;
                    game->dizzy_severity = fminf(
                        dizzy_max_severity,
                        game->dizzy_time * 30.0f + added_severity);
                    game->dizzy_time = game->dizzy_severity / 30.0f;
                }
                if (!already_dizzy) {
                    emit_event(game, GAME_EVENT_DIZZY, game->marble_position,
                               normal, impact_speed, surface_index, material);
                }
            }
            if (!shattered &&
                (sample.course_asset
                     ? !course_faces_share_cell(sample.course_face,
                                                previous_course_face)
                     : surface_index != previous_surface)) {
                emit_event(game, GAME_EVENT_SURFACE_CHANGE, game->marble_position,
                           normal, impact_speed, surface_index, material);
                if (!sample.dynamic &&
                    game->level->local_respawn_enabled) {
                    Vec3 next_candidate;
                    if (local_respawn_position(
                            game, &sample, &next_candidate)) {
                        if (native_course_face_ref_valid(
                                game->local_respawn_previous_face) &&
                            !course_faces_share_cell(
                                game->local_respawn_previous_face,
                                sample.course_face)) {
                            game->checkpoint =
                                game->local_respawn_previous;
                            game->checkpoint_course_face =
                                game->local_respawn_previous_face;
                        }
                        game->local_respawn_previous =
                            game->local_respawn_candidate;
                        game->local_respawn_previous_face =
                            game->local_respawn_candidate_face;
                        game->local_respawn_candidate = next_candidate;
                        game->local_respawn_candidate_face =
                            sample.course_face;
                    }
                } else if (!sample.dynamic &&
                           sample_is_safe_checkpoint(game->level, &sample)) {
                    game->checkpoint = game->marble_position;
                    game->checkpoint_course_face = sample.course_asset
                                                       ? sample.course_face
                                                       : native_course_invalid_face_ref();
                    emit_event(game, GAME_EVENT_CHECKPOINT, game->marble_position,
                               normal, 0, surface_index, material);
                }
            }
        }
    }

arcade_contact_resolved:

    if (shattered) {
        if (game->mode == GAME_PLAYING) {
            advance_race_clock(game, dt);
        }
        return;
    }

    if (!landed && !supported) {
        NativeSurfaceSample below;
        if (game->level->arcade_physics_enabled && was_grounded &&
            !launched && !game->arcade_vertical_airborne) {
            /* A terrain plane's slope-derived Z is support motion, not a jump. */
            game->marble_velocity.z = 0;
        }
        game->grounded = false;
        if (game->level->arcade_physics_enabled && !arcade_exact_course) {
            ArcadeSupportState next_support = arcade_previous_support;
            if (next_support == ARCADE_SUPPORT_GROUNDED) {
                next_support = ARCADE_SUPPORT_EDGE;
            } else {
                next_support = ARCADE_SUPPORT_AIRBORNE;
            }
            if (next_support != arcade_previous_support) {
                game->arcade_vertical_body.position_z = rounded_i32(
                    (double)game->marble_position.z *
                    arcade_z_units_per_world);
                game->arcade_vertical_body.velocity_z =
                    -ARCADE_PHYSICS_GRAVITY_STEP;
            }
            finish_arcade_planar_body(game, NULL, next_support);
        }
        resolve_edge_contacts(game);
        if (game->fall_time == 0) {
            game->air_peak_z = game->marble_position.z;
            game->air_start_z = game->marble_position.z;
            game->air_max_clearance = 0;
            game->air_over_void = false;
        }
        game->air_peak_z = fmaxf(game->air_peak_z, game->marble_position.z);
        if (native_game_surface_sample(game, true, game->marble_position.x,
                                       game->marble_position.y, &below)) {
            game->air_max_clearance = fmaxf(
                game->air_max_clearance,
                game->marble_position.z - game->marble_radius - below.height);
        } else {
            game->air_over_void = true;
        }
        game->fall_time += game->level->arcade_physics_enabled
                               ? arcade_body_seconds
                               : dt;
    }

    if (game->level->arcade_physics_enabled && !shattered) {
        arcade_physics_finish_stun_body(
            &game->arcade_stun, arcade_stun_added,
            arcade_stun_was_active);
        update_arcade_stun_presentation(game);
    }

arcade_interpolation_only:

    if (game->level->arcade_physics_enabled &&
        !arcade_body_completed) {
        if (game->mode == GAME_PLAYING) {
            advance_race_clock(game, dt);
        }
        return;
    }

    if (game->mode != GAME_PLAYING) {
        return;
    }

    update_bumpers(game);
    if (!update_steelie(game, dt)) {
        update_steelie_player_collision(game);
    }
    if (update_hazards(game, dt)) {
        advance_race_clock(game, dt);
        return;
    }
    step_arcade_actors_and_post_body(game, arcade_exact_course);
    if (game->shatter_time > 0.0f) {
        advance_race_clock(game, dt);
        return;
    }
    if (arcade_exact_course) {
        /* ROM 0x12490/0x1269E: state 2 and wrapped saved z - z > 0x800000. */
        if (arcade_physics_height_fall(
                game->arcade_support_state,
                game->arcade_grounded_z_q16,
                game->arcade_vertical_body.position_z)) {
            respawn(game, true);
        }
    } else if (game->marble_position.z < -14.0f ||
               game->fall_time > 1.10f) {
        respawn(game, true);
    }

    advance_race_clock(game, dt);
    if (game->mode == GAME_PLAYING && finish_triggered(game)) {
        game->mode = GAME_FINISHED;
        game->finish_time = game->elapsed;
        begin_arcade_finish_script(game);
        emit_event(game, GAME_EVENT_FINISH, game->marble_position,
                   (Vec3){0, 0, 1}, game->time_remaining,
                   game->current_surface,
                   game_surface_material(game));
    }
}

void native_game_update_controls(NativeGame *game, float dt,
                                 NativeControls controls)
{
    float magnitude = hypotf(controls.move_x, controls.move_y);
    bool start_pressed = (controls.actions & INPUT_START) != 0 &&
                         (game->previous_input & INPUT_START) == 0;
    bool restart_pressed = (controls.actions & INPUT_RESTART) != 0 &&
                           (game->previous_input & INPUT_RESTART) == 0;
    if (magnitude > 1.0f) {
        controls.move_x /= magnitude;
        controls.move_y /= magnitude;
    }
    game->event_count = 0;
    game->previous_marble_position = game->marble_position;
    game->previous_marble_orientation = game->marble_orientation;
    game->previous_steelie_position = game->steelie_position;
    game->previous_steelie2_position = game->steelie2_position;
    game->previous_steelie_orientation = game->steelie_orientation;
    for (size_t i = 0; i < game->hazard_count; ++i) {
        game->hazards[i].previous_position = game->hazards[i].position;
    }
    for (size_t i = 0; i < game->wave_ramp_count; ++i) {
        game->wave_ramps[i].previous_tick = game->wave_ramps[i].tick;
    }
    if (game->dizzy_time > 0 &&
        !game->level->arcade_physics_enabled) {
        game->dizzy_time = fmaxf(0, game->dizzy_time - dt);
    }
    if (game->mode == GAME_TITLE) {
        if (start_pressed) {
            native_game_start(game);
        }
    } else if (restart_pressed ||
               ((game->mode == GAME_FINISHED || game->mode == GAME_TIME_UP) && start_pressed)) {
        native_game_start_with_carry(game, game->time_carried);
    } else if (game->player_captured) {
        if (game->mode == GAME_PLAYING && game->countdown_time <= 0) {
            step_arcade_stream_and_dynamic_120hz(game);
        }
        update_hazard_capture(game, dt);
    } else if (game->shatter_time > 0) {
        if (game->mode == GAME_PLAYING && game->countdown_time <= 0) {
            step_arcade_stream_and_dynamic_120hz(game);
        }
        game->shatter_time = fmaxf(0, game->shatter_time - dt);
        if (game->mode == GAME_PLAYING) {
            advance_race_clock(game, dt);
            if (game->shatter_time == 0 && game->mode == GAME_PLAYING) {
                respawn(game, false);
            }
        }
    } else if (game->mode == GAME_PLAYING) {
        if (game->respawn_cue_time > 0) {
            step_arcade_stream_and_dynamic_120hz(game);
            if (game->respawn_cue_time > dt) {
                game->respawn_cue_time -= dt;
            } else {
                game->respawn_cue_time = 0;
            }
            advance_race_clock(game, dt);
        } else if (game->countdown_time > 0) {
            if (game->countdown_time > dt) {
                game->countdown_time -= dt;
            } else {
                game->countdown_time = 0;
                game->race_start_cue_time = 0.65f;
            }
        } else {
            if (game->race_start_cue_time > 0) {
                game->race_start_cue_time =
                    fmaxf(0, game->race_start_cue_time - dt);
            }
            step_arcade_stream_and_dynamic_120hz(game);
            update_playing(game, dt, controls.move_x, controls.move_y);
        }
    } else if (game->mode == GAME_FINISHED &&
               game->level->finish_rollthrough_enabled) {
        if (arcade_finish_script_configured(game)) {
            if (game->arcade_finish_body_steps_remaining > 0 ||
                game->arcade_body_time > 0.000001f) {
                update_playing(game, dt, 0, 0);
                if (game->arcade_finish_body_steps_remaining == 0 &&
                    game->arcade_body_time <= 0.000001f) {
                    stop_arcade_finish_script(game);
                }
            }
        } else {
            update_playing(game, dt, 0, 0);
        }
    }
    update_exact_course_rolling(game, dt);
    game->marble_orientation = quaternion_integrate(
        game->marble_orientation, game->marble_angular_velocity, dt);
    game->camera_x += (game->marble_position.x - game->camera_x) * fminf(1.0f, dt * 3.5f);
    game->camera_y += (game->marble_position.y - game->camera_y) * fminf(1.0f, dt * 3.5f);
    game->previous_input = controls.actions;
}

void native_game_update(NativeGame *game, float dt, uint32_t input)
{
    float screen_right = ((input & INPUT_RIGHT) != 0 ? 1.0f : 0.0f) -
                         ((input & INPUT_LEFT) != 0 ? 1.0f : 0.0f);
    float screen_down = ((input & INPUT_DOWN) != 0 ? 1.0f : 0.0f) -
                        ((input & INPUT_UP) != 0 ? 1.0f : 0.0f);
    NativeControls controls =
        native_controls_from_screen(screen_right, screen_down, input);
    native_game_update_controls(game, dt, controls);
}

void native_game_add_trackball_counts(NativeGame *game,
                                      int16_t trackball_x,
                                      int16_t trackball_y)
{
    if (game == NULL || game->level == NULL ||
        !game->level->arcade_physics_enabled ||
        game->mode != GAME_PLAYING || game->countdown_time > 0 ||
        game->player_captured || game->shatter_time > 0) {
        return;
    }
    game->arcade_trackball_x += trackball_x;
    game->arcade_trackball_y += trackball_y;
}

NativeControls native_controls_from_screen(float screen_right,
                                           float screen_down,
                                           uint32_t actions)
{
    NativeControls controls = {
        .move_x = marble_world_x(screen_right, screen_down),
        .move_y = marble_world_y(screen_right, screen_down),
        .actions = actions,
    };
    return controls;
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t size)
{
    const uint8_t *bytes = data;
    size_t i;
    for (i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

uint64_t native_game_state_hash(const NativeGame *game)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    uint64_t course_hash = game->level->course != NULL
                               ? game->level->course->content_hash
                               : 0;
    uint64_t dynamic_course_hash =
        native_course_dynamic_state_hash(&game->course_dynamic);
    hash = hash_bytes(hash, &course_hash, sizeof(course_hash));
    hash = hash_bytes(hash, &dynamic_course_hash,
                      sizeof(dynamic_course_hash));
    hash = hash_bytes(hash, &game->mode, sizeof(game->mode));
    hash = hash_bytes(hash, &game->marble_radius,
                      sizeof(game->marble_radius));
    hash = hash_bytes(hash, &game->marble_position, sizeof(game->marble_position));
    hash = hash_bytes(hash, &game->marble_velocity, sizeof(game->marble_velocity));
    hash = hash_bytes(hash, &game->marble_angular_velocity,
                      sizeof(game->marble_angular_velocity));
    hash = hash_bytes(hash, &game->level->arcade_physics_enabled,
                      sizeof(game->level->arcade_physics_enabled));
    hash = hash_bytes(hash, &game->level->local_respawn_enabled,
                      sizeof(game->level->local_respawn_enabled));
    hash = hash_bytes(hash, &game->level->finish_rollthrough_enabled,
                      sizeof(game->level->finish_rollthrough_enabled));
    hash = hash_bytes(hash, &game->level->finish_line_count,
                      sizeof(game->level->finish_line_count));
    for (size_t i = 0;
         game->level->finish_lines != NULL &&
         i < game->level->finish_line_count;
         ++i) {
        const NativeFinishLine *line = &game->level->finish_lines[i];
        hash = hash_bytes(hash, &line->axis, sizeof(line->axis));
        hash = hash_bytes(hash, &line->direction, sizeof(line->direction));
        hash = hash_bytes(hash, &line->coordinate, sizeof(line->coordinate));
        hash = hash_bytes(hash, &line->tangent_min,
                          sizeof(line->tangent_min));
        hash = hash_bytes(hash, &line->tangent_max,
                          sizeof(line->tangent_max));
    }
    hash = hash_bytes(hash, &game->level->arcade_finish_velocity_x_q19,
                      sizeof(game->level->arcade_finish_velocity_x_q19));
    hash = hash_bytes(hash, &game->level->arcade_finish_velocity_y_q19,
                      sizeof(game->level->arcade_finish_velocity_y_q19));
    hash = hash_bytes(hash, &game->level->arcade_finish_body_steps,
                      sizeof(game->level->arcade_finish_body_steps));
    hash = hash_bytes(hash, &game->arcade_planar_body,
                      sizeof(game->arcade_planar_body));
    hash = hash_bytes(hash, &game->arcade_body_start_x_q19,
                      sizeof(game->arcade_body_start_x_q19));
    hash = hash_bytes(hash, &game->arcade_body_start_y_q19,
                      sizeof(game->arcade_body_start_y_q19));
    hash = hash_bytes(hash, &game->arcade_body_start_z_q16,
                      sizeof(game->arcade_body_start_z_q16));
    hash = hash_bytes(hash, &game->arcade_vertical_body,
                      sizeof(game->arcade_vertical_body));
    hash = hash_bytes(hash, &game->arcade_grounded_z_q16,
                      sizeof(game->arcade_grounded_z_q16));
    hash = hash_bytes(hash, &game->arcade_stun,
                      sizeof(game->arcade_stun));
    hash = hash_bytes(hash, &game->arcade_support_state,
                      sizeof(game->arcade_support_state));
    hash = hash_bytes(hash, &game->arcade_support_saved_mask,
                      sizeof(game->arcade_support_saved_mask));
    hash = hash_bytes(hash, &game->arcade_support_saved_grid_x,
                      sizeof(game->arcade_support_saved_grid_x));
    hash = hash_bytes(hash, &game->arcade_support_saved_grid_y,
                      sizeof(game->arcade_support_saved_grid_y));
    hash = hash_bytes(hash, &game->arcade_support_surface_tag,
                      sizeof(game->arcade_support_surface_tag));
    hash = hash_bytes(hash, &game->arcade_body_time,
                      sizeof(game->arcade_body_time));
    hash = hash_bytes(hash, &game->arcade_trackball_x,
                      sizeof(game->arcade_trackball_x));
    hash = hash_bytes(hash, &game->arcade_trackball_y,
                      sizeof(game->arcade_trackball_y));
    hash = hash_bytes(hash, &game->marble_orientation,
                      sizeof(game->marble_orientation));
    hash = hash_bytes(hash, &game->checkpoint, sizeof(game->checkpoint));
    hash = hash_bytes(hash, &game->local_respawn_candidate,
                      sizeof(game->local_respawn_candidate));
    hash = hash_bytes(hash, &game->local_respawn_previous,
                      sizeof(game->local_respawn_previous));
    hash = hash_bytes(hash, &game->time_remaining, sizeof(game->time_remaining));
    hash = hash_bytes(hash, &game->time_carried, sizeof(game->time_carried));
    hash = hash_bytes(hash, &game->time_bonus, sizeof(game->time_bonus));
    hash = hash_bytes(hash, &game->elapsed, sizeof(game->elapsed));
    hash = hash_bytes(hash, &game->countdown_time,
                      sizeof(game->countdown_time));
    hash = hash_bytes(hash, &game->race_start_cue_time,
                      sizeof(game->race_start_cue_time));
    hash = hash_bytes(hash, &game->respawn_cue_time,
                      sizeof(game->respawn_cue_time));
    hash = hash_bytes(hash, &game->dizzy_time, sizeof(game->dizzy_time));
    hash = hash_bytes(hash, &game->dizzy_severity, sizeof(game->dizzy_severity));
    hash = hash_bytes(hash, &game->air_start_z, sizeof(game->air_start_z));
    hash = hash_bytes(hash, &game->shatter_time, sizeof(game->shatter_time));
    hash = hash_bytes(hash, &game->shatter_position,
                      sizeof(game->shatter_position));
    hash = hash_bytes(hash, &game->fall_time, sizeof(game->fall_time));
    hash = hash_bytes(hash, &game->air_peak_z, sizeof(game->air_peak_z));
    hash = hash_bytes(hash, &game->air_max_clearance,
                      sizeof(game->air_max_clearance));
    hash = hash_bytes(hash, &game->air_over_void,
                      sizeof(game->air_over_void));
    hash = hash_bytes(hash, &game->finish_time, sizeof(game->finish_time));
    hash = hash_bytes(hash, &game->arcade_finish_body_steps_remaining,
                      sizeof(game->arcade_finish_body_steps_remaining));
    hash = hash_bytes(hash, &game->camera_x, sizeof(game->camera_x));
    hash = hash_bytes(hash, &game->camera_y, sizeof(game->camera_y));
    hash = hash_bytes(hash, &game->current_surface,
                      sizeof(game->current_surface));
    hash = hash_bytes(hash, &game->current_course_face,
                      sizeof(game->current_course_face));
    hash = hash_bytes(hash, &game->checkpoint_course_face,
                      sizeof(game->checkpoint_course_face));
    hash = hash_bytes(hash, &game->local_respawn_candidate_face,
                      sizeof(game->local_respawn_candidate_face));
    hash = hash_bytes(hash, &game->local_respawn_previous_face,
                      sizeof(game->local_respawn_previous_face));
    hash = hash_bytes(hash, &game->grounded, sizeof(game->grounded));
    hash = hash_bytes(hash, &game->arcade_vertical_airborne,
                      sizeof(game->arcade_vertical_airborne));
    hash = hash_bytes(hash, &game->previous_input,
                      sizeof(game->previous_input));
    hash = hash_bytes(hash, &game->hazard_count, sizeof(game->hazard_count));
    for (size_t i = 0; i < game->hazard_count; ++i) {
        const NativeHazardState *hazard = &game->hazards[i];
        hash = hash_bytes(hash, &hazard->type, sizeof(hazard->type));
        hash = hash_bytes(hash, &hazard->phase, sizeof(hazard->phase));
        hash = hash_bytes(hash, &hazard->position, sizeof(hazard->position));
        hash = hash_bytes(hash, &hazard->hop_start, sizeof(hazard->hop_start));
        hash = hash_bytes(hash, &hazard->hop_target, sizeof(hazard->hop_target));
        hash = hash_bytes(hash, &hazard->phase_time,
                          sizeof(hazard->phase_time));
        hash = hash_bytes(hash, &hazard->effective_radius,
                          sizeof(hazard->effective_radius));
        hash = hash_bytes(hash, &hazard->surface_index,
                          sizeof(hazard->surface_index));
        hash = hash_bytes(hash, &hazard->active, sizeof(hazard->active));
        hash = hash_bytes(hash, &hazard->touching_player,
                          sizeof(hazard->touching_player));
        if (game->level->hazards != NULL && i < game->level->hazard_count) {
            const NativeHazardSpec *spec = &game->level->hazards[i];
            hash = hash_bytes(hash, &spec->home, sizeof(spec->home));
            hash = hash_bytes(hash, &spec->surface_index,
                              sizeof(spec->surface_index));
            hash = hash_bytes(hash, &spec->radius, sizeof(spec->radius));
            hash = hash_bytes(hash, &spec->activation_radius,
                              sizeof(spec->activation_radius));
            hash = hash_bytes(hash, &spec->chase_radius,
                              sizeof(spec->chase_radius));
            hash = hash_bytes(hash, &spec->hop_distance,
                              sizeof(spec->hop_distance));
            hash = hash_bytes(hash, &spec->hop_height, sizeof(spec->hop_height));
            hash = hash_bytes(hash, &spec->windup_duration,
                              sizeof(spec->windup_duration));
            hash = hash_bytes(hash, &spec->flight_duration,
                              sizeof(spec->flight_duration));
            hash = hash_bytes(hash, &spec->recover_duration,
                              sizeof(spec->recover_duration));
            hash = hash_bytes(hash, &spec->capture_duration,
                              sizeof(spec->capture_duration));
            hash = hash_bytes(hash, &spec->path_end, sizeof(spec->path_end));
            hash = hash_bytes(hash, &spec->hold_duration,
                              sizeof(spec->hold_duration));
            hash = hash_bytes(hash, &spec->dissolve_duration,
                              sizeof(spec->dissolve_duration));
            hash = hash_bytes(hash, &spec->impulse, sizeof(spec->impulse));
        }
    }
    hash = hash_bytes(hash, &game->wave_ramp_count,
                      sizeof(game->wave_ramp_count));
    for (size_t i = 0; i < game->wave_ramp_count; ++i) {
        const NativeWaveRampState *state = &game->wave_ramps[i];
        const NativeWaveRampSpec *spec = &game->level->wave_ramps[i];
        hash = hash_bytes(hash, &state->previous_tick,
                          sizeof(state->previous_tick));
        hash = hash_bytes(hash, &state->tick, sizeof(state->tick));
        hash = hash_bytes(hash, &state->launch_cooldown_ticks,
                          sizeof(state->launch_cooldown_ticks));
        hash = hash_bytes(hash, &state->active, sizeof(state->active));
        hash = hash_bytes(hash, &spec->owner_surface_index,
                          sizeof(spec->owner_surface_index));
        hash = hash_bytes(hash, &spec->x0, sizeof(spec->x0));
        hash = hash_bytes(hash, &spec->y0, sizeof(spec->y0));
        hash = hash_bytes(hash, &spec->x1, sizeof(spec->x1));
        hash = hash_bytes(hash, &spec->y1, sizeof(spec->y1));
        hash = hash_bytes(hash, &spec->direction,
                          sizeof(spec->direction));
        hash = hash_bytes(hash, &spec->blend_width,
                          sizeof(spec->blend_width));
        hash = hash_bytes(hash, &spec->amplitude, sizeof(spec->amplitude));
        hash = hash_bytes(hash, &spec->period_ticks,
                          sizeof(spec->period_ticks));
        hash = hash_bytes(hash, &spec->launch_threshold,
                          sizeof(spec->launch_threshold));
        hash = hash_bytes(hash, &spec->launch_speed,
                          sizeof(spec->launch_speed));
        hash = hash_bytes(hash, &spec->cell_size, sizeof(spec->cell_size));
    }
    hash = hash_bytes(hash, &game->hazard_capture_time,
                      sizeof(game->hazard_capture_time));
    hash = hash_bytes(hash, &game->hazard_capture_duration,
                      sizeof(game->hazard_capture_duration));
    hash = hash_bytes(hash, &game->hazard_capture_start,
                      sizeof(game->hazard_capture_start));
    hash = hash_bytes(hash, &game->capturing_hazard,
                      sizeof(game->capturing_hazard));
    hash = hash_bytes(hash, &game->player_captured,
                      sizeof(game->player_captured));
    hash = hash_bytes(hash, &game->steelie_active,
                      sizeof(game->steelie_active));
    hash = hash_bytes(hash, &game->steelie_chasing,
                      sizeof(game->steelie_chasing));
    hash = hash_bytes(hash, &game->steelie_grounded,
                      sizeof(game->steelie_grounded));
    hash = hash_bytes(hash, &game->steelie_touching_player,
                      sizeof(game->steelie_touching_player));
    hash = hash_bytes(hash, &game->steelie_position,
                      sizeof(game->steelie_position));
    hash = hash_bytes(hash, &game->steelie_velocity,
                      sizeof(game->steelie_velocity));
    hash = hash_bytes(hash, &game->steelie_angular_velocity,
                      sizeof(game->steelie_angular_velocity));
    hash = hash_bytes(hash, &game->steelie_orientation,
                      sizeof(game->steelie_orientation));
    hash = hash_bytes(hash, &game->steelie_fall_time,
                      sizeof(game->steelie_fall_time));
    hash = hash_bytes(hash, &game->steelie_recoil,
                      sizeof(game->steelie_recoil));
    hash = hash_bytes(hash, &game->steelie_wake_time,
                      sizeof(game->steelie_wake_time));
    hash = hash_bytes(hash, &game->steelie_radius,
                      sizeof(game->steelie_radius));
    hash = hash_bytes(hash, &game->steelie_surface,
                      sizeof(game->steelie_surface));
    if (game->level->has_arcade_race) {
        hash = hash_bytes(hash, &game->steelie2_active,
                          sizeof(game->steelie2_active));
        hash = hash_bytes(hash, &game->steelie2_position,
                          sizeof(game->steelie2_position));
        hash = hash_bytes(hash, &game->steelie2_radius,
                          sizeof(game->steelie2_radius));
        hash = hash_bytes(hash, &game->marble_hidden,
                          sizeof(game->marble_hidden));
        hash = hash_bytes(hash, &game->arcade_region_finished,
                          sizeof(game->arcade_region_finished));
        hash = hash_bytes(hash, &game->arcade_player_state,
                          sizeof(game->arcade_player_state));
        if (game->level->arcade_race == 2u) {
            hash = hash_bytes(hash, &game->arcade_intermediate_warp_hold,
                              sizeof(game->arcade_intermediate_warp_hold));
        }
        hash = hash_bytes(hash, &game->arcade_progress,
                          sizeof(game->arcade_progress));
        hash = hash_bytes(hash, &game->arcade_bonus_score,
                          sizeof(game->arcade_bonus_score));
        {
            uint64_t stream_hash =
                native_arcade_stream_state_hash(&game->arcade_stream);
            uint32_t actors_hash =
                native_arcade_actors_state_hash(&game->arcade_actors);
            hash = hash_bytes(hash, &stream_hash, sizeof(stream_hash));
            hash = hash_bytes(hash, &actors_hash, sizeof(actors_hash));
        }
    }
    hash = hash_bytes(hash, &game->falls, sizeof(game->falls));
    return hash;
}

