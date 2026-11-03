#include "arcade_input_windup.h"
#include "levels_arcade_preview.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KEY_PLUS_X (INPUT_DOWN | INPUT_LEFT)
#define KEY_MINUS_X (INPUT_UP | INPUT_RIGHT)
static const double q19_per_cell = 524288.0;

static NativeGame game;

static const NativeLevel *practice(void)
{
    return native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
}

/* One source on its own, on world axes. */
static void emit(ArcadeSourceWindup *source, float x, float y, int ticks,
                 int *total_x, int *total_y)
{
    int i;
    *total_x = 0;
    *total_y = 0;
    for (i = 0; i < ticks; ++i) {
        int counts_x;
        int counts_y;
        arcade_source_step(source, x, y, &counts_x, &counts_y);
        assert(abs(counts_x) <= 17 && abs(counts_y) <= 17);
        assert(fabsf(source->remainder_x) < 1.0f);
        assert(fabsf(source->remainder_y) < 1.0f);
        *total_x += counts_x;
        *total_y += counts_y;
    }
}

static void test_charge_and_release_contract(void)
{
    ArcadeSourceWindup source = {0, 0, 0};
    int x;
    int y;

    /* Fixed 120 Hz: exactly 54 ticks to charge, exactly 24 to release. */
    emit(&source, 1, 0, 53, &x, &y);
    assert(source.wind < ARCADE_WIND_FULL);
    emit(&source, 1, 0, 1, &x, &y);
    assert(source.wind == ARCADE_WIND_FULL);
    emit(&source, 1, 0, 400, &x, &y);
    assert(source.wind == ARCADE_WIND_FULL);

    emit(&source, 1, 0, ARCADE_INPUT_TICKS_PER_BODY, &x, &y);
    /* Base 32 from the game plus 64 here is the arcade's 96. */
    assert(x >= 63 && x <= 65 && y == 0);

    emit(&source, 0, 0, 23, &x, &y);
    assert(source.wind > 0);
    assert(x == 0 && y == 0);
    emit(&source, 0, 0, 1, &x, &y);
    assert(source.wind == 0 && x == 0 && y == 0);
}

static void test_residue_clears_per_axis(void)
{
    ArcadeSourceWindup source = {0, 0, 0};
    int x;
    int y;

    emit(&source, 0.6f, 0.8f, 7, &x, &y);
    assert(source.remainder_x != 0 && source.remainder_y != 0);

    /* Diagonal to X-only drops the Y fraction at once, and keeps X's. */
    emit(&source, 1, 0, 1, &x, &y);
    assert(source.remainder_y == 0 && y == 0);
    assert(source.remainder_x != 0);

    /* X-only to Y-only: the same the other way. */
    emit(&source, 0, 1, 1, &x, &y);
    assert(source.remainder_x == 0 && x == 0);

    /* Release clears both on its first tick, while the wind still drains. */
    emit(&source, 0.6f, 0.8f, 3, &x, &y);
    assert(source.remainder_x != 0 || source.remainder_y != 0);
    emit(&source, 0, 0, 1, &x, &y);
    assert(source.wind > 0);
    assert(source.remainder_x == 0 && source.remainder_y == 0);
    assert(x == 0 && y == 0);
}

static void test_tap_stays_at_base(void)
{
    ArcadeSourceWindup source = {0, 0, 0};
    int x;
    int y;
    /* One body's tap adds 2 counts (0.3+0.6+0.9+1.2) to the game's 32. */
    emit(&source, 1, 0, ARCADE_INPUT_TICKS_PER_BODY, &x, &y);
    assert(x == 2 && y == 0);
}

static void test_reversal_and_turn_inherit_wind(void)
{
    ArcadeSourceWindup source = {0, 0, 0};
    int x;
    int y;
    emit(&source, 1, 0, 60, &x, &y);
    emit(&source, -1, 0, ARCADE_INPUT_TICKS_PER_BODY, &x, &y);
    assert(source.wind == ARCADE_WIND_FULL);
    assert(x <= -63 && x >= -65 && y == 0);
    emit(&source, 0, 1, ARCADE_INPUT_TICKS_PER_BODY, &x, &y);
    assert(source.wind == ARCADE_WIND_FULL);
    assert(y >= 63 && y <= 65 && x == 0);
}

static void test_diagonal_shares_radially(void)
{
    ArcadeSourceWindup source = {0, 0, 0};
    float axis = MARBLE_SCREEN_AXIS;
    int x;
    int y;
    long total_x = 0;
    long total_y = 0;
    int body;

    emit(&source, axis, axis, 60, &x, &y);
    for (body = 0; body < 100; ++body) {
        emit(&source, axis, axis, ARCADE_INPUT_TICKS_PER_BODY, &x, &y);
        total_x += x;
        total_y += y;
    }
    /* 64 counts a body is shared as 45.25 on each axis, not 64 on each. */
    assert(labs(total_x - 4525) <= 2 && labs(total_y - 4525) <= 2);
}

static void test_composition_ceiling(void)
{
    int x;
    int y;
    int key_x;
    int key_y;
    int pad_x;
    int pad_y;

    /* Under the limit it is a plain sum, and it keeps no state. */
    arcade_input_compose(3, -2, 4, 1, &x, &y);
    assert(x == 7 && y == -1);

    /* Both full one way: one source's worth, not two. */
    arcade_input_compose(16, 0, 16, 0, &x, &y);
    assert(x == 16 && y == 0);
    arcade_input_compose(-16, 0, -16, 0, &x, &y);
    assert(x == -16 && y == 0);

    /* Radial, not per axis. */
    arcade_input_compose(11, 11, 11, 11, &x, &y);
    assert(x == 11 && y == 11);
    arcade_input_compose(16, 0, 0, 16, &x, &y);
    assert(x == 11 && y == 11);

    /* Opposed, they cancel. */
    arcade_input_compose(16, 0, -16, 0, &x, &y);
    assert(x == 0 && y == 0);

    /* Per-tick rounding stays in the one-count shell; the body stays at 64. */
    for (key_x = -17; key_x <= 17; ++key_x) {
        for (key_y = -17; key_y <= 17; ++key_y) {
            for (pad_x = -17; pad_x <= 17; ++pad_x) {
                for (pad_y = -17; pad_y <= 17; ++pad_y) {
                    ArcadeInteractiveInput pending = {0};
                    int tick;
                    arcade_input_compose(key_x, key_y, pad_x, pad_y, &x, &y);
                    assert(x * x + y * y <= 17 * 17);
                    for (tick = 0; tick < ARCADE_INPUT_TICKS_PER_BODY;
                         ++tick) {
                        int delta_x;
                        int delta_y;
                        arcade_input_accumulate_extra(&pending, x, y,
                                                      &delta_x, &delta_y);
                        assert(pending.pending_extra_x *
                                       pending.pending_extra_x +
                                   pending.pending_extra_y *
                                       pending.pending_extra_y <=
                               64 * 64);
                    }
                }
            }
        }
    }
}

