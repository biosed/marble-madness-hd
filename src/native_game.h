#ifndef MARBLE_NATIVE_GAME_H
#define MARBLE_NATIVE_GAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arcade_physics.h"
#include "native_arcade_actors.h"
#include "native_arcade_dispatch.h"
#include "native_arcade_dispatch_tables.h"
#include "native_arcade_later_tables.h"
#include "native_arcade_occupancy.h"
#include "native_arcade_player_lifecycle.h"
#include "native_arcade_progress.h"
#include "native_arcade_respawn.h"
#include "native_arcade_stream.h"
#include "native_course.h"
#include "native_course_dynamic.h"
#include "screen_basis.h"

typedef struct Vec3 {
    float x;
    float y;
    float z;
} Vec3;

typedef struct Quaternion {
    float x;
    float y;
    float z;
    float w;
} Quaternion;

typedef struct Rgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} Rgb;

typedef enum SurfaceMaterial {
    SURFACE_STONE,
    SURFACE_ICE,
    SURFACE_RUBBER,
    SURFACE_GOAL,
} SurfaceMaterial;

typedef struct CourseSurface {
    float x0;
    float y0;
    float x1;
    float y1;
    float z;
    float slope_x;
    float slope_y;
    SurfaceMaterial material;
    Rgb color;
} CourseSurface;

typedef struct Bumper {
    float x;
    float y;
    float radius;
    float impulse;
    Rgb color;
} Bumper;

typedef enum NativeHazardType {
    HAZARD_MARBLE_MUNCHER = 0,
    HAZARD_ACID_OOZE = 1,
    HAZARD_POPUP_BUMPER = 2,
} NativeHazardType;

typedef enum NativeHazardPhase {
    HAZARD_DORMANT = 0,
    HAZARD_WINDUP = 1,
    HAZARD_AIRBORNE = 2,
    HAZARD_RECOVER = 3,
    HAZARD_CAPTURE = 4,
    HAZARD_DISSOLVE = 5,
    HAZARD_MOVING = 6,
} NativeHazardPhase;

typedef struct NativeHazardSpec {
    NativeHazardType type;
    Vec3 home;
    unsigned surface_index;
    float radius;
    float activation_radius;
    float chase_radius;
    float hop_distance;
    float hop_height;
    float windup_duration;
    float flight_duration;
    float recover_duration;
    float capture_duration;
    Vec3 path_end;
    float hold_duration;
    float dissolve_duration;
    float impulse;
} NativeHazardSpec;

typedef struct NativeHazardState {
    NativeHazardType type;
    NativeHazardPhase phase;
    Vec3 previous_position;
    Vec3 position;
    Vec3 hop_start;
    Vec3 hop_target;
    float phase_time;
    /* Current world-space footprint; acid position.z is its deck-surface anchor. */
    float effective_radius;
    unsigned surface_index;
    bool active;
    bool touching_player;
} NativeHazardState;

typedef enum NativeWaveDirection {
    WAVE_POS_X = 0,
    WAVE_NEG_X = 1,
    WAVE_POS_Y = 2,
    WAVE_NEG_Y = 3,
} NativeWaveDirection;

typedef struct NativeWaveRampSpec {
    unsigned owner_surface_index;
    float x0;
    float y0;
    float x1;
    float y1;
    NativeWaveDirection direction;
    float blend_width;
    float amplitude;
    uint32_t period_ticks;
    float launch_threshold;
    float launch_speed;
    float cell_size;
} NativeWaveRampSpec;

typedef struct NativeWaveRampState {
    uint32_t previous_tick;
    uint32_t tick;
    uint32_t launch_cooldown_ticks;
    bool active;
} NativeWaveRampState;

typedef struct NativeSurfaceSample {
    float height;
    Vec3 normal;
    Vec3 surface_velocity;
    unsigned surface_index;
    unsigned wave_ramp_index;
    SurfaceMaterial material;
    uint32_t type_flags;
    uint16_t cell_flags;
    uint16_t region_id;
    NativeFaceRef course_face;
    bool dynamic;
    bool course_asset;
} NativeSurfaceSample;

typedef enum NativeFinishAxis {
    NATIVE_FINISH_AXIS_X = 0,
    NATIVE_FINISH_AXIS_Y = 1,
} NativeFinishAxis;

/*
 * A directional, half-open finish segment in world space.  Direction is +1
 * or -1 along axis; tangent_min is inclusive and tangent_max is exclusive.
 */
typedef struct NativeFinishLine {
    NativeFinishAxis axis;
    int direction;
    float coordinate;
    float tangent_min;
    float tangent_max;
} NativeFinishLine;

