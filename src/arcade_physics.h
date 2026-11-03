#ifndef MARBLE_ARCADE_PHYSICS_H
#define MARBLE_ARCADE_PHYSICS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Deterministic reference model for the original 68010 planar physics.
 *
 * X/Y position and velocity use signed fixed point with 19 fractional bits.
 * One physics body normally runs every two VBLANKs (approximately 30 Hz).
 * This module deliberately preserves the integer quantization and update
 * order; it does not map keyboard/gamepad input into trackball counts and it
 * does not own collision detection.
 */
enum {
    ARCADE_PHYSICS_XY_SHIFT = 19,
    ARCADE_PHYSICS_Z_SHIFT = 16,
    ARCADE_PHYSICS_INPUT_GAIN = 0x160,
    ARCADE_PHYSICS_NORMAL_SPEED_CAP = 0x40000,
    ARCADE_PHYSICS_ALTERED_SPEED_CAP = 0x50000,
    ARCADE_PHYSICS_GRAVITY_STEP = 0x6000,
    ARCADE_PHYSICS_TERMINAL_FALL_SPEED = 0x50000,
};

typedef enum ArcadeDragMode {
    ARCADE_DRAG_DEFAULT = 0,
    ARCADE_DRAG_HIGH = 2,
    ARCADE_DRAG_ANISOTROPIC = 3,
    ARCADE_DRAG_BOOST = 4,
} ArcadeDragMode;

/* Object byte $36: supported, edge transition, and fully airborne. */
typedef enum ArcadeSupportState {
    ARCADE_SUPPORT_GROUNDED = 0,
    ARCADE_SUPPORT_EDGE = 1,
    ARCADE_SUPPORT_AIRBORNE = 2,
} ArcadeSupportState;

typedef struct ArcadePlanarBody {
    int32_t position_x;
    int32_t position_y;
    int32_t velocity_x;
    int32_t velocity_y;
} ArcadePlanarBody;

typedef struct ArcadeVerticalBody {
    int32_t position_z;
    int32_t velocity_z;
} ArcadeVerticalBody;

typedef struct ArcadePlanarStep {
    int8_t trackball_x;
    int8_t trackball_y;
    uint8_t player_state;
    int8_t loss_of_control_counter;
    bool input_enabled;
    ArcadeDragMode drag_mode;
    int16_t gradient_x;
    int16_t gradient_y;
    bool reverse_slope;
    bool airborne;
} ArcadePlanarStep;

/* Recoverable player state plus its object bytes $56/$57. */
typedef struct ArcadeStunState {
    uint8_t level;
    uint8_t target;
    bool active;
} ArcadeStunState;

uint32_t arcade_physics_approx_norm(int32_t x, int32_t y);

void arcade_physics_apply_input(ArcadePlanarBody *body,
                                int8_t trackball_x,
                                int8_t trackball_y,
                                uint8_t player_state,
                                int8_t loss_of_control_counter);

void arcade_physics_cap_velocity(ArcadePlanarBody *body,
                                 uint8_t player_state);

void arcade_physics_integrate(ArcadePlanarBody *body);

/*
 * Apply the original global diagonal playfield confinement after XY
 * integration.  previous_x/previous_y are the full pre-body Q19 positions.
 */
bool arcade_physics_apply_confinement(ArcadePlanarBody *body,
                                      int32_t previous_x,
                                      int32_t previous_y);

void arcade_physics_apply_drag(ArcadePlanarBody *body,
                               ArcadeDragMode mode);

void arcade_physics_apply_slope(ArcadePlanarBody *body,
                                int16_t gradient_x,
                                int16_t gradient_y,
                                bool reverse_slope);

void arcade_physics_planar_step(ArcadePlanarBody *body,
                                const ArcadePlanarStep *step);

/*
 * Split form of the exact body transaction.  Terrain/collision resolution
 * belongs between these calls: state 0 and 1 accept input, every state is
 * capped, and only a post-resolution state 0 receives drag and slope.
 */
void arcade_physics_begin_planar_body(ArcadePlanarBody *body,
                                      const ArcadePlanarStep *step,
                                      ArcadeSupportState support_state);
void arcade_physics_finish_planar_body(ArcadePlanarBody *body,
                                       const ArcadePlanarStep *step,
                                       ArcadeSupportState support_state);

int32_t arcade_physics_apply_gravity(int32_t velocity_z);

void arcade_physics_vertical_air_step(ArcadeVerticalBody *body);
void arcade_physics_vertical_edge_step(ArcadeVerticalBody *body);

uint8_t arcade_physics_landing_severity(int32_t grounded_z,
                                        int32_t landing_z);
bool arcade_physics_add_stun(ArcadeStunState *stun, uint8_t severity);
void arcade_physics_step_stun(ArcadeStunState *stun);
void arcade_physics_finish_stun_body(ArcadeStunState *stun,
                                     bool landing_added,
                                     bool was_active);
unsigned arcade_physics_stun_visible_bodies(const ArcadeStunState *stun);

#endif
