#ifndef ARCADE_INPUT_WINDUP_H
#define ARCADE_INPUT_WINDUP_H

/*
 * Interactive input for arcade-physics levels, on a fixed 120 Hz tick.
 *
 * The game turns full deflection into 32 trackball counts per 30 Hz body. The
 * arcade's hard spin is 96 (MAME P1_P2 capture, $C7) and the P1 jump needs about
 * 72 to reach the far deck, so a held key or a fully pushed stick has to wind up.
 *
 * CAPTURED: the 96 ceiling. UX POLICY, not captured, because the arcade has no
 * keys or sticks: charge and release times, stick deadzone, the full threshold.
 *
 * Mixed-source policy, pinned by tests/arcade_input_windup_test.c:
 * - Keyboard and gamepad each keep their own wind and their own fractions. One
 *   source's history can't change what the other emits.
 * - Base: keyboard plus gamepad go through the game's own 32-count path.
 * - Extra: each source emits its own whole counts. They are summed as vectors
 *   into a separate pending 30 Hz body total and limited to radius 64.
 * - The continuous base controls are left untouched. After predicting the
 *   game's component-rounded base, the pending extra is trimmed only if needed
 *   so the combined integer vector stays inside radius 96. This includes
 *   component rounding and direction changes within the body.
 * - Mouse: real trackball counts added on top, with no wind and no 96 limit. Only
 *   the game's own per-body limit of +/-127 applies, as on the arcade's port.
 * - Stick: authority settles at deflection * 96 while held off centre, with no step
 *   anywhere in the range: length is deflection / 0.90 up to 1, and the total is
 *   length * (32 + wind * 64). Only a centred stick drains the wind.
 * - Wind is shared by all directions of a source: a turn or reversal keeps it, so
 *   a reversal brakes at full strength at once.
 * - A fraction goes the moment its source adds nothing on that axis. Plugging or
 *   unplugging a gamepad resets gamepad state only.
 */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "native_game.h"
#include "screen_basis.h"

#define ARCADE_INPUT_BASE_COUNTS 32
#define ARCADE_INPUT_FULL_COUNTS 96
#define ARCADE_INPUT_TICKS_PER_BODY 4
#define ARCADE_WIND_CHARGE_TICKS 54  /* UX policy: 0.45 s */
#define ARCADE_WIND_RELEASE_TICKS 24 /* UX policy: 0.20 s */
/* Integer wind, so the tick counts are exact: 216 = lcm(54, 24). */
#define ARCADE_WIND_FULL 216
#define ARCADE_WIND_CHARGE (ARCADE_WIND_FULL / ARCADE_WIND_CHARGE_TICKS)
#define ARCADE_WIND_RELEASE (ARCADE_WIND_FULL / ARCADE_WIND_RELEASE_TICKS)
#define ARCADE_PAD_DEADZONE 0.16f       /* UX policy: per axis, raw stick */
/* UX policy: radial, after deadzone. Sticks rarely reach 1 on every heading. */
#define ARCADE_PAD_FULL_THRESHOLD 0.90f
/* Stick 1 plus d-pad 1 on one axis. Anything larger isn't a real reading. */
#define ARCADE_PAD_MAX_AXIS 2.0f
/* The largest single mouse motion or pending total accepted, in counts. */
#define ARCADE_MOUSE_MAX_COUNTS 32767.0f

/* One source's charge and unspent fractions of a count, on world axes. */
typedef struct ArcadeSourceWindup {
    int wind;
    float remainder_x;
    float remainder_y;
} ArcadeSourceWindup;

typedef struct ArcadeInteractiveInput {
    ArcadeSourceWindup key;
    ArcadeSourceWindup pad;
    int pending_extra_x;
    int pending_extra_y;
    float raw_mouse_x;
    float raw_mouse_y;
    bool focused;
    bool has_previous;
    GameMode previous_mode;
    const NativeLevel *previous_level;
} ArcadeInteractiveInput;

static inline void arcade_source_reset(ArcadeSourceWindup *source)
{
    source->wind = 0;
    source->remainder_x = 0;
    source->remainder_y = 0;
}

static inline int arcade_wind_step(int wind, bool charging)
{
    if (charging) {
        wind += ARCADE_WIND_CHARGE;
        return wind > ARCADE_WIND_FULL ? ARCADE_WIND_FULL : wind;
    }
    wind -= ARCADE_WIND_RELEASE;
    return wind < 0 ? 0 : wind;
}