static bool component_rounded_base_reachable(int base_x, int base_y)
{
    int near_x = abs(base_x) * 2 - 1;
    int near_y = abs(base_y) * 2 - 1;
    if (near_x < 0) near_x = 0;
    if (near_y < 0) near_y = 0;
    return near_x * near_x + near_y * near_y <=
           (ARCADE_INPUT_BASE_COUNTS * 2) *
               (ARCADE_INPUT_BASE_COUNTS * 2);
}

static void exhaustive_project_body_extra(
    int pending_x, int pending_y, int base_x, int base_y,
    int *projected_x, int *projected_y)
{
    const int radius = ARCADE_INPUT_FULL_COUNTS - ARCADE_INPUT_BASE_COUNTS;
    int32_t best_error = INT32_MAX;
    int best_x = 0;
    int best_y = 0;
    int candidate_x;
    int candidate_y;
    for (candidate_x = -radius; candidate_x <= radius; ++candidate_x) {
        for (candidate_y = -radius; candidate_y <= radius; ++candidate_y) {
            int total_x;
            int total_y;
            int32_t difference_x;
            int32_t difference_y;
            int32_t error;
            if (candidate_x * candidate_x + candidate_y * candidate_y >
                radius * radius) {
                continue;
            }
            total_x = candidate_x + base_x;
            total_y = candidate_y + base_y;
            if (total_x * total_x + total_y * total_y >
                ARCADE_INPUT_FULL_COUNTS * ARCADE_INPUT_FULL_COUNTS) {
                continue;
            }
            difference_x = (int32_t)candidate_x - (int32_t)pending_x;
            difference_y = (int32_t)candidate_y - (int32_t)pending_y;
            error = difference_x * difference_x +
                    difference_y * difference_y;
            if (error < best_error) {
                best_error = error;
                best_x = candidate_x;
                best_y = candidate_y;
            }
        }
    }
    *projected_x = best_x;
    *projected_y = best_y;
}

/*
 * Complete production boundary lattice: every pending point in radius 64 and
 * every base rounding cell that intersects radius 32. Compare every case that
 * actually needs trimming with the simple exhaustive oracle and its tie order.
 */
static void test_exact_body_projection(void)
{
    int value;
    int base_x;
    int base_y;
    int pending_x;
    int pending_y;
    for (value = 0;
         value <= ARCADE_INPUT_FULL_COUNTS * ARCADE_INPUT_FULL_COUNTS;
         ++value) {
        int root = arcade_input_floor_sqrt(value);
        assert(root * root <= value);
        assert((root + 1) * (root + 1) > value);
    }
    for (base_x = -ARCADE_INPUT_BASE_COUNTS;
         base_x <= ARCADE_INPUT_BASE_COUNTS; ++base_x) {
        for (base_y = -ARCADE_INPUT_BASE_COUNTS;
             base_y <= ARCADE_INPUT_BASE_COUNTS; ++base_y) {
            if (!component_rounded_base_reachable(base_x, base_y)) continue;
            for (pending_x = -64; pending_x <= 64; ++pending_x) {
                for (pending_y = -64; pending_y <= 64; ++pending_y) {
                    int total_x;
                    int total_y;
                    int fast_x;
                    int fast_y;
                    int oracle_x;
                    int oracle_y;
                    if (pending_x * pending_x + pending_y * pending_y >
                        64 * 64) {
                        continue;
                    }
                    total_x = pending_x + base_x;
                    total_y = pending_y + base_y;
                    if (total_x * total_x + total_y * total_y <=
                        ARCADE_INPUT_FULL_COUNTS *
                            ARCADE_INPUT_FULL_COUNTS) {
                        continue;
                    }
                    arcade_input_project_body_extra(
                        pending_x, pending_y, base_x, base_y,
                        &fast_x, &fast_y);
                    exhaustive_project_body_extra(
                        pending_x, pending_y, base_x, base_y,
                        &oracle_x, &oracle_y);
                    assert(fast_x == oracle_x && fast_y == oracle_y);
                }
            }
        }
    }
}

/* Past the countdown, on Practice, with nothing pending. */
static void start_race(ArcadeInteractiveInput *input)
{
    NativeControls idle = {0, 0, 0};
    native_game_init(&game, practice());
    native_game_start(&game);
    while (game.countdown_time > 0) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
    }
    arcade_interactive_init(input);
    assert(arcade_interactive_active(&game));
}

/*
 * What the game would use for one body, on its own world axes: the counts sent
 * here plus its base from the controls. Trackball y runs opposite to world y.
 */
static void body_totals(ArcadeInteractiveInput *input, uint32_t keyboard,
                        float pad_right, float pad_down, int *total_x,
                        int *total_y)
{
    NativeControls controls = {0, 0, 0};
    float length;
    int i;
    game.arcade_trackball_x = 0;
    game.arcade_trackball_y = 0;
    game.arcade_body_time = 1.0f;
    input->pending_extra_x = 0;
    input->pending_extra_y = 0;
    for (i = 0; i < ARCADE_INPUT_TICKS_PER_BODY; ++i) {
        controls = arcade_interactive_tick(input, &game, keyboard, pad_right,
                                           pad_down, 0);
    }
    length = hypotf(controls.move_x, controls.move_y);
    if (length > 1.0f) {
        controls.move_x /= length;
        controls.move_y /= length;
    }
    *total_x = game.arcade_trackball_x +
               (int)lroundf(controls.move_x * ARCADE_INPUT_BASE_COUNTS);
    *total_y = -game.arcade_trackball_y +
               (int)lroundf(controls.move_y * ARCADE_INPUT_BASE_COUNTS);
    game.arcade_trackball_x = 0;
    game.arcade_trackball_y = 0;
    input->pending_extra_x = 0;
    input->pending_extra_y = 0;
}

