#include "audio.h"
#include "hd_gpu.h"
#include "levels.h"
#include "levels_arcade_preview.h"
#include "native_game.h"

#include <SDL3/SDL.h>

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Options {
    bool headless;
    bool autoplay;
    bool benchmark;
    bool fullscreen;
    bool level_explicit;
    unsigned level_index;
    int arcade_preview_index;
    unsigned steps;
    unsigned benchmark_frames;
    int width;
    int height;
    const char *preview_path;
    HdPreset preset;
    HdCameraProfile camera_profile;
} Options;

static void usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s [OPTIONS]\n\n"
            "A standalone native Marble Madness-inspired rebuild. No ROM required.\n\n"
            "  --headless       run deterministic game logic without a window\n"
            "  --autoplay       use the native course-following test controller\n"
            "  --level N        select race 1-6 (default 1)\n"
            "  --arcade-preview practice|beginner\n"
            "                  play reviewed terrain with frozen/estimated gaps\n"
            "  --steps N        fixed 120 Hz steps for headless mode (default 1200)\n"
            "  --width N        initial window width (default 1280)\n"
            "  --height N       initial window height (default 720)\n"
            "  --preview FILE   render a deterministic BMP preview and exit\n"
            "  --fullscreen     use a borderless desktop fullscreen window\n"
            "  --preset NAME    low, default, or high (default: default)\n"
            "  --camera NAME    arcade, wide, or legacy (default: arcade)\n"
            "  --bench          run the fixed offscreen GPU benchmark and exit\n"
            "  --bench-frames N benchmark frame count (default 300)\n"
            "  --help           show this help\n",
            program);
}

static bool parse_preset(const char *text, HdPreset *preset)
{
    if (strcmp(text, "low") == 0) {
        *preset = HD_PRESET_LOW;
    } else if (strcmp(text, "default") == 0) {
        *preset = HD_PRESET_DEFAULT;
    } else if (strcmp(text, "high") == 0) {
        *preset = HD_PRESET_HIGH;
    } else {
        return false;
    }
    return true;
}

static bool parse_camera_profile(const char *text, HdCameraProfile *profile)
{
    if (strcmp(text, "arcade") == 0) {
        *profile = HD_CAMERA_ARCADE;
    } else if (strcmp(text, "wide") == 0) {
        *profile = HD_CAMERA_WIDE;
    } else if (strcmp(text, "legacy") == 0) {
        *profile = HD_CAMERA_LEGACY;
    } else {
        return false;
    }
    return true;
}

static bool parse_unsigned(const char *text, unsigned *value)
{
    char *end;
    unsigned long parsed;
    errno = 0;
    parsed = strtoul(text, &end, 10);
    if (errno != 0 || *text == '\0' || *end != '\0' || parsed > 100000000ul) {
        return false;
    }
    *value = (unsigned)parsed;
    return true;
}