typedef struct NativeLevel {
    const char *name;
    const CourseSurface *surfaces;
    size_t surface_count;
    const Bumper *bumpers;
    size_t bumper_count;
    Vec3 spawn;
    Vec3 goal;
    float goal_radius;
    float time_limit;
    const NativeHazardSpec *hazards;
    size_t hazard_count;
    const NativeWaveRampSpec *wave_ramps;
    size_t wave_ramp_count;
    /* NULL keeps the legacy CourseSurface path during staged migration. */
    const NativeCourseAsset *course;
    /* Optional per-level radius; non-finite/non-positive keeps legacy 0.72. */
    float marble_radius;
    /*
     * Opt in to the fixed-point 30 Hz arcade motion adapter. Legacy bumpers,
     * hazards, wave ramps, and Steelie are excluded until their exact arcade
     * actor implementations can participate in the same body transaction.
     */
    bool arcade_physics_enabled;
    /* Keep two completed static course cells as local respawn history. */
    bool local_respawn_enabled;
    /* Keep simulating hands-off marble motion after the finish trigger. */
    bool finish_rollthrough_enabled;
    /* Optional exact finish crossings; absent levels keep the radial trigger. */
    const NativeFinishLine *finish_lines;
    size_t finish_line_count;
    /* Optional exact 30 Hz arcade finish script in signed Q19 body units. */
    int32_t arcade_finish_velocity_x_q19;
    int32_t arcade_finish_velocity_y_q19;
    uint32_t arcade_finish_body_steps;
    const NativeCourseDynamicSidecar *dynamic_sidecar;
    bool has_arcade_race;
    uint8_t arcade_race;
    const NativeArcadeRegionTable *arcade_region;
    const NativeArcadeRespawnTable *arcade_respawn;
    const NativeArcadeDispatcherTable *arcade_dispatcher;
} NativeLevel;

typedef enum GameMode {
    GAME_TITLE,
    GAME_PLAYING,
    GAME_FINISHED,
    GAME_TIME_UP,
} GameMode;

typedef enum NativeGameEventType {
    GAME_EVENT_IMPACT,
    GAME_EVENT_DIZZY,
    GAME_EVENT_SHATTER,
    GAME_EVENT_SURFACE_CHANGE,
    GAME_EVENT_BUMPER_HIT,
    GAME_EVENT_CHECKPOINT,
    GAME_EVENT_FALL,
    GAME_EVENT_FINISH,
    /* One-shot actor phase edge; see actor/hazard fields on the event. */
    GAME_EVENT_HAZARD_PHASE,
} NativeGameEventType;

#define NATIVE_GAME_NO_ACTOR UINT32_MAX

typedef struct NativeGameEvent {
    NativeGameEventType type;
    Vec3 position;
    Vec3 normal;
    float strength;
    unsigned surface_index;
    SurfaceMaterial material;
    uint32_t actor_index;
    NativeHazardType hazard_type;
    NativeHazardPhase hazard_phase;
} NativeGameEvent;

enum {
    NATIVE_GAME_MAX_EVENTS = 32,
    NATIVE_GAME_MAX_HAZARDS = 8,
    NATIVE_GAME_MAX_WAVE_RAMPS = 4,
};

enum NativeInput {
    INPUT_UP = 1u << 0,
    INPUT_DOWN = 1u << 1,
    INPUT_LEFT = 1u << 2,
    INPUT_RIGHT = 1u << 3,
    INPUT_START = 1u << 4,
    INPUT_RESTART = 1u << 5,
};

typedef struct NativeControls {
    float move_x;
    float move_y;
    uint32_t actions;
} NativeControls;

NativeControls native_controls_from_screen(float screen_right,
                                           float screen_down,
                                           uint32_t actions);

/*
 * Validation predicate for the staged 30 Hz adapter.  Unsupported legacy
 * actor metadata is suppressed at runtime; true means the level does not rely
 * on that suppression.  The predicate is advisory for non-arcade levels.
 */
static inline bool native_level_arcade_actor_contract_valid(
    const NativeLevel *level)
{
    if (level == NULL) return false;
    if (!level->arcade_physics_enabled) return true;
    return level->bumper_count == 0 && level->hazard_count == 0 &&
           level->wave_ramp_count == 0;
}