/*
 * Exercise the real four-tick composition for every semantic key combination
 * against a dense ring of full-stick headings. At every charge state, the
 * no-mouse vector must stay inside the captured 96-count radial ceiling.
 */
static void test_production_mixed_heading_ceiling(void)
{
    static const uint32_t direction_bits[] = {
        INPUT_UP, INPUT_DOWN, INPUT_LEFT, INPUT_RIGHT,
    };
    ArcadeInteractiveInput input;
    unsigned combination;
    int degree;

    start_race(&input);
    for (combination = 0; combination < 16; ++combination) {
        uint32_t keyboard = 0;
        unsigned bit;
        for (bit = 0; bit < 4; ++bit) {
            if ((combination & (1u << bit)) != 0) {
                keyboard |= direction_bits[bit];
            }
        }
        for (degree = 0; degree < 360; ++degree) {
            const float angle = (float)degree *
                                3.14159265358979323846f / 180.0f;
            const float pad_right = cosf(angle);
            const float pad_down = sinf(angle);
            int body;
            int x = 0;
            int y = 0;
            arcade_interactive_init(&input);
            for (body = 0; body < 16; ++body) {
                body_totals(&input, keyboard, pad_right, pad_down, &x, &y);
                assert(x * x + y * y <=
                       ARCADE_INPUT_FULL_COUNTS *
                           ARCADE_INPUT_FULL_COUNTS);
            }
        }
    }
}

/* Turns and reversals inside one body keep the same final integer guarantee. */
static void test_temporal_mixed_heading_ceiling(void)
{
    static const uint32_t direction_bits[] = {
        INPUT_UP, INPUT_DOWN, INPUT_LEFT, INPUT_RIGHT,
    };
    static const float remainder[][4] = {
        {0, 0, 0, 0},
        {0.49f, -0.49f, -0.49f, 0.49f},
        {-0.99f, 0.99f, 0.99f, -0.99f},
    };
    ArcadeInteractiveInput input;
    unsigned first_combination;
    unsigned second_combination;
    int first_degree;
    int second_degree;
    size_t phase;

    start_race(&input);
    for (first_combination = 0; first_combination < 16;
         ++first_combination) {
        for (second_combination = 0; second_combination < 16;
             ++second_combination) {
            uint32_t first_keyboard = 0;
            uint32_t second_keyboard = 0;
            unsigned bit;
            for (bit = 0; bit < 4; ++bit) {
                if ((first_combination & (1u << bit)) != 0) {
                    first_keyboard |= direction_bits[bit];
                }
                if ((second_combination & (1u << bit)) != 0) {
                    second_keyboard |= direction_bits[bit];
                }
            }
            for (first_degree = 0; first_degree < 360;
                 first_degree += 30) {
                float first_angle = (float)first_degree *
                                    3.14159265358979323846f / 180.0f;
                for (second_degree = 0; second_degree < 360;
                     second_degree += 30) {
                    float second_angle = (float)second_degree *
                                         3.14159265358979323846f / 180.0f;
                    for (phase = 0;
                         phase < sizeof(remainder) / sizeof(remainder[0]);
                         ++phase) {
                        NativeControls controls = {0, 0, 0};
                        int base_x;
                        int base_y;
                        int tick;
                        int total_x;
                        int total_y;
                        arcade_interactive_init(&input);
                        input.key.wind = ARCADE_WIND_FULL;
                        input.pad.wind = ARCADE_WIND_FULL;
                        input.key.remainder_x = remainder[phase][0];
                        input.key.remainder_y = remainder[phase][1];
                        input.pad.remainder_x = remainder[phase][2];
                        input.pad.remainder_y = remainder[phase][3];
                        game.arcade_trackball_x = 0;
                        game.arcade_trackball_y = 0;
                        game.arcade_body_time = 1.0f;
                        for (tick = 0; tick < ARCADE_INPUT_TICKS_PER_BODY;
                             ++tick) {
                            bool first = tick < ARCADE_INPUT_TICKS_PER_BODY / 2;
                            controls = arcade_interactive_tick(
                                &input, &game,
                                first ? first_keyboard : second_keyboard,
                                cosf(first ? first_angle : second_angle),
                                sinf(first ? first_angle : second_angle), 0);
                        }
                        arcade_input_realized_base(&controls, &base_x, &base_y);
                        total_x = game.arcade_trackball_x + base_x;
                        total_y = -game.arcade_trackball_y + base_y;
                        assert(total_x * total_x + total_y * total_y <=
                               ARCADE_INPUT_FULL_COUNTS *
                                   ARCADE_INPUT_FULL_COUNTS);
                    }
                }
            }
        }
    }

    /* A real consumption edge clears only the non-mouse body accumulator. */
    arcade_interactive_init(&input);
    input.key.wind = ARCADE_WIND_FULL;
    input.pad.wind = ARCADE_WIND_FULL;
    game.arcade_trackball_x = 0;
    game.arcade_trackball_y = 0;
    game.arcade_body_time = 0;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert(input.pending_extra_x == 0 && input.pending_extra_y == 0);
}

static void test_stick_axis_deadzone(void)
{
    assert(arcade_pad_axis_from_raw(0) == 0);
    /* Just inside the 0.16 deadzone reads centred, just outside barely moves. */
    assert(arcade_pad_axis_from_raw(5240) == 0);
    assert(arcade_pad_axis_from_raw(-5240) == 0);
    assert(arcade_pad_axis_from_raw(5260) > 0);
    assert(arcade_pad_axis_from_raw(5260) < 0.01f);
    assert(arcade_pad_axis_from_raw(32767) == 1.0f);
    assert(arcade_pad_axis_from_raw(-32768) == -1.0f);
    assert(fabsf(arcade_pad_axis_from_raw(19660) - 0.5238f) < 0.001f);
}

static void settle_stick(ArcadeInteractiveInput *input, float push, int *x,
                         int *y)
{
    int body;
    for (body = 0; body < 16; ++body) {
        body_totals(input, 0, push, 0, x, y);
    }
}