static bool parse_options(int argc, char **argv, Options *options)
{
    int i;
    *options = (Options){
        .steps = 1200,
        .benchmark_frames = 300,
        .width = 1280,
        .height = 720,
        .preset = HD_PRESET_DEFAULT,
        .camera_profile = HD_CAMERA_ARCADE,
        .arcade_preview_index = -1,
    };
    for (i = 1; i < argc; ++i) {
        unsigned parsed;
        if (strcmp(argv[i], "--headless") == 0) {
            options->headless = true;
        } else if (strcmp(argv[i], "--autoplay") == 0) {
            options->autoplay = true;
        } else if (strcmp(argv[i], "--bench") == 0) {
            options->benchmark = true;
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            options->fullscreen = true;
        } else if (strcmp(argv[i], "--level") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &parsed) || parsed == 0 ||
                parsed > native_level_count()) {
                fprintf(stderr, "invalid level (expected 1-%zu): %s\n",
                        native_level_count(), argv[i]);
                return false;
            }
            options->level_index = parsed - 1;
            options->level_explicit = true;
        } else if (strcmp(argv[i], "--arcade-preview") == 0 &&
                   i + 1 < argc) {
            const char *name = argv[++i];
            if (options->arcade_preview_index >= 0) {
                fprintf(stderr, "--arcade-preview may be specified only once\n");
                return false;
            }
            if (strcmp(name, "practice") == 0) {
                options->arcade_preview_index = NATIVE_ARCADE_PREVIEW_PRACTICE;
            } else if (strcmp(name, "beginner") == 0) {
                options->arcade_preview_index = NATIVE_ARCADE_PREVIEW_BEGINNER;
            } else {
                fprintf(stderr,
                        "invalid arcade preview (expected practice or beginner): %s\n",
                        name);
                return false;
            }
        } else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->steps)) {
                fprintf(stderr, "invalid step count: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--bench-frames") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->benchmark_frames) ||
                options->benchmark_frames == 0) {
                fprintf(stderr, "invalid benchmark frame count: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
            if (!parse_preset(argv[++i], &options->preset)) {
                fprintf(stderr, "invalid preset (expected low, default, or high): %s\n",
                        argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--camera") == 0 && i + 1 < argc) {
            if (!parse_camera_profile(argv[++i], &options->camera_profile)) {
                fprintf(stderr,
                        "invalid camera profile (expected arcade, wide, or legacy): %s\n",
                        argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &parsed) || parsed < 640 || parsed > 7680) {
                fprintf(stderr, "invalid width: %s\n", argv[i]);
                return false;
            }
            options->width = (int)parsed;
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &parsed) || parsed < 360 || parsed > 4320) {
                fprintf(stderr, "invalid height: %s\n", argv[i]);
                return false;
            }
            options->height = (int)parsed;
        } else if (strcmp(argv[i], "--preview") == 0 && i + 1 < argc) {
            options->preview_path = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout, argv[0]);
            exit(0);
        } else {
            fprintf(stderr, "unknown or incomplete option: %s\n", argv[i]);
            return false;
        }
    }
    if ((options->headless ? 1 : 0) + (options->benchmark ? 1 : 0) +
            (options->preview_path != NULL ? 1 : 0) > 1) {
        fprintf(stderr, "--headless, --bench, and --preview are mutually exclusive\n");
        return false;
    }
    if (options->level_explicit && options->arcade_preview_index >= 0) {
        fprintf(stderr, "--level and --arcade-preview are mutually exclusive\n");
        return false;
    }
    return true;
}

static bool arcade_preview_selected(const Options *options)
{
    return options->arcade_preview_index >= 0;
}

static const NativeLevel *selected_level(const Options *options)
{
    if (arcade_preview_selected(options)) {
        return native_arcade_preview_level(
            (size_t)options->arcade_preview_index);
    }
    return native_level_by_index(options->level_index);
}

static void report_arcade_preview(const Options *options)
{
    const char *slug;
    const char *gaps;
    if (!arcade_preview_selected(options)) return;
    slug = native_arcade_preview_slug((size_t)options->arcade_preview_index);
    gaps = native_arcade_preview_known_gaps(
        (size_t)options->arcade_preview_index);
    fprintf(stderr,
            "*** ARCADE TERRAIN PREVIEW - NOT EXACT: %s ***\n"
            "known gaps: %s\n"
            "production level registry and exactness flags remain unchanged.\n",
            slug != NULL ? slug : "invalid",
            gaps != NULL ? gaps : "invalid preview selection");
}

static uint32_t headless_demo_input(unsigned step)
{
    if (step < 240) return INPUT_DOWN;
    if (step < 480) return INPUT_RIGHT;
    if (step < 720) return INPUT_DOWN | INPUT_LEFT;
    if (step < 960) return INPUT_LEFT;
    return 0;
}

