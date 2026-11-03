#ifndef MARBLE_NATIVE_ARCADE_STREAM_H
#define MARBLE_NATIVE_ARCADE_STREAM_H

#include <stdbool.h>
#include <stdint.h>

enum {
    NATIVE_ARCADE_STREAM_PLAYER_COUNT = 2,
    NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN = 0x4000,
};

typedef enum NativeArcadeStreamSelector {
    NATIVE_ARCADE_STREAM_SELECT_MIN = 0,
    NATIVE_ARCADE_STREAM_SELECT_MAX = 1,
} NativeArcadeStreamSelector;

typedef enum NativeArcadeStreamSetupCounter {
    /* Direct setup/restart semantics. */
    NATIVE_ARCADE_STREAM_CLEAR_COUNTER = 0,
    /* Course-advance semantics. */
    NATIVE_ARCADE_STREAM_CARRY_COUNTER = 1,
} NativeArcadeStreamSetupCounter;

typedef struct NativeArcadeStreamSpec {
    int16_t axis_min;
    uint16_t axis_span;
    /* Caller-facing affine origin; player.z_high is already in raw space. */
    int16_t z_origin_high;
    uint8_t selector;
} NativeArcadeStreamSpec;

/*
 * Raw semantic inputs corresponding to the arcade player object.  X/Y/Z are
 * the signed high words of the arcade fixed-point positions.  The module does
 * not infer these state bytes from native gameplay state.
 */
typedef struct NativeArcadeStreamPlayer {
    int16_t x_high;
    int16_t y_high;
    int16_t z_high;
    int32_t velocity_x_q19;
    int32_t conditional_long;
    uint8_t active_byte;
    uint8_t state_byte;
    uint8_t mode_byte;
    uint8_t projection_byte;
    bool present;
} NativeArcadeStreamPlayer;

typedef struct NativeArcadeStreamProjection {
    int16_t cross_axis;
    int16_t progress;
    bool valid;
} NativeArcadeStreamProjection;

typedef struct NativeArcadeStreamController {
    int16_t axis;
    uint16_t phase;
    int16_t fallback_target;
    uint32_t submitted_frame_counter;
    int8_t direction;
    int8_t speed;
    bool active;
    bool playfield_dirty;
    NativeArcadeStreamProjection prior[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
} NativeArcadeStreamController;

/* Values ready to copy into NativeCourseDynamicInput. */
typedef struct NativeArcadeStreamOutput {
    int16_t player_cell_x[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
    int16_t player_cell_y[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
    uint8_t player_subcell_x[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
    uint8_t player_subcell_y[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
    /* Practice opcode-8 validity: present and active_byte exactly one. */
    bool player_position_valid[NATIVE_ARCADE_STREAM_PLAYER_COUNT];
    /* Sign-extended int8 arcade sector, stored in the sidecar's int16 field. */
    int16_t stream_position;
    bool stream_position_valid;
} NativeArcadeStreamOutput;

/*
 * A prepared transaction owns source and next snapshots.  The public outcome
 * fields support tests/diagnostics without making the controller choose when
 * an arcade body or asynchronous counter update occurs.
 */
typedef struct NativeArcadeStreamPlan {
    NativeArcadeStreamController source;
    NativeArcadeStreamController next;
    NativeArcadeStreamOutput output;
    int16_t selected_progress;
    int8_t selected_player;
    bool prepared;
    bool polled;
    bool used_fallback;
    bool movement_attempted;
    bool movement_accepted;
    bool bound_rejected;
    bool phase_boundary_crossed;
} NativeArcadeStreamPlan;

NativeArcadeStreamSpec native_arcade_stream_practice_spec(void);
NativeArcadeStreamSpec native_arcade_stream_beginner_spec(void);
bool native_arcade_stream_spec_valid(const NativeArcadeStreamSpec *spec);
int16_t native_arcade_stream_axis_max(const NativeArcadeStreamSpec *spec);

/* Portable floor conversions; no signed negative right shift is used. */
int16_t native_arcade_stream_q8_to_high(int32_t native_q8);
int16_t native_arcade_stream_native_z_q8_to_raw_high(
    int32_t native_z_q8, int16_t raw_origin_high);
int32_t native_arcade_stream_raw_z_high_to_native_q8(
    int16_t raw_z_high, int16_t raw_origin_high);
int16_t native_arcade_stream_high_to_cell(int16_t high);
uint8_t native_arcade_stream_high_to_subcell(int16_t high);

bool native_arcade_stream_player_eligible(
    const NativeArcadeStreamPlayer *player);
NativeArcadeStreamProjection native_arcade_stream_project_player(
    const NativeArcadeStreamPlayer *player, int16_t axis);

void native_arcade_stream_power_on(NativeArcadeStreamController *controller);

/*
 * Full-stage setup resets phase/active/dirty/speed and invalidates projections.
 * Direction and fallback carry but remain latent.  The caller supplies the
 * proved initial axis: Practice/Beginner pass spec.axis_min; the module does
 * not invent the different level-4 initializer.
 */
bool native_arcade_stream_setup(
    NativeArcadeStreamController *controller,
    const NativeArcadeStreamSpec *spec,
    int16_t initial_axis,
    NativeArcadeStreamSetupCounter counter_mode);

/* The asynchronous submitted-frame counter is timing input, never scheduled. */
void native_arcade_stream_inject_submitted_frame_counter(
    NativeArcadeStreamController *controller, uint32_t counter);

/* Called after the body whose physics produced the next stored projections. */
void native_arcade_stream_refresh_projections(
    NativeArcadeStreamController *controller,
    const NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT]);

/* Sticky dirty acknowledgment belongs to the external playfield consumer. */
void native_arcade_stream_acknowledge_dirty(
    NativeArcadeStreamController *controller);

/*
 * Prepare does not mutate controller.  Its output contains the candidate
 * sector for the dynamic-course tick; commit applies that candidate later.
 */
bool native_arcade_stream_prepare(
    const NativeArcadeStreamController *controller,
    const NativeArcadeStreamSpec *spec,
    const NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT],
    NativeArcadeStreamPlan *plan);
bool native_arcade_stream_commit(
    NativeArcadeStreamController *controller,
    const NativeArcadeStreamPlan *plan);

int16_t native_arcade_stream_sector(int16_t axis, int16_t axis_min);
uint64_t native_arcade_stream_state_hash(
    const NativeArcadeStreamController *controller);

#endif