/* Rescales one raw stick axis so the deadzone edge is 0 and the end stop is 1. */
static inline float arcade_pad_axis_from_raw(int16_t value)
{
    float normalized = value >= 0 ? (float)value / 32767.0f
                                  : (float)value / 32768.0f;
    float magnitude = fabsf(normalized);
    if (magnitude <= ARCADE_PAD_DEADZONE) return 0;
    magnitude = (magnitude - ARCADE_PAD_DEADZONE) /
                (1.0f - ARCADE_PAD_DEADZONE);
    return normalized < 0 ? -magnitude : magnitude;
}

/*
 * Screen axes to the length the game should see: deflection / threshold, up to 1.
 * A non-finite or oversized axis is refused here, before anything turns it into
 * counts, and reads as centred.
 */
static inline void arcade_pad_sanitize(float *right, float *down)
{
    float length;
    float scale;
    if (!isfinite(*right) || !isfinite(*down) ||
        fabsf(*right) > ARCADE_PAD_MAX_AXIS ||
        fabsf(*down) > ARCADE_PAD_MAX_AXIS) {
        *right = 0;
        *down = 0;
        return;
    }
    length = hypotf(*right, *down);
    if (length <= 0) return;
    scale = length >= ARCADE_PAD_FULL_THRESHOLD
                ? 1.0f / length
                : 1.0f / ARCADE_PAD_FULL_THRESHOLD;
    *right *= scale;
    *down *= scale;
}

static inline int arcade_axis_counts(float wanted, float *remainder)
{
    int whole;
    if (wanted == 0) {
        *remainder = 0;
        return 0;
    }
    wanted += *remainder;
    whole = (int)wanted;
    *remainder = wanted - (float)whole;
    return whole;
}

/*
 * One 120 Hz tick of one source, along world +x/+y. x and y are its world vector:
 * unit or zero for keys, length up to 1 for a stick. Anything off centre charges.
 * No counts are added once it's centred; the wind only remembers a recent hold.
 */
static inline void arcade_source_step(ArcadeSourceWindup *source, float x,
                                      float y, int *counts_x, int *counts_y)
{
    const float full_per_tick =
        (float)(ARCADE_INPUT_FULL_COUNTS - ARCADE_INPUT_BASE_COUNTS) /
        (float)ARCADE_INPUT_TICKS_PER_BODY;
    float scale;

    source->wind = arcade_wind_step(source->wind, x != 0 || y != 0);
    scale = (float)source->wind / (float)ARCADE_WIND_FULL * full_per_tick;
    *counts_x = arcade_axis_counts(x * scale, &source->remainder_x);
    *counts_y = arcade_axis_counts(y * scale, &source->remainder_y);
}

/*
 * Quantize a vector on the radius to the nearest integer lattice point that is
 * still inside it. Independent component rounding can put an integer vector
 * outside the circle (for example, 14,9 is longer than 16).
 */
static inline void arcade_input_quantize_radius(float x, float y, int radius,
                                                int *result_x, int *result_y)
{
    float absolute_x = fabsf(x);
    float absolute_y = fabsf(y);
    int lower_x = (int)floorf(absolute_x);
    int lower_y = (int)floorf(absolute_y);
    int choices_x[2] = {lower_x, lower_x + 1};
    int choices_y[2] = {lower_y, lower_y + 1};
    float best_error = INFINITY;
    int best_x = 0;
    int best_y = 0;
    int choice_x;
    int choice_y;

    for (choice_x = 0; choice_x < 2; ++choice_x) {
        for (choice_y = 0; choice_y < 2; ++choice_y) {
            int candidate_x = choices_x[choice_x];
            int candidate_y = choices_y[choice_y];
            float difference_x;
            float difference_y;
            float error;
            if (candidate_x * candidate_x + candidate_y * candidate_y >
                radius * radius) {
                continue;
            }
            difference_x = (float)candidate_x - absolute_x;
            difference_y = (float)candidate_y - absolute_y;
            error = difference_x * difference_x +
                    difference_y * difference_y;
            if (error < best_error) {
                best_error = error;
                best_x = candidate_x;
                best_y = candidate_y;
            }
        }
    }
    *result_x = x < 0 ? -best_x : best_x;
    *result_y = y < 0 ? -best_y : best_y;
}