typedef struct AutoplayState {
    size_t course_route_index;
    unsigned observed_falls;
    bool initialized;
} AutoplayState;

static bool autoplay_course_target(const NativeGame *game,
                                   AutoplayState *state,
                                   float *target_x,
                                   float *target_y)
{
    const NativeCourseAsset *course = game->level->course;
    size_t index;
    float radius;

    if (course == NULL || course->route == NULL || course->route_count < 2) {
        return false;
    }
    /* Re-acquire the closest route node after a checkpoint respawn. */
    if (!state->initialized || state->observed_falls != game->falls) {
        float nearest_distance_squared = INFINITY;
        size_t nearest = 0;
        for (size_t i = 0; i < course->route_count; ++i) {
            float node_x = native_course_q_to_float(course->route[i].x_q);
            float node_y = native_course_q_to_float(course->route[i].y_q);
            float node_dx = node_x - game->marble_position.x;
            float node_dy = node_y - game->marble_position.y;
            float node_distance_squared =
                node_dx * node_dx + node_dy * node_dy;
            if (node_distance_squared < nearest_distance_squared) {
                nearest_distance_squared = node_distance_squared;
                nearest = i;
            }
        }
        index = nearest;
        state->observed_falls = game->falls;
        state->initialized = true;
    } else {
        index = state->course_route_index;
        if (index >= course->route_count) index = course->route_count - 1;
    }

    while (index + 1 < course->route_count) {
        const NativeCourseRouteNode *node = &course->route[index];
        float node_x = native_course_q_to_float(node->x_q);
        float node_y = native_course_q_to_float(node->y_q);
        float dx = node_x - game->marble_position.x;
        float dy = node_y - game->marble_position.y;
        radius = native_course_q_to_float(node->radius_q);
        if (dx * dx + dy * dy > radius * radius) break;
        ++index;
    }
    state->course_route_index = index;
    *target_x = native_course_q_to_float(course->route[index].x_q);
    *target_y = native_course_q_to_float(course->route[index].y_q);
    return true;
}