static void test_full_stick_reaches_ceiling(void)
{
    /* Any reading at or past 0.90 radial winds to the same 96 as the end stop. */
    static const float pushes[] = {1.0f, 0.95f, ARCADE_PAD_FULL_THRESHOLD};
    size_t i;
    for (i = 0; i < sizeof(pushes) / sizeof(pushes[0]); ++i) {
        ArcadeInteractiveInput input;
        int x;
        int y;
        start_race(&input);
        settle_stick(&input, pushes[i], &x, &y);
        assert(input.pad.wind == ARCADE_WIND_FULL);
        assert(input.key.wind == 0);
        assert(abs((int)lroundf(hypotf((float)x, (float)y)) - 96) <= 1);
    }

    /* Charge takes 54 ticks, as the keyboard's does. */
    {
        ArcadeInteractiveInput input;
        int tick;
        start_race(&input);
        for (tick = 0; tick < 53; ++tick) {
            (void)arcade_interactive_tick(&input, &game, 0, 1.0f, 0, 0);
            game.arcade_trackball_x = 0;
            game.arcade_trackball_y = 0;
        }
        assert(input.pad.wind < ARCADE_WIND_FULL);
        (void)arcade_interactive_tick(&input, &game, 0, 1.0f, 0, 0);
        assert(input.pad.wind == ARCADE_WIND_FULL);
    }
}

/* Held authority settles at deflection / 0.90 of 96, with no step anywhere. */
static void test_stick_authority_is_continuous(void)
{
    int previous = 0;
    int step;
    for (step = 1; step <= 100; ++step) {
        float push = (float)step / 100.0f;
        float length = fminf(1.0f, push / ARCADE_PAD_FULL_THRESHOLD);
        ArcadeInteractiveInput input;
        int x;
        int y;
        int total;
        start_race(&input);
        settle_stick(&input, push, &x, &y);
        total = (int)lroundf(hypotf((float)x, (float)y));
        assert(input.pad.wind == ARCADE_WIND_FULL);
        assert(abs(total - (int)lroundf(length * 96.0f)) <= 2);
        /* Each 0.01 of stick moves at most 1.07 counts, give or take rounding. */
        assert(total >= previous - 2 && total <= previous + 3);
        previous = total;
    }

    /* The same before the wind has built: base only, length * 32. */
    for (step = 1; step <= 100; ++step) {
        float push = (float)step / 100.0f;
        float length = fminf(1.0f, push / ARCADE_PAD_FULL_THRESHOLD);
        ArcadeInteractiveInput input;
        NativeControls controls;
        start_race(&input);
        controls = arcade_interactive_tick(&input, &game, 0, push, 0, 0);
        assert(fabsf(hypotf(controls.move_x, controls.move_y) - length) < 1e-5f);
    }

    /* Easing off a wound stick follows at once and keeps the wind. */
    {
        ArcadeInteractiveInput input;
        int x;
        int y;
        int total;
        start_race(&input);
        settle_stick(&input, 1.0f, &x, &y);
        body_totals(&input, 0, 0.45f, 0, &x, &y);
        total = (int)lroundf(hypotf((float)x, (float)y));
        assert(input.pad.wind == ARCADE_WIND_FULL);
        assert(abs(total - 48) <= 2);
    }

    /* Only a centred stick drains, and it adds nothing as it does. */
    {
        ArcadeInteractiveInput input;
        int x;
        int y;
        int i;
        start_race(&input);
        settle_stick(&input, 1.0f, &x, &y);
        for (i = 0; i < 23; ++i) {
            (void)arcade_interactive_tick(&input, &game, 0, 0, 0, 0);
            assert(game.arcade_trackball_x == 0 &&
                   game.arcade_trackball_y == 0);
            assert(input.pad.wind > 0);
        }
        (void)arcade_interactive_tick(&input, &game, 0, 0, 0, 0);
        assert(input.pad.wind == 0);
    }
}

/* What one tick sent the game, world +x/+y. */
static void tick_counts(ArcadeInteractiveInput *input, uint32_t keyboard,
                        float pad_right, float pad_down, int *x, int *y)
{
    game.arcade_trackball_x = 0;
    game.arcade_trackball_y = 0;
    game.arcade_body_time = 1.0f;
    input->pending_extra_x = 0;
    input->pending_extra_y = 0;
    (void)arcade_interactive_tick(input, &game, keyboard, pad_right, pad_down, 0);
    *x = game.arcade_trackball_x;
    *y = -game.arcade_trackball_y;
    input->pending_extra_x = 0;
    input->pending_extra_y = 0;
}

static void test_sources_cannot_change_each_other(void)
{
    /* Tilted, so the stick's fractions differ on both axes. */
    const float pad_right = 0.9f;
    const float pad_down = 0.35f;
    int isolated_x[80];
    int isolated_y[80];
    ArcadeInteractiveInput input;
    int x;
    int y;
    int i;

    start_race(&input);
    for (i = 0; i < 80; ++i) {
        tick_counts(&input, 0, pad_right, pad_down, &isolated_x[i],
                    &isolated_y[i]);
    }

    /*
     * Keyboard then a fresh stick, for each amount of keyboard history. One
     * keyboard tick seeds a fraction of 0.296, which used to bring the stick's
     * first count forward a tick. The keyboard's wind still drains here, but it
     * adds nothing, so the stick must emit exactly as it does alone.
     */
    {
        static const int histories[] = {1, 2, 3, 7, 20, 60};
        size_t h;
        for (h = 0; h < sizeof(histories) / sizeof(histories[0]); ++h) {
            start_race(&input);
            for (i = 0; i < histories[h]; ++i) {
                tick_counts(&input, KEY_PLUS_X, 0, 0, &x, &y);
            }
            assert(input.key.wind > 0);
            for (i = 0; i < 80; ++i) {
                tick_counts(&input, 0, pad_right, pad_down, &x, &y);
                assert(x == isolated_x[i] && y == isolated_y[i]);
            }
        }
    }

    /* With both held, each source's state follows its own input alone. */
    {
        ArcadeInteractiveInput keys_only;
        ArcadeInteractiveInput pad_only;
        ArcadeInteractiveInput both;
        start_race(&both);
        keys_only = both;
        pad_only = both;
        for (i = 0; i < 80; ++i) {
            int a;
            int b;
            tick_counts(&keys_only, KEY_PLUS_X, 0, 0, &a, &b);
            tick_counts(&pad_only, 0, pad_right, pad_down, &a, &b);
            tick_counts(&both, KEY_PLUS_X, pad_right, pad_down, &a, &b);
            assert(both.key.wind == keys_only.key.wind);
            assert(both.key.remainder_x == keys_only.key.remainder_x);
            assert(both.key.remainder_y == keys_only.key.remainder_y);
            assert(both.pad.wind == pad_only.pad.wind);
            assert(both.pad.remainder_x == pad_only.pad.remainder_x);
            assert(both.pad.remainder_y == pad_only.pad.remainder_y);
        }
    }

    /* Hot-plug: gamepad state goes, keyboard state stays, in either order. */
    {
        ArcadeInteractiveInput both;
        int key_wind;
        float key_x;
        float key_y;
        start_race(&both);
        for (i = 0; i < 30; ++i) {
            tick_counts(&both, KEY_PLUS_X, pad_right, pad_down, &x, &y);
        }
        assert(both.pad.wind > 0 && both.key.wind > 0);
        key_wind = both.key.wind;
        key_x = both.key.remainder_x;
        key_y = both.key.remainder_y;
        arcade_interactive_pad_changed(&both);
        assert(both.pad.wind == 0);
        assert(both.pad.remainder_x == 0 && both.pad.remainder_y == 0);
        assert(both.key.wind == key_wind);
        assert(both.key.remainder_x == key_x);
        assert(both.key.remainder_y == key_y);

        /* The next device starts as a fresh stick does. */
        for (i = 0; i < 80; ++i) {
            tick_counts(&both, 0, pad_right, pad_down, &x, &y);
            assert(x == isolated_x[i] && y == isolated_y[i]);
        }
    }
}

