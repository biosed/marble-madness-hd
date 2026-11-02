#include "native_game.h"
#include "render_view.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, ...)                                                \
    do {                                                                     \
        if (condition) {                                                     \
            printf("  ok    ");                                             \
        } else {                                                             \
            printf("  FAIL  ");                                             \
            ++failures;                                                      \
        }                                                                    \
        printf(__VA_ARGS__);                                                 \
        putchar('\n');                                                       \
    } while (0)

static const CourseSurface test_surface = {
    -20, -20, 20, 20, 0, 0, 0, SURFACE_STONE, {80, 160, 240},
};

static const NativeLevel test_level = {
    "DIZZY TEST",
    &test_surface,
    1,
    NULL,
    0,
    {0, 0, 0.72f},
    {18, 18, 0.72f},
    0.5f,
    60.0f,
};

static void prepare_playing(NativeGame *game)
{
    native_game_init(game, &test_level);
    native_game_start(game);
    game->countdown_time = 0;
}

static bool has_event(const NativeGame *game, NativeGameEventType type,
                      float *strength)
{
    size_t i;
    for (i = 0; i < game->event_count; ++i) {
        if (game->events[i].type == type) {
            if (strength != NULL) *strength = game->events[i].strength;
            return true;
        }
    }
    return false;
}