static uint32_t autoplay_input(const NativeGame *game, AutoplayState *state)
{
    unsigned surface = game->current_surface;
    float target_x;
    float target_y;
    float dx;
    float dy;
    float distance;
    float desired_x;
    float desired_y;
    float control_x;
    float control_y;
    float horizontal;
    float vertical;
    uint32_t input = 0;
    if (!autoplay_course_target(game, state, &target_x, &target_y)) {
        if (surface + 1 < game->level->surface_count) {
            const CourseSurface *current = &game->level->surfaces[surface];
            const CourseSurface *next = &game->level->surfaces[surface + 1];
            float next_x = (next->x0 + next->x1) * 0.5f;
            float next_y = (next->y0 + next->y1) * 0.5f;
            float margin_x = fminf(game->marble_radius + 0.15f,
                                   (current->x1 - current->x0) * 0.45f);
            float margin_y = fminf(game->marble_radius + 0.15f,
                                   (current->y1 - current->y0) * 0.45f);
            float transition_x;
            float transition_y;
            float transition_length;

            target_x = fmaxf(current->x0 + margin_x,
                             fminf(current->x1 - margin_x, next_x));
            target_y = fmaxf(current->y0 + margin_y,
                             fminf(current->y1 - margin_y, next_y));
            transition_x = next_x - target_x;
            transition_y = next_y - target_y;
            transition_length = hypotf(transition_x, transition_y);
            if (transition_length > 0.001f) {
                target_x += transition_x / transition_length;
                target_y += transition_y / transition_length;
            }
        } else {
            target_x = game->level->goal.x;
            target_y = game->level->goal.y;
        }
    }
    dx = target_x - game->marble_position.x;
    dy = target_y - game->marble_position.y;
    distance = sqrtf(dx * dx + dy * dy);
    if (distance < 0.001f) distance = 0.001f;
    desired_x = dx / distance * fminf(7.0f, 2.5f + distance * 1.2f);
    desired_y = dy / distance * fminf(7.0f, 2.5f + distance * 1.2f);
    control_x = desired_x - game->marble_velocity.x * 0.95f;
    control_y = desired_y - game->marble_velocity.y * 0.95f;
    for (size_t i = 0; i < game->level->bumper_count; ++i) {
        const Bumper *bumper = &game->level->bumpers[i];
        float away_x = game->marble_position.x - bumper->x;
        float away_y = game->marble_position.y - bumper->y;
        float away_distance = hypotf(away_x, away_y);
        float influence = game->marble_radius + bumper->radius + 1.3f;
        if (away_distance > 0.001f && away_distance < influence) {
            float avoidance = (influence - away_distance) * 7.0f;
            control_x += away_x / away_distance * avoidance;
            control_y += away_y / away_distance * avoidance;
        }
    }
    for (size_t i = 0; i < game->hazard_count; ++i) {
        const NativeHazardState *hazard = &game->hazards[i];
        const NativeHazardSpec *spec = &game->level->hazards[i];
        bool popup_bumper = hazard->type == HAZARD_POPUP_BUMPER;
        int point_count = !popup_bumper &&
                                  (hazard->phase == HAZARD_WINDUP ||
                                   hazard->phase == HAZARD_AIRBORNE ||
                                   hazard->phase == HAZARD_DISSOLVE ||
                                   hazard->phase == HAZARD_MOVING)
                              ? 2 : 1;
        if (!hazard->active || hazard->surface_index != surface) continue;
        for (int point = 0; point < point_count; ++point) {
            Vec3 avoid = hazard->position;
            if (point != 0) {
                float path_x = hazard->hop_target.x - hazard->position.x;
                float path_y = hazard->hop_target.y - hazard->position.y;
                float path_length_squared = path_x * path_x + path_y * path_y;
                float path_t = 0;
                if (path_length_squared > 0.000001f) {
                    path_t = ((game->marble_position.x - hazard->position.x) *
                                  path_x +
                              (game->marble_position.y - hazard->position.y) *
                                  path_y) /
                             path_length_squared;
                    path_t = fmaxf(0, fminf(1, path_t));
                }
                avoid.x += path_x * path_t;
                avoid.y += path_y * path_t;
            }
            float away_x = game->marble_position.x - avoid.x;
            float away_y = game->marble_position.y - avoid.y;
            float away_distance = hypotf(away_x, away_y);
            float influence = spec->radius + game->marble_radius +
                              (popup_bumper ? 1.3f : 2.4f);
            if (away_distance < influence) {
                float normal_x = 1.0f;
                float normal_y = 0;
                float avoidance = (influence - away_distance) *
                                  (popup_bumper ? 7.0f : 9.0f);
                if (away_distance > 0.001f) {
                    normal_x = away_x / away_distance;
                    normal_y = away_y / away_distance;
                }
                control_x += normal_x * avoidance;
                control_y += normal_y * avoidance;
            }
        }
    }
    horizontal = marble_screen_right(control_x, control_y) /
                 MARBLE_SCREEN_AXIS;
    vertical = marble_screen_down(control_x, control_y) /
               MARBLE_SCREEN_AXIS;
    if (horizontal > 0.35f) input |= INPUT_RIGHT;
    else if (horizontal < -0.35f) input |= INPUT_LEFT;
    if (vertical > 0.35f) input |= INPUT_DOWN;
    else if (vertical < -0.35f) input |= INPUT_UP;
    return input;
}