static void test_mixed_source_policy(void)
{
    ArcadeInteractiveInput keys;
    ArcadeInteractiveInput mixed;
    int x;
    int y;
    int i;

    /* Each source's wind ignores the others. */
    start_race(&keys);
    for (i = 0; i < 30; ++i) {
        (void)arcade_interactive_tick(&keys, &game, 0, 1.0f, 0, 0);
        assert(keys.key.wind == 0);
    }
    start_race(&keys);
    for (i = 0; i < 30; ++i) {
        (void)arcade_interactive_tick(&keys, &game, KEY_PLUS_X, 0, 0, 0);
        assert(keys.pad.wind == 0);
    }
    /* The mouse changes neither source. */
    start_race(&keys);
    mixed = keys;
    for (i = 0; i < 30; ++i) {
        (void)arcade_interactive_tick(&keys, &game, KEY_PLUS_X, 0, 0, 0);
        arcade_interactive_add_mouse(&mixed, 3, -2);
        (void)arcade_interactive_tick(&mixed, &game, KEY_PLUS_X, 0, 0, 0);
        assert(keys.key.wind == mixed.key.wind);
        assert(keys.key.remainder_x == mixed.key.remainder_x);
        assert(keys.key.remainder_y == mixed.key.remainder_y);
        assert(mixed.pad.wind == 0);
    }
    /* A fully wound stick doesn't lift the keyboard's wind, or the reverse. */
    start_race(&mixed);
    for (i = 0; i < 60; ++i) {
        (void)arcade_interactive_tick(&mixed, &game, 0, 1.0f, 0, 0);
    }
    (void)arcade_interactive_tick(&mixed, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert(mixed.pad.wind == ARCADE_WIND_FULL);
    assert(mixed.key.wind == ARCADE_WIND_CHARGE);

    /* Keyboard and stick together, same direction: still the 96 ceiling. */
    start_race(&mixed);
    {
        int body;
        float a = MARBLE_SCREEN_AXIS;
        for (body = 0; body < 14; ++body) {
            body_totals(&mixed, KEY_PLUS_X, -a, a, &x, &y);
        }
        assert(mixed.key.wind == ARCADE_WIND_FULL);
        assert(mixed.pad.wind == ARCADE_WIND_FULL);
        assert(abs((int)lroundf(hypotf((float)x, (float)y)) - 96) <= 1);
    }

    /* Opposed at full, they cancel. */
    start_race(&mixed);
    {
        int body;
        float a = MARBLE_SCREEN_AXIS;
        for (body = 0; body < 14; ++body) {
            body_totals(&mixed, KEY_PLUS_X, a, -a, &x, &y);
        }
        assert(abs(x) <= 1 && abs(y) <= 1);
    }

    /* The mouse adds real counts on top, past the 96, with no wind. */
    start_race(&mixed);
    arcade_interactive_add_mouse(&mixed, 10, 0);
    (void)arcade_interactive_tick(&mixed, &game, 0, 0, 0, 0);
    assert(mixed.key.wind == 0 && mixed.pad.wind == 0);
    assert(game.arcade_trackball_x == (int)lroundf(marble_world_x(10, 0)));
    assert(game.arcade_trackball_y == (int)lroundf(-marble_world_y(10, 0)));
    assert(mixed.raw_mouse_x == 0 && mixed.raw_mouse_y == 0);
    start_race(&mixed);
    {
        int body;
        for (body = 0; body < 14; ++body) {
            body_totals(&mixed, KEY_PLUS_X, 0, 0, &x, &y);
        }
        /* Screen down-left 20 pixels is +x, 28.3 counts. */
        arcade_interactive_add_mouse(&mixed, -20, 20);
        body_totals(&mixed, KEY_PLUS_X, 0, 0, &x, &y);
        assert(x >= 96 + 26);
    }

    /* Opposite keys cancel, so nothing charges. */
    start_race(&keys);
    (void)arcade_interactive_tick(&keys, &game, INPUT_LEFT | INPUT_RIGHT,
                                  0, 0, 0);
    assert(keys.key.wind == 0);
}

static void test_rejects_bad_axes(void)
{
    static const float bad[][2] = {
        {NAN, 0}, {0, NAN}, {INFINITY, 0}, {0, -INFINITY},
        {2.01f, 0}, {0, -2.01f}, {1e30f, 1e30f}, {-40000.0f, 0},
    };
    size_t i;
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        ArcadeInteractiveInput input;
        NativeControls controls;
        start_race(&input);
        controls = arcade_interactive_tick(&input, &game, 0, bad[i][0],
                                           bad[i][1], 0);
        assert(controls.move_x == 0 && controls.move_y == 0);
        assert(input.pad.wind == 0);
        assert(game.arcade_trackball_x == 0 && game.arcade_trackball_y == 0);
    }
    /* The largest real reading is accepted: stick plus d-pad on an axis. */
    {
        float right = 2.0f;
        float down = 0;
        arcade_pad_sanitize(&right, &down);
        assert(right == 1.0f && down == 0);
    }
}

