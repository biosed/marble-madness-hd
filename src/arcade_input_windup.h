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
 * - Base: keyboard plus gamepad go through the game's own 32-count path, whose
 *   length is limited to 1.
 * - Extra: each source emits its own whole counts. They are then summed as vectors
 *   and limited to 64 counts a body radially, statelessly, so keyboard plus gamepad
 *   never exceed the 96 ceiling together, and opposing sources cancel.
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
    /* Two keys count as length 1, so an equal stick opposing them cancels. */
    if (key_right != 0 && key_down != 0) {
        key_right *= MARBLE_SCREEN_AXIS;
        key_down *= MARBLE_SCREEN_AXIS;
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
        input->raw_mouse_x = 0;
        input->raw_mouse_y = 0;
        /* The game's trackball y counts run opposite to world y. */
        native_game_add_trackball_counts(
            game, arcade_clamped_counts((float)extra_x + mouse_x),
            arcade_clamped_counts(-(float)extra_y - mouse_y));
    }
    return controls;
}

#endif
