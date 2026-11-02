#include "native_game.h"
#include "native_render.h"
#include "levels.h"

#include <SDL3/SDL.h>

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Options {
    bool headless;
    bool autoplay;
    unsigned level_index;
    unsigned steps;
    int width;
    int height;
    const char *preview_path;
} Options;

static void usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s [OPTIONS]\n\n"
            "A standalone native Marble Madness-inspired rebuild. No ROM required.\n\n"
            "  --headless       run deterministic game logic without a window\n"
            "  --autoplay       use the native course-following test controller\n"
            "  --level N        select race 1-6 (default 1)\n"
            "  --steps N        fixed 120 Hz steps for headless mode (default 1200)\n"
            "  --width N        initial window width (default 1280)\n"
            "  --height N       initial window height (default 720)\n"
            "  --preview FILE   render a deterministic BMP preview and exit\n"
            "  --help           show this help\n",
            program);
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
    *options = (Options){false, false, 0, 1200, 1280, 720, NULL};
    for (i = 1; i < argc; ++i) {
        unsigned parsed;
        if (strcmp(argv[i], "--headless") == 0) {
            options->headless = true;
        } else if (strcmp(argv[i], "--autoplay") == 0) {
            options->autoplay = true;
        } else if (strcmp(argv[i], "--level") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &parsed) || parsed == 0 ||
                parsed > native_level_count()) {
                fprintf(stderr, "invalid level (expected 1-%zu): %s\n",
                        native_level_count(), argv[i]);
                return false;
            }
            options->level_index = parsed - 1;
        } else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->steps)) {
                fprintf(stderr, "invalid step count: %s\n", argv[i]);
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
    return true;
}

static uint32_t headless_demo_input(unsigned step)
{
    if (step < 240) return INPUT_DOWN;
    if (step < 480) return INPUT_RIGHT;
    if (step < 720) return INPUT_DOWN | INPUT_LEFT;
    if (step < 960) return INPUT_LEFT;
    return 0;
}

static uint32_t autoplay_input(const NativeGame *game)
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
    horizontal = control_x - control_y;
    vertical = control_x + control_y;
    if (horizontal > 0.35f) input |= INPUT_RIGHT;
    else if (horizontal < -0.35f) input |= INPUT_LEFT;
    if (vertical > 0.35f) input |= INPUT_DOWN;
    else if (vertical < -0.35f) input |= INPUT_UP;
    return input;
}

static int run_headless(const Options *options)
{
    NativeGame game;
    unsigned step;
    native_game_init(&game, native_level_by_index(options->level_index));
    native_game_start(&game);
    for (step = 0; step < options->steps; ++step) {
        uint32_t input = options->autoplay ? autoplay_input(&game)
                                           : headless_demo_input(step);
        native_game_update(&game, 1.0f / 120.0f, input);
        if (options->autoplay && game.mode != GAME_PLAYING) {
            ++step;
            break;
        }
    }
    printf("level=%u name=\"%s\" steps=%u mode=%d position=%.4f,%.4f,%.4f "
           "time=%.4f falls=%u "
           "state_hash=%016llx\n",
           options->level_index + 1, game.level->name, step, game.mode,
           game.marble_position.x, game.marble_position.y, game.marble_position.z,
           game.time_remaining, game.falls,
           (unsigned long long)native_game_state_hash(&game));
    return 0;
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

static int run_interactive(const Options *options)
{
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    NativeGame game;
    bool running = true;
    uint32_t input = 0;
    uint64_t previous_time;
    double accumulator = 0;
    int result = 1;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    if (!SDL_CreateWindowAndRenderer("Marble Madness: Native HD",
                                     options->width, options->height,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                         (options->preview_path != NULL ? SDL_WINDOW_HIDDEN : 0),
                                     &window, &renderer)) {
        fprintf(stderr, "window creation failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    SDL_SetRenderVSync(renderer, 1);
    native_game_init(&game, native_level_by_index(options->level_index));
    if (options->preview_path != NULL) {
        unsigned step;
        native_game_start(&game);
        for (step = 0; step < options->steps; ++step) {
            native_game_update(&game, 1.0f / 120.0f,
                               options->autoplay ? autoplay_input(&game)
                                                 : headless_demo_input(step));
        }
    }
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
                if (event.type == SDL_EVENT_KEY_DOWN && selected >= 0 &&
                    (size_t)selected < native_level_count() &&
                    game.mode != GAME_PLAYING) {
                    native_game_init(&game, native_level_by_index((size_t)selected));
                    input = 0;
                }
                update_key(&input, event.key.key, event.type == SDL_EVENT_KEY_DOWN, &running);
            }
        }
        now = SDL_GetTicksNS();
        elapsed = (double)(now - previous_time) / 1000000000.0;
        previous_time = now;
        if (elapsed > 0.1) elapsed = 0.1;
        accumulator += elapsed;
        while (accumulator >= 1.0 / 120.0) {
            native_game_update(&game, 1.0f / 120.0f, input);
            accumulator -= 1.0 / 120.0;
        }
        if (!native_render_frame(renderer, &game)) {
            fprintf(stderr, "rendering failed: %s\n", SDL_GetError());
            goto cleanup;
        }
        if (options->preview_path != NULL) {
            SDL_Surface *surface = SDL_RenderReadPixels(renderer, NULL);
            if (surface == NULL || !SDL_SaveBMP(surface, options->preview_path)) {
                fprintf(stderr, "preview capture failed: %s\n", SDL_GetError());
                SDL_DestroySurface(surface);
                goto cleanup;
            }
            SDL_DestroySurface(surface);
            running = false;
        }
    }
    result = 0;

cleanup:
    SDL_DestroyRenderer(renderer);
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
    return options.headless ? run_headless(&options) : run_interactive(&options);
}