static void test_rejects_bad_mouse(void)
{
    ArcadeInteractiveInput input;
    int i;

    start_race(&input);
    arcade_interactive_add_mouse(&input, NAN, 1);
    arcade_interactive_add_mouse(&input, 1, INFINITY);
    arcade_interactive_add_mouse(&input, 1e30f, 0);
    arcade_interactive_add_mouse(&input, 0, -40000.0f);
    assert(input.raw_mouse_x == 0 && input.raw_mouse_y == 0);

    /* Motions that are each legal can't overflow the total or the counts. */
    for (i = 0; i < 10; ++i) {
        arcade_interactive_add_mouse(&input, 32767.0f, -32767.0f);
    }
    assert(input.raw_mouse_x == ARCADE_MOUSE_MAX_COUNTS);
    assert(input.raw_mouse_y == -ARCADE_MOUSE_MAX_COUNTS);
    (void)arcade_interactive_tick(&input, &game, 0, 0, 0, 0);
    assert(abs(game.arcade_trackball_x) <= 32767);
    assert(abs(game.arcade_trackball_y) <= 32767);
}

static void charge(ArcadeInteractiveInput *input)
{
    int i;
    for (i = 0; i < 20; ++i) {
        (void)arcade_interactive_tick(input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    }
    input->key.remainder_x = 0.5f;
    input->pad.remainder_y = 0.5f;
    arcade_interactive_add_mouse(input, 5, 5);
    assert(input->key.wind > 0 && input->pad.wind > 0);
    assert(game.arcade_trackball_x != 0 || game.arcade_trackball_y != 0);
}

static void assert_flushed(const ArcadeInteractiveInput *input)
{
    assert(input->key.wind == 0 && input->pad.wind == 0);
    assert(input->key.remainder_x == 0 && input->key.remainder_y == 0);
    assert(input->pad.remainder_x == 0 && input->pad.remainder_y == 0);
    assert(input->raw_mouse_x == 0 && input->raw_mouse_y == 0);
    assert(game.arcade_trackball_x == 0 && game.arcade_trackball_y == 0);
}

static void test_resets(void)
{
    ArcadeInteractiveInput input;
    NativeControls controls;
    NativeControls idle = {0, 0, 0};
    const NativeLevel *beginner =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    NativeLevel beginner_arcade = *beginner;

    /* Focus loss flushes at once, and held input stops reaching the game. */
    start_race(&input);
    charge(&input);
    arcade_interactive_set_focus(&input, &game, false);
    assert_flushed(&input);
    controls = arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 1.0f,
                                       INPUT_START);
    assert(controls.move_x == 0 && controls.move_y == 0 &&
           controls.actions == 0);
    assert_flushed(&input);
    arcade_interactive_set_focus(&input, &game, true);
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 0, 0, 0);
    assert(input.key.wind == ARCADE_WIND_CHARGE);

    /* Title. */
    start_race(&input);
    charge(&input);
    game.mode = GAME_TITLE;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);

    /* A restart returns to the countdown, where nothing charges. */
    start_race(&input);
    charge(&input);
    native_game_start_with_carry(&game, 0);
    assert(game.countdown_time > 0);
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0,
                                  INPUT_RESTART);
    assert_flushed(&input);
    native_game_update_controls(&game, 1.0f / 120.0f, idle);
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);

    /* Level change, including one that stays in the same mode. */
    start_race(&input);
    charge(&input);
    beginner_arcade.arcade_physics_enabled = true;
    game.level = &beginner_arcade;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);

    /* Leaving play for the finish or time-up. */
    start_race(&input);
    charge(&input);
    game.mode = GAME_FINISHED;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);
    start_race(&input);
    charge(&input);
    game.mode = GAME_TIME_UP;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);

    /* The marble isn't under control while broken, captured or held. */
    start_race(&input);
    charge(&input);
    game.shatter_time = 1.0f;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);
    start_race(&input);
    charge(&input);
    game.player_captured = true;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);
    start_race(&input);
    charge(&input);
    game.respawn_cue_time = 1.0f;
    (void)arcade_interactive_tick(&input, &game, KEY_PLUS_X, 1.0f, 0, 0);
    assert_flushed(&input);
}

static void test_mouse_capture_gate(void)
{
    ArcadeInteractiveInput input;
    NativeLevel legacy = *practice();

    start_race(&input);
    assert(arcade_interactive_capture_wanted(&game, true));
    assert(!arcade_interactive_capture_wanted(&game, false));

    /* Respawn holds stay captured, or each fall would warp the pointer. */
    game.shatter_time = 1.0f;
    game.respawn_cue_time = 1.0f;
    assert(arcade_interactive_capture_wanted(&game, true));
    game.shatter_time = 0;
    game.respawn_cue_time = 0;

    game.countdown_time = 1.0f;
    assert(!arcade_interactive_capture_wanted(&game, true));
    game.countdown_time = 0;
    game.mode = GAME_TITLE;
    assert(!arcade_interactive_capture_wanted(&game, true));
    game.mode = GAME_FINISHED;
    assert(!arcade_interactive_capture_wanted(&game, true));
    game.mode = GAME_TIME_UP;
    assert(!arcade_interactive_capture_wanted(&game, true));

    game.mode = GAME_PLAYING;
    legacy.arcade_physics_enabled = false;
    game.level = &legacy;
    assert(!arcade_interactive_capture_wanted(&game, true));
}

/*
 * A player's route from the real title screen, with keys only. Points are cells
 * along the MAME P1_P2 capture, with a speed limit in cells per second.
 */