static int run_headless(const Options *options)
{
    NativeGame game;
    AutoplayState autoplay = {0};
    const NativeLevel *level = selected_level(options);
    unsigned step;
    native_game_init(&game, level);
    native_game_start(&game);
    for (step = 0; step < options->steps; ++step) {
        uint32_t input = options->autoplay ? autoplay_input(&game, &autoplay)
                                           : headless_demo_input(step);
        native_game_update(&game, 1.0f / 120.0f, input);
        if (options->autoplay && game.mode != GAME_PLAYING) {
            ++step;
            break;
        }
    }
    if (arcade_preview_selected(options)) {
        printf("level=preview-%s name=\"%s\" steps=%u mode=%d "
               "position=%.4f,%.4f,%.4f radius=%.4f "
               "time=%.4f countdown=%.4f go=%.4f falls=%u "
               "state_hash=%016llx\n",
               native_arcade_preview_slug(
                   (size_t)options->arcade_preview_index),
               game.level->name, step, game.mode,
               game.marble_position.x, game.marble_position.y,
               game.marble_position.z, game.marble_radius,
               game.time_remaining, game.countdown_time,
               game.race_start_cue_time, game.falls,
               (unsigned long long)native_game_state_hash(&game));
    } else {
        printf("level=%u name=\"%s\" steps=%u mode=%d position=%.4f,%.4f,%.4f "
               "time=%.4f countdown=%.4f go=%.4f falls=%u "
               "state_hash=%016llx\n",
               options->level_index + 1, game.level->name, step, game.mode,
               game.marble_position.x, game.marble_position.y,
               game.marble_position.z, game.time_remaining,
               game.countdown_time, game.race_start_cue_time, game.falls,
               (unsigned long long)native_game_state_hash(&game));
    }
    return 0;
}

static int run_preview(const Options *options)
{
    NativeGame game;
    RenderView view;
    AutoplayState autoplay = {0};
    unsigned step;
    int result = 1;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    native_game_init(&game, selected_level(options));
    native_game_start(&game);
    for (step = 0; step < options->steps; ++step) {
        native_game_update(&game, 1.0f / 120.0f,
                           options->autoplay ? autoplay_input(&game, &autoplay)
                                             : headless_demo_input(step));
    }
    view = native_game_render_view(&game, 1.0f);
    if (!hd_gpu_save_preview_bmp(&view, options->width, options->height,
                                 options->preset, options->preview_path)) {
        fprintf(stderr, "preview capture failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    result = 0;

cleanup:
    hd_gpu_shutdown();
    SDL_Quit();
    return result;
}

static int run_benchmark(const Options *options)
{
    bool ok;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    ok = hd_gpu_run_benchmark(selected_level(options),
                              options->width, options->height,
                              options->preset, options->benchmark_frames);
    if (!ok) {
        fprintf(stderr, "GPU benchmark failed: %s\n", SDL_GetError());
    }
    hd_gpu_shutdown();
    SDL_Quit();
    return ok ? 0 : 1;
}

static void update_key(uint32_t *input, SDL_Keycode key, bool down, bool *running)
{
    uint32_t bit = 0;
    switch (key) {
    case SDLK_ESCAPE:
        if (down) *running = false;
        return;
    case SDLK_UP: case SDLK_W: bit = INPUT_UP; break;
    case SDLK_DOWN: case SDLK_S: bit = INPUT_DOWN; break;
    case SDLK_LEFT: case SDLK_A: bit = INPUT_LEFT; break;
    case SDLK_RIGHT: case SDLK_D: bit = INPUT_RIGHT; break;
    case SDLK_RETURN: case SDLK_SPACE: bit = INPUT_START; break;
    case SDLK_R: bit = INPUT_RESTART; break;
    default: return;
    }
    if (down) *input |= bit;
    else *input &= ~bit;
}

static int level_index_for_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_1: return 0;
    case SDLK_2: return 1;
    case SDLK_3: return 2;
    case SDLK_4: return 3;
    case SDLK_5: return 4;
    case SDLK_6: return 5;
    default: return -1;
    }
}