static inline void arcade_input_accumulate_extra(
    ArcadeInteractiveInput *input, int extra_x, int extra_y,
    int *delta_x, int *delta_y)
{
    const int radius = ARCADE_INPUT_FULL_COUNTS - ARCADE_INPUT_BASE_COUNTS;
    int limited_x = input->pending_extra_x + extra_x;
    int limited_y = input->pending_extra_y + extra_y;
    float length = hypotf((float)limited_x, (float)limited_y);
    if (length > (float)radius) {
        arcade_input_quantize_radius((float)limited_x * (float)radius / length,
                                     (float)limited_y * (float)radius / length,
                                     radius, &limited_x, &limited_y);
    }
    *delta_x = limited_x - input->pending_extra_x;
    *delta_y = limited_y - input->pending_extra_y;
    input->pending_extra_x = limited_x;
    input->pending_extra_y = limited_y;
}

static inline void arcade_input_realized_base(
    const NativeControls *controls, int *base_x, int *base_y)
{
    float length = hypotf(controls->move_x, controls->move_y);
    float move_x = controls->move_x;
    float move_y = controls->move_y;
    if (length > 1.0f) {
        move_x /= length;
        move_y /= length;
    }
    *base_x = (int)lroundf(move_x * (float)ARCADE_INPUT_BASE_COUNTS);
    *base_y = (int)lroundf(move_y * (float)ARCADE_INPUT_BASE_COUNTS);
}

