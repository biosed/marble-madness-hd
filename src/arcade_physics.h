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

/*
 * Exact inputs to ROM FUN_160F6.  The four cardinal entries are ordered west,
 * north, east, south; corner entries are north-west, north-east, south-east,
 * south-west.  floor_z is the signed 16.16 result of FUN_1CC62 and is a
 * contact-plane coordinate, not a rendered sphere-centre coordinate.
 */
typedef struct ArcadeSupportTerrain {
    uint8_t edge_flag[4];
    int16_t edge_height[4];
    uint8_t corner_bits;
    int16_t corner_height[4];
    int32_t floor_z;
    int16_t gradient_x;
    int16_t gradient_y;
} ArcadeSupportTerrain;

/* Persistent object fields $36/$37/$2E/$30/$58. */
typedef struct ArcadeSupportMemory {
    ArcadeSupportState state;
    uint8_t saved_mask;
    int16_t saved_grid_x;
    int16_t saved_grid_y;
    uint8_t surface_tag;
} ArcadeSupportMemory;

typedef struct ArcadeSupportBodyInput {
    ArcadeSupportMemory memory;
    ArcadeVerticalBody vertical;
    ArcadeSupportTerrain terrain;
    int32_t body_start_z;
    int32_t grounded_z;
    int16_t x_word;
    int16_t y_word;
    int16_t body_start_x_word;
    int16_t body_start_y_word;
} ArcadeSupportBodyInput;

typedef struct ArcadeSupportBodyResult {
    ArcadeSupportMemory memory;
    ArcadeVerticalBody vertical;
    /* Snapshot immediately after FUN_160F6, before caller late/landing gates. */
    ArcadeSupportMemory resolver_memory;
    ArcadeVerticalBody resolver_vertical;
    uint8_t edge_mask;
    uint8_t landing_severity;
    bool landed;
} ArcadeSupportBodyResult;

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

/* ROM 0x12490/0x1269E: only state 2 dies, after a wrapped signed-long
 * saved-ground minus current-Z difference strictly exceeds 0x800000. */
bool arcade_physics_height_fall(ArcadeSupportState support_state,
                                int32_t grounded_z, int32_t current_z);

uint8_t arcade_physics_landing_severity(int32_t grounded_z,
                                        int32_t landing_z);
bool arcade_physics_add_stun(ArcadeStunState *stun, uint8_t severity);
void arcade_physics_step_stun(ArcadeStunState *stun);
void arcade_physics_finish_stun_body(ArcadeStunState *stun,
                                     bool landing_added,
                                     bool was_active);
unsigned arcade_physics_stun_visible_bodies(const ArcadeStunState *stun);

/* Pure ROM 0x1612E..0x162E8 mask construction. */
uint8_t arcade_physics_support_edge_mask(
    const ArcadeSupportTerrain *terrain,
    int16_t x_word, int16_t y_word,
    int16_t body_start_x_word, int16_t body_start_y_word);

/*
 * Apply ROM FUN_1706C after support resolution and before grounded drag and
 * slope.  The push is independent of support state: qualifying positive
 * terrain edges/corners add their planar impulses with 32-bit wrapping.  The
 * ROM compares edge flags as signed bytes, and each corner tests its
 * same-index edge height rather than corner_height.
 */
void arcade_physics_apply_terrain_push(
    ArcadePlanarBody *body, const ArcadeSupportTerrain *terrain,
    int16_t x_word, int16_t y_word);

/*
 * One atomic player-body support transaction in ROM order: FUN_160F6, the
 * strict eight-raw body-start gate, then the state-2 plane landing gate.
 */
ArcadeSupportBodyResult arcade_physics_resolve_support_body(
    const ArcadeSupportBodyInput *input);

#endif