static float gamepad_axis(Sint16 value)
{
    const float dead_zone = 0.16f;
    float normalized = value >= 0 ? (float)value / 32767.0f
                                  : (float)value / 32768.0f;
    float magnitude = fabsf(normalized);
    if (magnitude <= dead_zone) return 0;
    magnitude = (magnitude - dead_zone) / (1.0f - dead_zone);
    return normalized < 0 ? -magnitude : magnitude;
}

static SDL_Gamepad *open_first_gamepad(void)
{
    SDL_Gamepad *gamepad = NULL;
    SDL_JoystickID *gamepads;
    int count = 0;
    int i;

    gamepads = SDL_GetGamepads(&count);
    for (i = 0; i < count && gamepad == NULL; ++i) {
        gamepad = SDL_OpenGamepad(gamepads[i]);
    }
    SDL_free(gamepads);
    return gamepad;
}

static int16_t trackball_count(float value)
{
    long rounded = lroundf(value);
    if (rounded < INT16_MIN) return INT16_MIN;
    if (rounded > INT16_MAX) return INT16_MAX;
    return (int16_t)rounded;
}

static NativeControls interactive_controls(uint32_t keyboard,
                                           SDL_Gamepad *gamepad,
                                           float mouse_x, float mouse_y,
                                           float raw_mouse_x,
                                           float raw_mouse_y,
                                           bool arcade_physics,
                                           int16_t *trackball_x,
                                           int16_t *trackball_y)
{
    float screen_x = arcade_physics ? 0.0f : mouse_x;
    float screen_y = arcade_physics ? 0.0f : mouse_y;
    uint32_t actions = keyboard & (INPUT_START | INPUT_RESTART);
    NativeControls controls;
    *trackball_x = 0;
    *trackball_y = 0;

    if ((keyboard & INPUT_UP) != 0) {
        screen_y -= 1.0f;
    }
    if ((keyboard & INPUT_DOWN) != 0) {
        screen_y += 1.0f;
    }
    if ((keyboard & INPUT_LEFT) != 0) {
        screen_x -= 1.0f;
    }
    if ((keyboard & INPUT_RIGHT) != 0) {
        screen_x += 1.0f;
    }

    if (gamepad != NULL) {
        screen_x += gamepad_axis(
            SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX));
        screen_y += gamepad_axis(
            SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY));
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) {
            screen_x -= 1;
        }
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) {
            screen_x += 1;
        }
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP)) {
            screen_y -= 1;
        }
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) {
            screen_y += 1;
        }
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START) ||
            SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH)) {
            actions |= INPUT_START;
        }
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_BACK)) {
            actions |= INPUT_RESTART;
        }
    }

    controls = native_controls_from_screen(screen_x, screen_y, actions);
    if (arcade_physics) {
        float world_x = marble_world_x(raw_mouse_x, raw_mouse_y);
        float world_y = marble_world_y(raw_mouse_x, raw_mouse_y);
        *trackball_x = trackball_count(world_x);
        *trackball_y = trackball_count(-world_y);
    }
    return controls;
}