static inline int arcade_input_floor_sqrt(int value)
{
    int low = 0;
    int high = ARCADE_INPUT_FULL_COUNTS;
    int result = 0;
    while (low <= high) {
        int middle = low + (high - low) / 2;
        int square = middle * middle;
        if (square <= value) {
            result = middle;
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return result;
}

/* Exact nearest lattice point in the intersection of the radius-64 extra
 * disk and the radius-96 disk translated by the component-rounded base. */
static inline void arcade_input_project_body_extra(
    int pending_x, int pending_y, int base_x, int base_y,
    int *projected_x, int *projected_y)
{
    const int extra_radius =
        ARCADE_INPUT_FULL_COUNTS - ARCADE_INPUT_BASE_COUNTS;
    int total_x = pending_x + base_x;
    int total_y = pending_y + base_y;
    int32_t best_error = INT32_MAX;
    int best_x = 0;
    int best_y = 0;
    int candidate_x;

    if (total_x * total_x + total_y * total_y <=
        ARCADE_INPUT_FULL_COUNTS * ARCADE_INPUT_FULL_COUNTS) {
        *projected_x = pending_x;
        *projected_y = pending_y;
        return;
    }
    for (candidate_x = -extra_radius;
         candidate_x <= extra_radius; ++candidate_x) {
        int extra_remaining = extra_radius * extra_radius -
                              candidate_x * candidate_x;
        int translated_x = candidate_x + base_x;
        int total_remaining = ARCADE_INPUT_FULL_COUNTS *
                                  ARCADE_INPUT_FULL_COUNTS -
                              translated_x * translated_x;
        int lower_y;
        int upper_y;
        int candidate_y;
        int32_t difference_x;
        int32_t difference_y;
        int32_t error;
        int extra_span;
        int total_span;
        if (total_remaining < 0) {
            continue;
        }
        extra_span = arcade_input_floor_sqrt(extra_remaining);
        total_span = arcade_input_floor_sqrt(total_remaining);
        lower_y = -extra_span;
        if (-base_y - total_span > lower_y) {
            lower_y = -base_y - total_span;
        }
        upper_y = extra_span;
        if (-base_y + total_span < upper_y) {
            upper_y = -base_y + total_span;
        }
        if (lower_y > upper_y) {
            continue;
        }
        candidate_y = pending_y;
        if (candidate_y < lower_y) candidate_y = lower_y;
        if (candidate_y > upper_y) candidate_y = upper_y;
        difference_x = (int32_t)candidate_x - (int32_t)pending_x;
        difference_y = (int32_t)candidate_y - (int32_t)pending_y;
        error = difference_x * difference_x + difference_y * difference_y;
        if (error < best_error) {
            best_error = error;
            best_x = candidate_x;
            best_y = candidate_y;
        }
    }
    *projected_x = best_x;
    *projected_y = best_y;
}

/*
 * Preserve the continuous controls and nearest pending extra unless their
 * integer sum escapes radius 96. Mouse counts are deliberately not represented
 * here, so real trackball motion remains allowed above the key/stick ceiling.
 */
static inline void arcade_input_limit_body_extra(
    ArcadeInteractiveInput *input, const NativeControls *controls,
    int *delta_x, int *delta_y)
{
    int base_x;
    int base_y;
    int projected_x;
    int projected_y;

    arcade_input_realized_base(controls, &base_x, &base_y);
    arcade_input_project_body_extra(
        input->pending_extra_x, input->pending_extra_y, base_x, base_y,
        &projected_x, &projected_y);
    *delta_x += projected_x - input->pending_extra_x;
    *delta_y += projected_y - input->pending_extra_y;
    input->pending_extra_x = projected_x;
    input->pending_extra_y = projected_y;
}

/* The sources' whole counts together, limited radially. It keeps no state. */
static inline void arcade_input_compose(int key_x, int key_y, int pad_x,
                                        int pad_y, int *extra_x, int *extra_y)
{
    const float full_per_tick =
        (float)(ARCADE_INPUT_FULL_COUNTS - ARCADE_INPUT_BASE_COUNTS) /
        (float)ARCADE_INPUT_TICKS_PER_BODY;
    int sum_x = key_x + pad_x;
    int sum_y = key_y + pad_y;
    float length = hypotf((float)sum_x, (float)sum_y);
    if (length > full_per_tick) {
        sum_x = (int)lroundf((float)sum_x * full_per_tick / length);
        sum_y = (int)lroundf((float)sum_y * full_per_tick / length);
    }
    *extra_x = sum_x;
    *extra_y = sum_y;
}

/* Only here do held keys and the mouse feed the race. */
static inline bool arcade_interactive_active(const NativeGame *game)
{
    return game->level != NULL && game->level->arcade_physics_enabled &&
           game->mode == GAME_PLAYING && game->countdown_time <= 0 &&
           !game->player_captured && game->shatter_time <= 0 &&
           game->respawn_cue_time <= 0;
}

/*
 * Relative mouse mode is wanted for the whole race, not only while active, or
 * every respawn would warp the pointer.
 */
static inline bool arcade_interactive_capture_wanted(const NativeGame *game,
                                                     bool focused)
{
    return focused && game->level != NULL &&
           game->level->arcade_physics_enabled &&
           game->mode == GAME_PLAYING && game->countdown_time <= 0;
}

static inline void arcade_interactive_init(ArcadeInteractiveInput *input)
{
    arcade_source_reset(&input->key);
    arcade_source_reset(&input->pad);
    input->pending_extra_x = 0;
    input->pending_extra_y = 0;
    input->raw_mouse_x = 0;
    input->raw_mouse_y = 0;
    input->focused = true;
    input->has_previous = false;
    input->previous_mode = GAME_TITLE;
    input->previous_level = NULL;
}

/* Drops wind, fractions, unread mouse motion and counts the game hasn't used. */
static inline void arcade_interactive_flush(ArcadeInteractiveInput *input,
                                            NativeGame *game)
{
    arcade_source_reset(&input->key);
    arcade_source_reset(&input->pad);
    input->pending_extra_x = 0;
    input->pending_extra_y = 0;
    input->raw_mouse_x = 0;
    input->raw_mouse_y = 0;
    game->arcade_trackball_x = 0;
    game->arcade_trackball_y = 0;
}

/*
 * A gamepad came or went, and the next one may be a different device. Counts
 * already sent to the game aren't separable by source, and last one body at most.
 */
static inline void arcade_interactive_pad_changed(ArcadeInteractiveInput *input)
{
    arcade_source_reset(&input->pad);
}

static inline void arcade_interactive_set_focus(ArcadeInteractiveInput *input,
                                                NativeGame *game, bool focused)
{
    if (input->focused != focused) arcade_interactive_flush(input, game);
    input->focused = focused;
}

/* A non-finite or oversized motion is refused whole; no sane mouse reports one. */
static inline void arcade_interactive_add_mouse(ArcadeInteractiveInput *input,
                                                float x, float y)
{
    if (!isfinite(x) || !isfinite(y) ||
        fabsf(x) > ARCADE_MOUSE_MAX_COUNTS ||
        fabsf(y) > ARCADE_MOUSE_MAX_COUNTS) {
        return;
    }
    input->raw_mouse_x = fmaxf(-ARCADE_MOUSE_MAX_COUNTS,
                               fminf(ARCADE_MOUSE_MAX_COUNTS,
                                     input->raw_mouse_x + x));
    input->raw_mouse_y = fmaxf(-ARCADE_MOUSE_MAX_COUNTS,
                               fminf(ARCADE_MOUSE_MAX_COUNTS,
                                     input->raw_mouse_y + y));
}

static inline float arcade_key_axis(uint32_t keyboard, uint32_t positive,
                                    uint32_t negative)
{
    return ((keyboard & positive) != 0 ? 1.0f : 0.0f) -
           ((keyboard & negative) != 0 ? 1.0f : 0.0f);
}

static inline int16_t arcade_clamped_counts(float value)
{
    return (int16_t)lroundf(fmaxf(-ARCADE_MOUSE_MAX_COUNTS,
                                  fminf(ARCADE_MOUSE_MAX_COUNTS, value)));
}

/*
 * Variant of arcade_interactive_tick taking pre-mapped keyboard screen axes
 * (so callers can opt into rotated/isometric digital mappings without altering
 * the standard keyboard windup state machine).
 */
static inline NativeControls arcade_interactive_tick_axes(
    ArcadeInteractiveInput *input, NativeGame *game, float key_right,
    float key_down, float pad_right, float pad_down, uint32_t actions)
{
    NativeControls controls;
    bool transitioned = input->has_previous &&
                        (input->previous_mode != game->mode ||
                         input->previous_level != game->level);

    input->has_previous = true;
    input->previous_mode = game->mode;
    input->previous_level = game->level;
    if (!input->focused) {
        return native_controls_from_screen(0, 0, 0);
    }
    arcade_pad_sanitize(&pad_right, &pad_down);
    controls = native_controls_from_screen(key_right + pad_right,
                                           key_down + pad_down, actions);
    if (transitioned || !arcade_interactive_active(game)) {
        arcade_interactive_flush(input, game);
    } else {
        int key_counts_x;
        int key_counts_y;
        int pad_counts_x;
        int pad_counts_y;
        int extra_x;
        int extra_y;
        float mouse_x = marble_world_x(input->raw_mouse_x, input->raw_mouse_y);
        float mouse_y = marble_world_y(input->raw_mouse_x, input->raw_mouse_y);
        arcade_source_step(&input->key, marble_world_x(key_right, key_down),
                           marble_world_y(key_right, key_down), &key_counts_x,
                           &key_counts_y);
        arcade_source_step(&input->pad, marble_world_x(pad_right, pad_down),
                           marble_world_y(pad_right, pad_down), &pad_counts_x,
                           &pad_counts_y);
        arcade_input_compose(key_counts_x, key_counts_y, pad_counts_x,
                             pad_counts_y, &extra_x, &extra_y);
        arcade_input_accumulate_extra(input, extra_x, extra_y,
                                      &extra_x, &extra_y);
        arcade_input_limit_body_extra(input, &controls, &extra_x, &extra_y);
        input->raw_mouse_x = 0;
        input->raw_mouse_y = 0;
        /* The game's trackball y counts run opposite to world y. */
        native_game_add_trackball_counts(
            game, arcade_clamped_counts((float)extra_x + mouse_x),
            arcade_clamped_counts(-(float)extra_y - mouse_y));
        if (game->arcade_body_time <= 0.000001f) {
            input->pending_extra_x = 0;
            input->pending_extra_y = 0;
        }
    }
    return controls;
}

/*
 * One 120 Hz tick for an arcade-physics level: sends counts to the game and
 * returns the controls for native_game_update_controls. pad_right/pad_down are
 * the gamepad's screen axes, and actions carries start and restart from any
 * source. Call it before updating the game.
 */
static inline NativeControls arcade_interactive_tick(
    ArcadeInteractiveInput *input, NativeGame *game, uint32_t keyboard,
    float pad_right, float pad_down, uint32_t actions)
{
    float key_right = arcade_key_axis(keyboard, INPUT_RIGHT, INPUT_LEFT);
    float key_down = arcade_key_axis(keyboard, INPUT_DOWN, INPUT_UP);

    /* Two keys count as length 1, so an equal stick opposing them cancels. */
    if (key_right != 0 && key_down != 0) {
        key_right *= MARBLE_SCREEN_AXIS;
        key_down *= MARBLE_SCREEN_AXIS;
    }
    return arcade_interactive_tick_axes(input, game, key_right, key_down,
                                        pad_right, pad_down, actions);
}

#endif