static const float route[][3] = {
    {20, 18.4f, 3},     {26.5f, 20.1f, 3},  {33, 22.3f, 3},
    {35, 23.5f, 2},     {35.6f, 26, 2.5f},  {36, 29, 2.5f},
    {37, 33, 3},        {38.5f, 37, 3},     {41, 41.5f, 3},
    {44, 43.4f, 3},     {46.5f, 45, 3},     {48.5f, 47.3f, 2.5f},
    {50.6f, 48.8f, 2.5f}, {51, 50.5f, 2},   {51.1f, 53.2f, 2},
    {52, 54.8f, 2},     {54.5f, 56, 2},     {56.67f, 55.99f, 1.2f},
};
#define ROUTE_COUNT (int)(sizeof(route) / sizeof(route[0]))

static double cell_x(void)
{
    return game.arcade_planar_body.position_x / q19_per_cell;
}

static double cell_y(void)
{
    return game.arcade_planar_body.position_y / q19_per_cell;
}

static uint32_t steer_keys(float target_x, float target_y, float limit)
{
    double vx = game.arcade_planar_body.velocity_x / q19_per_cell * 30.0;
    double vy = game.arcade_planar_body.velocity_y / q19_per_cell * 30.0;
    double dx = target_x - cell_x();
    double dy = target_y - cell_y();
    double distance = hypot(dx, dy);
    double speed = distance > 0.001 ? fmin(limit, distance * 2.0) : 0;
    double ax = (distance > 0.001 ? dx / distance : 0) * speed - vx;
    double ay = (distance > 0.001 ? dy / distance : 0) * speed - vy;
    double size = hypot(ax, ay);
    float right = marble_screen_right((float)ax, (float)ay);
    float down = marble_screen_down((float)ax, (float)ay);
    double threshold = 0.38 * size;
    uint32_t keys = 0;

    if (size < 0.35) return 0;
    if (right > threshold) keys |= INPUT_RIGHT;
    else if (right < -threshold) keys |= INPUT_LEFT;
    if (down > threshold) keys |= INPUT_DOWN;
    else if (down < -threshold) keys |= INPUT_UP;
    return keys;
}

#define MAX_LANDINGS 8
typedef struct RunResult {
    bool reached_ramp;
    double start_x;
    double start_y;
    int takeoffs;
    int takeoff_body[MAX_LANDINGS];
    double takeoff_z[MAX_LANDINGS];
    double takeoff_speed[MAX_LANDINGS];
    int landings;
    double landing_x[MAX_LANDINGS];
    double landing_y[MAX_LANDINGS];
    float landing_severity[MAX_LANDINGS];
    unsigned approach_falls;
    unsigned falls;
    GameMode mode;
} RunResult;

/*
 * Title, Start, countdown, the route to the capture's start, then hold the keys
 * for hold_bodies. SOURCE_STICK pushes the stick fully the same way as the keys.
 * SOURCE_PARENT_32 is the game's base 32 counts only, as main had before this
 * repair. Bodies count from GO.
 */
typedef enum InputSource { SOURCE_KEYS, SOURCE_STICK, SOURCE_PARENT_32 } InputSource;

static RunResult run_from_real_start(uint32_t hold_keys, int hold_bodies,
                                     InputSource source)
{
    ArcadeInteractiveInput input;
    RunResult result;
    int point = 0;
    int tick;
    int hold_start = -1;
    int title_ticks = 20;
    bool was_air = false;
    int go_tick = -1;
    int ground_body = 0;
    double ground_z = 0;

    memset(&result, 0, sizeof(result));
    native_game_init(&game, practice());
    arcade_interactive_init(&input);
    for (tick = 0; tick < 120 * 50; ++tick) {
        uint32_t keys = 0;
        uint32_t actions = 0;
        NativeControls controls;
        bool air;

        if (game.mode == GAME_TITLE) {
            if (title_ticks-- <= 0) actions = INPUT_START;
        } else if (game.mode == GAME_PLAYING && game.countdown_time <= 0) {
            if (go_tick < 0) go_tick = tick;
            if (!result.reached_ramp) {
                double vx = game.arcade_planar_body.velocity_x / q19_per_cell;
                double vy = game.arcade_planar_body.velocity_y / q19_per_cell;
                while (point < ROUTE_COUNT - 1 &&
                       hypot(cell_x() - route[point][0],
                             cell_y() - route[point][1]) <
                           (point == ROUTE_COUNT - 2 ? 0.5 : 1.2)) {
                    ++point;
                }
                keys = steer_keys(route[point][0], route[point][1],
                                  route[point][2]);
                if (point == ROUTE_COUNT - 1 &&
                    hypot(cell_x() - route[point][0],
                          cell_y() - route[point][1]) < 0.2 &&
                    hypot(vx, vy) * 30.0 < 0.5) {
                    result.reached_ramp = true;
                    result.start_x = cell_x();
                    result.start_y = cell_y();
                    result.approach_falls = game.falls;
                    hold_start = tick;
                }
            } else if (tick - hold_start < hold_bodies * 4) {
                keys = hold_keys;
            }
        }
        if (source == SOURCE_KEYS) {
            controls = arcade_interactive_tick(&input, &game, keys, 0, 0, actions);
        } else if (source == SOURCE_STICK) {
            controls = arcade_interactive_tick(
                &input, &game, 0, arcade_key_axis(keys, INPUT_RIGHT, INPUT_LEFT),
                arcade_key_axis(keys, INPUT_DOWN, INPUT_UP), actions);
        } else {
            controls = native_controls_from_screen(
                arcade_key_axis(keys, INPUT_RIGHT, INPUT_LEFT),
                arcade_key_axis(keys, INPUT_DOWN, INPUT_UP), actions);
        }
        {
            unsigned falls_before = game.falls;
            bool body_edge = game.arcade_body_time <= 0.000001f;
            native_game_update_controls(&game, 1.0f / 120.0f, controls);
            air = game.arcade_support_state != ARCADE_SUPPORT_GROUNDED;
            if (!air && body_edge) {
                ground_body = (tick - go_tick) / ARCADE_INPUT_TICKS_PER_BODY;
                ground_z = game.arcade_grounded_z_q16 / 65536.0 - 16384.0;
            }
            if (result.reached_ramp) {
                if (air && !was_air && result.takeoffs < MAX_LANDINGS) {
                    result.takeoff_body[result.takeoffs] = ground_body;
                    result.takeoff_z[result.takeoffs] = ground_z;
                    result.takeoff_speed[result.takeoffs] =
                        hypot(game.arcade_planar_body.velocity_x,
                              game.arcade_planar_body.velocity_y) /
                        q19_per_cell * 30.0;
                    ++result.takeoffs;
                }
                /* A respawn sets the marble down too; that isn't a landing. */
                if (!air && was_air && game.falls == falls_before &&
                    result.landings < MAX_LANDINGS) {
                    result.landing_x[result.landings] = cell_x();
                    result.landing_y[result.landings] = cell_y();
                    result.landing_severity[result.landings] =
                        game.dizzy_severity;
                    ++result.landings;
                }
            }
            was_air = air;
        }
        if (result.reached_ramp && game.falls > result.approach_falls) break;
        if (game.mode == GAME_FINISHED || game.mode == GAME_TIME_UP) break;
    }
    result.falls = game.falls;
    result.mode = game.mode;
    return result;
}