typedef struct NativeGame {
    const NativeLevel *level;
    GameMode mode;
    Vec3 previous_marble_position;
    Vec3 marble_position;
    Vec3 marble_velocity;
    Vec3 marble_angular_velocity;
    ArcadePlanarBody arcade_planar_body;
    int32_t arcade_body_start_x_q19;
    int32_t arcade_body_start_y_q19;
    int32_t arcade_body_start_z_q16;
    ArcadeVerticalBody arcade_vertical_body;
    int32_t arcade_grounded_z_q16;
    ArcadeStunState arcade_stun;
    ArcadeSupportState arcade_support_state;
    uint8_t arcade_support_saved_mask;
    int16_t arcade_support_saved_grid_x;
    int16_t arcade_support_saved_grid_y;
    uint8_t arcade_support_surface_tag;
    float arcade_body_time;
    int32_t arcade_trackball_x;
    int32_t arcade_trackball_y;
    Quaternion previous_marble_orientation;
    Quaternion marble_orientation;
    Vec3 checkpoint;
    Vec3 local_respawn_candidate;
    Vec3 local_respawn_previous;
    float marble_radius;
    float time_remaining;
    float time_carried;
    float time_bonus;
    float elapsed;
    float countdown_time;
    float race_start_cue_time;
    float respawn_cue_time;
    float dizzy_time;
    float dizzy_severity;
    float shatter_time;
    Vec3 shatter_position;
    NativeHazardState hazards[NATIVE_GAME_MAX_HAZARDS];
    size_t hazard_count;
    NativeWaveRampState wave_ramps[NATIVE_GAME_MAX_WAVE_RAMPS];
    size_t wave_ramp_count;
    /* Global terrain words persist across race setup/advance within a game. */
    NativeCourseDynamicRuntime course_dynamic;
    float hazard_capture_time;
    float hazard_capture_duration;
    Vec3 hazard_capture_start;
    unsigned capturing_hazard;
    float fall_time;
    float air_peak_z;
    float air_start_z;
    float air_max_clearance;
    bool air_over_void;
    float finish_time;
    uint32_t arcade_finish_body_steps_remaining;
    Vec3 previous_steelie_position;
    Vec3 steelie_position;
    Vec3 steelie_velocity;
    Vec3 steelie_angular_velocity;
    Quaternion previous_steelie_orientation;
    Quaternion steelie_orientation;
    float steelie_radius;
    float steelie_fall_time;
    float steelie_wake_time;
    float steelie_recoil;
    float camera_x;
    float camera_y;
    unsigned current_surface;
    NativeFaceRef current_course_face;
    NativeFaceRef checkpoint_course_face;
    NativeFaceRef local_respawn_candidate_face;
    NativeFaceRef local_respawn_previous_face;
    unsigned steelie_surface;
    unsigned falls;
    uint32_t previous_input;
    NativeGameEvent events[NATIVE_GAME_MAX_EVENTS];
    size_t event_count;
    bool grounded;
    bool arcade_vertical_airborne;
    bool player_captured;
    bool steelie_active;
    bool steelie_chasing;
    bool steelie_grounded;
    bool steelie_touching_player;
    NativeArcadeProgress arcade_progress;
    NativeArcadeStreamController arcade_stream;
    uint32_t arcade_stream_frame_counter;
    NativeArcadeActors arcade_actors;
    NativeArcadeDispatchSlots arcade_dispatch_slots;
    NativeArcadeDispatchTimers arcade_dispatch_timers;
    NativeArcadePlayerLifecycle arcade_lifecycle;
    uint8_t arcade_player_state;
    uint8_t arcade_silly_catapult_cooldown;
    uint8_t arcade_intermediate_warp_hold;
    bool arcade_region_finished;
    bool marble_hidden;
    bool steelie2_active;
    Vec3 previous_steelie2_position;
    Vec3 steelie2_position;
    float steelie2_radius;
    uint32_t arcade_bonus_score;
} NativeGame;

const NativeLevel *native_practice_level(void);
void native_game_init(NativeGame *game, const NativeLevel *level);
void native_game_start(NativeGame *game);
void native_game_start_with_carry(NativeGame *game, float carried_time);
bool native_game_advance_level(NativeGame *game, const NativeLevel *next_level);
void native_game_update(NativeGame *game, float dt, uint32_t input);
void native_game_update_controls(NativeGame *game, float dt,
                                 NativeControls controls);
/* Adds unaccelerated hardware counts in the arcade's planar X/Y axes. */
void native_game_add_trackball_counts(NativeGame *game,
                                      int16_t trackball_x,
                                      int16_t trackball_y);
bool native_level_height(const NativeLevel *level, float x, float y,
                         float *height, unsigned *surface_index);
bool native_wave_ramp_sample(const NativeLevel *level,
                             const NativeWaveRampSpec *spec, double tick,
                             float x, float y, NativeSurfaceSample *sample);
bool native_level_surface_sample(const NativeLevel *level,
                                 const NativeWaveRampState *wave_ramps,
                                 size_t wave_ramp_count, float x, float y,
                                 NativeSurfaceSample *sample);
bool native_game_surface_sample_at(const NativeGame *game, bool previous_tick,
                                   float x, float y,
                                   NativeSurfaceSample *sample);
uint64_t native_game_state_hash(const NativeGame *game);

#endif