static bool drop_until_event(NativeGame *game, float drop_height,
                             NativeGameEventType type, float *strength)
{
    unsigned step;
    game->marble_position = (Vec3){0, 0, game->marble_radius + drop_height};
    game->previous_marble_position = game->marble_position;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->grounded = false;
    game->fall_time = 0;
    for (step = 0; step < 180; ++step) {
        native_game_update_controls(game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        if (has_event(game, type, strength)) return true;
        if (game->grounded && step > 0) return false;
    }
    return false;
}

static void test_landing_threshold(void)
{
    NativeGame game;
    float strength = 0;

    puts("landing threshold");
    prepare_playing(&game);
    CHECK(!drop_until_event(&game, 0.45f, GAME_EVENT_DIZZY, &strength),
          "an ordinary short drop does not cause dizziness");
    CHECK(game.dizzy_time == 0, "short drop leaves dizzy_time at zero");

    prepare_playing(&game);
    CHECK(drop_until_event(&game, 3.0f, GAME_EVENT_DIZZY, &strength),
          "a long hard drop emits GAME_EVENT_DIZZY");
    CHECK(strength >= 7.0f, "dizzy event carries hard impact strength (%.2f)",
          strength);
    CHECK(game.dizzy_time > 1.19f && game.dizzy_time <= 1.2f,
          "hard landing starts about 1.2 seconds of dizziness (%.3f)",
          game.dizzy_time);
}

static void test_shatter_lifecycle(void)
{
    NativeGame game;
    RenderView view;
    Vec3 impact;
    Vec3 checkpoint;
    float strength = 0;
    float elapsed_at_impact;
    float time_at_impact;
    uint64_t active_hash;
    unsigned step;
    bool repeated = false;

    puts("extreme landing shatter");
    prepare_playing(&game);
    CHECK(drop_until_event(&game, 8.0f, GAME_EVENT_SHATTER, &strength),
          "a much longer drop emits GAME_EVENT_SHATTER");
    CHECK(strength >= 14.0f,
          "shatter event carries extreme impact strength (%.2f)", strength);
    CHECK(!has_event(&game, GAME_EVENT_DIZZY, NULL),
          "shatter supersedes the dizzy event");
    CHECK(!has_event(&game, GAME_EVENT_IMPACT, NULL),
          "shatter supersedes the ordinary impact event");
    CHECK(game.shatter_time > 0.64f && game.shatter_time <= 0.65f &&
              game.falls == 0,
          "shatter holds the impact state before respawn (%.3f)",
          game.shatter_time);

    impact = game.shatter_position;
    checkpoint = game.checkpoint;
    elapsed_at_impact = game.elapsed;
    time_at_impact = game.time_remaining;
    active_hash = native_game_state_hash(&game);
    view = native_game_render_view(&game, 1.0f);
    CHECK(view.shatter_time == game.shatter_time &&
              view.shatter_position.x == impact.x &&
              view.shatter_position.y == impact.y &&
              view.shatter_position.z == impact.z,
          "RenderView publishes persistent shatter time and position");
    game.shatter_position.x += 0.25f;
    CHECK(native_game_state_hash(&game) != active_hash,
          "state hash includes persistent shatter state");
    game.shatter_position = impact;

    for (step = 0; step < 20; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
        if (has_event(&game, GAME_EVENT_SHATTER, NULL)) repeated = true;
    }
    CHECK(!repeated, "shatter event is emitted exactly once per landing");
    CHECK(game.marble_position.x == impact.x &&
              game.marble_position.y == impact.y &&
              game.marble_position.z == impact.z &&
              game.marble_velocity.x == 0 && game.marble_velocity.y == 0 &&
              game.marble_velocity.z == 0,
          "marble motion stays frozen during the shatter effect");
    CHECK(game.elapsed > elapsed_at_impact &&
              game.time_remaining < time_at_impact,
          "race clock continues during the shatter effect");
    CHECK(game.checkpoint.x == checkpoint.x &&
              game.checkpoint.y == checkpoint.y &&
              game.checkpoint.z == checkpoint.z,
          "shatter impact never promotes a checkpoint");
    CHECK(game.shatter_time > 0 && game.falls == 0,
          "respawn waits while the shatter effect is active");

    for (; step < 85; ++step) {
        native_game_update_controls(&game, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(game.shatter_time == 0 && game.falls == 1,
          "shatter respawns once after the effect window");
    CHECK(game.marble_position.x == game.checkpoint.x &&
              game.marble_position.y == game.checkpoint.y &&
              game.marble_position.z == game.checkpoint.z,
          "shatter respawn returns to the checkpoint");
    CHECK(!has_event(&game, GAME_EVENT_FALL, NULL),
          "shatter respawn does not also emit the ordinary fall event");

    prepare_playing(&game);
    game.shatter_time = 0.02f;
    game.shatter_position = game.marble_position;
    game.grounded = false;
    game.time_remaining = 0.005f;
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    CHECK(game.mode == GAME_TIME_UP && game.shatter_time == 0,
          "shatter effect finishes when time expires");
    CHECK(game.falls == 0,
          "time-up during shatter does not respawn after the race");
}

static void test_dizzy_control_and_decay(void)
{
    NativeGame normal;
    NativeGame dizzy;
    NativeGame resting;
    unsigned step;

    puts("dizzy control and decay");
    prepare_playing(&normal);
    prepare_playing(&dizzy);
    dizzy.dizzy_time = 1.2f;
    for (step = 0; step < 30; ++step) {
        NativeControls controls = {1, 0, 0};
        native_game_update_controls(&normal, 1.0f / 120.0f, controls);
        native_game_update_controls(&dizzy, 1.0f / 120.0f, controls);
    }
    CHECK(dizzy.marble_velocity.x < normal.marble_velocity.x * 0.8f,
          "dizziness reduces steering authority (%.2f vs %.2f)",
          dizzy.marble_velocity.x, normal.marble_velocity.x);
    CHECK(fabsf(dizzy.marble_velocity.y) > 0.001f &&
              fabsf(dizzy.marble_velocity.y) < 0.5f,
          "dizziness adds a slight bounded wobble (vy %.3f)",
          dizzy.marble_velocity.y);

    prepare_playing(&resting);
    resting.dizzy_time = 1.2f;
    for (step = 0; step < 145; ++step) {
        native_game_update_controls(&resting, 1.0f / 120.0f,
                                    (NativeControls){0, 0, 0});
    }
    CHECK(resting.dizzy_time == 0,
          "dizziness clears after its 1.2 second recovery window");
    CHECK(fabsf(resting.marble_position.x) < 0.000001f &&
              fabsf(resting.marble_position.y) < 0.000001f,
          "wobble never drifts a hands-off marble");
}

static void test_render_and_restart(void)
{
    NativeGame game;
    RenderView view;
    uint64_t normal_hash;
    uint64_t dizzy_hash;

    puts("render and restart state");
    prepare_playing(&game);
    normal_hash = native_game_state_hash(&game);
    game.dizzy_time = 0.75f;
    dizzy_hash = native_game_state_hash(&game);
    view = native_game_render_view(&game, 0.5f);
    CHECK(view.dizzy_time == game.dizzy_time,
          "RenderView publishes dizzy_time (%.2f)", view.dizzy_time);
    CHECK(normal_hash != dizzy_hash, "state hash includes dizziness");
    native_game_start(&game);
    CHECK(game.dizzy_time == 0, "restart clears dizziness immediately");

    prepare_playing(&game);
    game.dizzy_time = 0.75f;
    game.marble_position.z = -15.0f;
    game.grounded = false;
    native_game_update_controls(&game, 1.0f / 120.0f,
                                (NativeControls){0, 0, 0});
    CHECK(game.falls == 1 && game.dizzy_time == 0,
          "fall respawn clears dizziness");

    game.mode = GAME_FINISHED;
    game.dizzy_time = 0.02f;
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    native_game_update_controls(&game, 0.01f, (NativeControls){0, 0, 0});
    CHECK(game.dizzy_time == 0,
          "dizziness still recovers after finish or time-up");
}

int main(void)
{
    test_landing_threshold();
    test_shatter_lifecycle();
    test_dizzy_control_and_decay();
    test_render_and_restart();
    if (failures != 0) {
        fprintf(stderr, "%d native game test(s) failed\n", failures);
        return 1;
    }
    puts("native game tests passed");
    return 0;
}