static void rumble_for_events(SDL_Gamepad *gamepad, const NativeGame *game)
{
    float low = 0;
    float high = 0;
    Uint32 duration = 0;
    size_t i;
    if (gamepad == NULL) return;

    for (i = 0; i < game->event_count; ++i) {
        const NativeGameEvent *event = &game->events[i];
        float strength;
        switch (event->type) {
        case GAME_EVENT_IMPACT:
            strength = fminf(1.0f, event->strength / 14.0f);
            low = fmaxf(low, strength * 0.75f);
            high = fmaxf(high, strength);
            duration = duration > 90 ? duration : 90;
            break;
        case GAME_EVENT_BUMPER_HIT:
            strength = fminf(1.0f, event->strength / 10.0f);
            low = fmaxf(low, strength);
            high = fmaxf(high, strength * 0.7f);
            duration = duration > 120 ? duration : 120;
            break;
        case GAME_EVENT_FALL:
            low = fmaxf(low, 0.65f);
            high = fmaxf(high, 0.25f);
            duration = duration > 180 ? duration : 180;
            break;
        case GAME_EVENT_FINISH:
            low = fmaxf(low, 0.40f);
            high = fmaxf(high, 0.55f);
            duration = duration > 220 ? duration : 220;
            break;
        case GAME_EVENT_DIZZY:
            low = fmaxf(low, 0.30f);
            high = fmaxf(high, 0.45f);
            duration = duration > 160 ? duration : 160;
            break;
        case GAME_EVENT_SHATTER:
            low = fmaxf(low, 0.85f);
            high = fmaxf(high, 1.0f);
            duration = duration > 260 ? duration : 260;
            break;
        case GAME_EVENT_HAZARD_PHASE:
            if (event->hazard_phase == HAZARD_CAPTURE) {
                low = fmaxf(low, 0.80f);
                high = fmaxf(high, 0.65f);
                duration = duration > 220 ? duration : 220;
            } else if (event->hazard_phase == HAZARD_AIRBORNE ||
                       event->hazard_phase == HAZARD_MOVING ||
                       event->hazard_phase == HAZARD_DISSOLVE) {
                low = fmaxf(low, 0.15f);
                high = fmaxf(high, 0.28f);
                duration = duration > 55 ? duration : 55;
            }
            break;
        case GAME_EVENT_SURFACE_CHANGE:
        case GAME_EVENT_CHECKPOINT:
            break;
        }
    }
    if (duration != 0) {
        SDL_RumbleGamepad(gamepad, (Uint16)(low * 65535.0f),
                          (Uint16)(high * 65535.0f), duration);
    }
}