static bool landed_near(const RunResult *run, int index, double x, double y,
                        double tolerance)
{
    return run->landings > index &&
           hypot(run->landing_x[index] - x, run->landing_y[index] - y) <=
               tolerance;
}

static void print_run(const char *name, const RunResult *run)
{
    int i;
    printf("%s: start %.2f,%.2f, falls %u, mode %d", name, run->start_x,
           run->start_y, run->falls, (int)run->mode);
    for (i = 0; i < run->takeoffs && i < MAX_LANDINGS; ++i) {
        printf(" | off body %d z %.2f speed %.2f", run->takeoff_body[i],
               run->takeoff_z[i], run->takeoff_speed[i]);
        if (i < run->landings) {
            printf(" -> %.2f,%.2f severity %.0f", run->landing_x[i],
                   run->landing_y[i], run->landing_severity[i]);
        }
    }
    putchar('\n');
}

static void check_pinned(const RunResult *run, int index, int body, double z,
                         double x, double y, float severity)
{
    assert(run->takeoffs > index && run->landings > index);
    assert(run->takeoff_body[index] == body);
    assert(fabs(run->takeoff_z[index] - z) < 0.01);
    assert(landed_near(run, index, x, y, 0.02));
    assert(run->landing_severity[index] == severity);
}

/*
 * Each run from the title on this tree, pinned to its last grounded body, Z and
 * severity. Severity is that body's height above the deck, so it moves with the
 * 30 Hz phase on the ramp: unmodified MAME gives 13, 16 and 18 on nearby inputs.
 *
 * P3 lands 0.60 from the capture's 46.0,54.8. That is the input, not the physics:
 * the same counts from this start land at 46.58,54.70 in MAME and in the game
 * (work/support_capture/tapes/k3n_m.tape), so the capture is only a tolerance for
 * P1 and P2.
 */
static void check_real_start_jumps(InputSource source, const char *name)
{
    RunResult run;
    char label[32];

    run = run_from_real_start(KEY_PLUS_X, 24, source);
    snprintf(label, sizeof(label), "P1+P2 %s", name);
    print_run(label, &run);
    assert(run.reached_ramp && run.approach_falls == 0);
    check_pinned(&run, 0, 762, -27.75, 66.36, 57.11, 16);
    assert(landed_near(&run, 0, 66.30, 57.21, 0.5));
    check_pinned(&run, 1, 785, -36.00, 72.17, 58.46, 0);
    assert(landed_near(&run, 1, 72.02, 58.71, 0.5));

    run = run_from_real_start(KEY_MINUS_X, 24, source);
    snprintf(label, sizeof(label), "P3 %s", name);
    print_run(label, &run);
    assert(run.reached_ramp && run.approach_falls == 0);
    check_pinned(&run, 0, 764, -28.50, 46.60, 54.91, 15);
}

/* The same player without the repair: 32 counts can't make any of these. */
static void test_parent_32_counts_cannot_jump(void)
{
    static const int holds[] = {20, 30, 60};
    size_t i;
    for (i = 0; i < sizeof(holds) / sizeof(holds[0]); ++i) {
        RunResult run = run_from_real_start(KEY_PLUS_X, holds[i],
                                            SOURCE_PARENT_32);
        assert(run.reached_ramp && run.approach_falls == 0);
        assert(!landed_near(&run, 0, 66.30, 57.21, 1.5));
        assert(run.mode != GAME_FINISHED);
        run = run_from_real_start(KEY_MINUS_X, holds[i], SOURCE_PARENT_32);
        assert(run.reached_ramp);
        assert(!landed_near(&run, 0, 46.0, 54.8, 1.5));
    }
}

/*
 * Diagnostic only: these real-start holds fall in both MAME and native and are
 * therefore not a success oracle. The captured-start k3_44 finish is covered by
 * the separate exact-Z transaction/replay evidence, not blessed here as a fall.
 */
static void report_real_start_shortcut(InputSource source, const char *name)
{
    static const int holds[] = {38, 44, 50};
    size_t i;
    for (i = 0; i < sizeof(holds) / sizeof(holds[0]); ++i) {
        RunResult run = run_from_real_start(KEY_PLUS_X, holds[i], source);
        printf("shortcut %s, hold %d: mode %d, falls %u, last off z %.2f\n",
               name, holds[i], (int)run.mode, run.falls,
               run.takeoffs > 0 ? run.takeoff_z[run.takeoffs - 1] : 0.0);
    }
}

int main(void)
{
    test_charge_and_release_contract();
    test_residue_clears_per_axis();
    test_tap_stays_at_base();
    test_reversal_and_turn_inherit_wind();
    test_diagonal_shares_radially();
    test_composition_ceiling();
    test_exact_body_projection();
    test_production_mixed_heading_ceiling();
    test_temporal_mixed_heading_ceiling();
    test_stick_axis_deadzone();
    test_full_stick_reaches_ceiling();
    test_stick_authority_is_continuous();
    test_sources_cannot_change_each_other();
    test_mixed_source_policy();
    test_rejects_bad_axes();
    test_rejects_bad_mouse();
    test_resets();
    test_mouse_capture_gate();
    check_real_start_jumps(SOURCE_KEYS, "keys");
    check_real_start_jumps(SOURCE_STICK, "stick");
    test_parent_32_counts_cannot_jump();
    report_real_start_shortcut(SOURCE_KEYS, "keys");
    report_real_start_shortcut(SOURCE_STICK, "stick");
    puts("arcade input windup tests passed");
    return 0;
}
