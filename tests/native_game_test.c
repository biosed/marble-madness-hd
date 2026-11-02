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

static bool drop_until_contact(NativeGame *game, float drop_height,
                               float *dizzy_strength)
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
        if (has_event(game, GAME_EVENT_DIZZY, dizzy_strength)) return true;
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
    CHECK(!drop_until_contact(&game, 0.45f, &strength),
          "an ordinary short drop does not cause dizziness");
    CHECK(game.dizzy_time == 0, "short drop leaves dizzy_time at zero");

    prepare_playing(&game);
    CHECK(drop_until_contact(&game, 3.0f, &strength),
          "a long hard drop emits GAME_EVENT_DIZZY");
    CHECK(strength >= 7.0f, "dizzy event carries hard impact strength (%.2f)",
          strength);
    CHECK(game.dizzy_time > 1.19f && game.dizzy_time <= 1.2f,
          "hard landing starts about 1.2 seconds of dizziness (%.3f)",
          game.dizzy_time);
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
    test_dizzy_control_and_decay();
    test_render_and_restart();
    if (failures != 0) {
        fprintf(stderr, "%d native game test(s) failed\n", failures);
        return 1;
    }
    puts("native game tests passed");
    return 0;
}