static int run_interactive(const Options *options)
{
    SDL_Window *window = NULL;
    SDL_Gamepad *gamepad = NULL;
    NativeAudio *audio = NULL;
    NativeGame game;
    bool running = true;
    uint32_t input = 0;
    size_t selected_level_index = options->level_index;
    float mouse_x = 0;
    float mouse_y = 0;
    float raw_mouse_x = 0;
    float raw_mouse_y = 0;
    uint64_t previous_time;
    double accumulator = 0;
    int result = 1;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    window = SDL_CreateWindow(
        arcade_preview_selected(options)
            ? "ARCADE TERRAIN PREVIEW - NOT EXACT"
            : "Marble Madness: Native HD",
        options->width, options->height,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
            (options->fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    if (window == NULL) {
        fprintf(stderr, "window creation failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    if (!hd_gpu_init_window(window, options->preset)) {
        fprintf(stderr, "GPU initialization failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    fprintf(stderr, "renderer: SDL_GPU direct swapchain (%s)\n",
            hd_gpu_get_swapchain_composition_name());
    gamepad = open_first_gamepad();
    audio = native_audio_create();
    if (audio == NULL) {
        fprintf(stderr, "audio disabled: %s\n", SDL_GetError());
    }
    native_game_init(&game, selected_level(options));
    previous_time = SDL_GetTicksNS();

    while (running) {
        SDL_Event event;
        uint64_t now;
        double elapsed;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
                int selected = level_index_for_key(event.key.key);
                if (!arcade_preview_selected(options) &&
                    event.type == SDL_EVENT_KEY_DOWN && selected >= 0 &&
                    (size_t)selected < native_level_count() &&
                    game.mode != GAME_PLAYING) {
                    selected_level_index = (size_t)selected;
                    native_game_init(
                        &game, native_level_by_index(selected_level_index));
                    input = 0;
                }
                update_key(&input, event.key.key, event.type == SDL_EVENT_KEY_DOWN, &running);
            } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
                if (game.level->arcade_physics_enabled) {
                    raw_mouse_x += event.motion.xrel;
                    raw_mouse_y += event.motion.yrel;
                } else {
                    mouse_x = fmaxf(-1.0f, fminf(1.0f,
                        mouse_x + event.motion.xrel * 0.025f));
                    mouse_y = fmaxf(-1.0f, fminf(1.0f,
                        mouse_y + event.motion.yrel * 0.025f));
                }
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                       event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                uint32_t bit = event.button.button == SDL_BUTTON_LEFT
                                   ? INPUT_START :
                               event.button.button == SDL_BUTTON_RIGHT
                                   ? INPUT_RESTART : 0;
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) input |= bit;
                else input &= ~bit;
            } else if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == NULL) {
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED && gamepad != NULL &&
                       event.gdevice.which == SDL_GetGamepadID(gamepad)) {
                SDL_CloseGamepad(gamepad);
                gamepad = NULL;
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                       !arcade_preview_selected(options) &&
                       gamepad != NULL && game.mode != GAME_PLAYING &&
                       event.gbutton.which == SDL_GetGamepadID(gamepad)) {
                if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT) {
                    selected_level_index =
                        (selected_level_index + native_level_count() - 1) %
                        native_level_count();
                    native_game_init(
                        &game, native_level_by_index(selected_level_index));
                } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
                    selected_level_index =
                        (selected_level_index + 1) % native_level_count();
                    native_game_init(
                        &game, native_level_by_index(selected_level_index));
                }
            }
        }
        now = SDL_GetTicksNS();
        elapsed = (double)(now - previous_time) / 1000000000.0;
        previous_time = now;
        if (elapsed > 0.1) elapsed = 0.1;
        accumulator += elapsed;
        while (accumulator >= 1.0 / 120.0) {
            int16_t trackball_x;
            int16_t trackball_y;
            NativeControls controls = interactive_controls(
                input, gamepad, mouse_x, mouse_y,
                raw_mouse_x, raw_mouse_y,
                game.level->arcade_physics_enabled,
                &trackball_x, &trackball_y);
            raw_mouse_x = 0;
            raw_mouse_y = 0;
            native_game_add_trackball_counts(
                &game, trackball_x, trackball_y);
            bool advance_pressed =
                (controls.actions & INPUT_START) != 0 &&
                (game.previous_input & INPUT_START) == 0;
            if (!arcade_preview_selected(options) &&
                game.mode == GAME_FINISHED && advance_pressed &&
                selected_level_index + 1 < native_level_count()) {
                ++selected_level_index;
                native_game_advance_level(
                    &game, native_level_by_index(selected_level_index));
            }
            native_game_update_controls(&game, 1.0f / 120.0f, controls);
            rumble_for_events(gamepad, &game);
            native_audio_update(audio, &game);
            mouse_x *= expf(-8.0f / 120.0f);
            mouse_y *= expf(-8.0f / 120.0f);
            accumulator -= 1.0 / 120.0;
        }
        {
            RenderView view = native_game_render_view(
                &game, (float)(accumulator / (1.0 / 120.0)));
            if (!arcade_preview_selected(options) &&
                selected_level_index + 1 < native_level_count()) {
                view.has_next_race = true;
                view.next_time_bonus =
                    native_level_by_index(selected_level_index + 1)->time_limit;
            }
            if (!hd_gpu_render_window(window, &view)) {
                fprintf(stderr, "rendering failed: %s\n", SDL_GetError());
                goto cleanup;
            }
        }
    }
    result = 0;

cleanup:
    native_audio_destroy(audio);
    if (gamepad != NULL) SDL_CloseGamepad(gamepad);
    hd_gpu_shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}

int main(int argc, char **argv)
{
    Options options;
    if (!parse_options(argc, argv, &options)) {
        usage(stderr, argv[0]);
        return 2;
    }
    hd_gpu_set_camera_profile(options.camera_profile);
    report_arcade_preview(&options);
    if (options.headless) return run_headless(&options);
    if (options.benchmark) return run_benchmark(&options);
    if (options.preview_path != NULL) return run_preview(&options);
    return run_interactive(&options);
}

