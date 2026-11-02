#include "nes.h"
#include "hd_renderer.h"

#include <SDL3/SDL.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct InputPulse {
    unsigned frame;
    uint8_t button;
} InputPulse;

typedef struct Options {
    const char *rom_path;
    const char *screenshot_path;
    const char *scene_path;
    const char *hd_asset_directory;
    unsigned frames;
    unsigned start_frame;
    InputPulse pulses[64];
    size_t pulse_count;
    bool headless;
    bool info_only;
} Options;

static bool parse_unsigned(const char *text, unsigned *result);

static void usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s --rom FILE [OPTIONS]\n"
            "\n"
            "Options:\n"
            "  --info              print cartridge information and exit\n"
            "  --headless          run without SDL video\n"
            "  --frames N          stop after N frames (default: 1 headless)\n"
            "  --start-frame N     press Start for two frames at frame N\n"
            "  --press N:BUTTON    press a button for two frames (repeatable)\n"
            "  --screenshot FILE   write the final frame as a PPM image\n"
            "  --dump-scene FILE   write renderer-neutral tiles/sprites as JSON\n"
            "  --hd-assets DIR     render using keyed high-resolution PNG assets\n"
            "  --help              show this help\n",
            program);
}

static bool parse_pulse(const char *text, InputPulse *pulse)
{
    char number[32];
    const char *separator = strchr(text, ':');
    const char *name;
    size_t length;
    if (separator == NULL) {
        return false;
    }
    length = (size_t)(separator - text);
    if (length == 0 || length >= sizeof(number)) {
        return false;
    }
    memcpy(number, text, length);
    number[length] = '\0';
    if (!parse_unsigned(number, &pulse->frame)) {
        return false;
    }
    name = separator + 1;
    if (strcmp(name, "A") == 0) pulse->button = NES_BUTTON_A;
    else if (strcmp(name, "B") == 0) pulse->button = NES_BUTTON_B;
    else if (strcmp(name, "SELECT") == 0) pulse->button = NES_BUTTON_SELECT;
    else if (strcmp(name, "START") == 0) pulse->button = NES_BUTTON_START;
    else if (strcmp(name, "UP") == 0) pulse->button = NES_BUTTON_UP;
    else if (strcmp(name, "DOWN") == 0) pulse->button = NES_BUTTON_DOWN;
    else if (strcmp(name, "LEFT") == 0) pulse->button = NES_BUTTON_LEFT;
    else if (strcmp(name, "RIGHT") == 0) pulse->button = NES_BUTTON_RIGHT;
    else return false;
    return true;
}

static bool parse_unsigned(const char *text, unsigned *result)
{
    char *end;
    unsigned long value;
    errno = 0;
    value = strtoul(text, &end, 10);
    if (errno != 0 || *text == '\0' || *end != '\0' || value > 10000000ul) {
        return false;
    }
    *result = (unsigned)value;
    return true;
}

static bool parse_options(int argc, char **argv, Options *options)
{
    int i;
    memset(options, 0, sizeof(*options));
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--rom") == 0 && i + 1 < argc) {
            options->rom_path = argv[++i];
        } else if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            options->screenshot_path = argv[++i];
        } else if (strcmp(argv[i], "--dump-scene") == 0 && i + 1 < argc) {
            options->scene_path = argv[++i];
        } else if (strcmp(argv[i], "--hd-assets") == 0 && i + 1 < argc) {
            options->hd_asset_directory = argv[++i];
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->frames)) {
                fprintf(stderr, "invalid frame count: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--start-frame") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->start_frame)) {
                fprintf(stderr, "invalid start frame: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--press") == 0 && i + 1 < argc) {
            if (options->pulse_count >= sizeof(options->pulses) / sizeof(options->pulses[0]) ||
                !parse_pulse(argv[++i], &options->pulses[options->pulse_count])) {
                fprintf(stderr, "invalid input pulse: %s\n", argv[i]);
                return false;
            }
            ++options->pulse_count;
        } else if (strcmp(argv[i], "--headless") == 0) {
            options->headless = true;
        } else if (strcmp(argv[i], "--info") == 0) {
            options->info_only = true;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout, argv[0]);
            exit(0);
        } else {
            fprintf(stderr, "unknown or incomplete option: %s\n", argv[i]);
            return false;
        }
    }
    if (options->rom_path == NULL) {
        fputs("--rom FILE is required\n", stderr);
        return false;
    }
    if (options->headless && options->frames == 0) {
        options->frames = 1;
    }
    return true;
}

static uint64_t frame_hash(const uint32_t *pixels)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    size_t i;
    for (i = 0; i < NES_FRAME_PIXELS; ++i) {
        uint32_t value = pixels[i];
        unsigned byte;
        for (byte = 0; byte < 4; ++byte) {
            hash ^= (value >> (byte * 8)) & 0xff;
            hash *= UINT64_C(1099511628211);
        }
    }
    return hash;
}

static bool write_ppm(const char *path, const uint32_t *pixels)
{
    FILE *file = fopen(path, "wb");
    int y;
    if (file == NULL) {
        fprintf(stderr, "cannot create %s: %s\n", path, strerror(errno));
        return false;
    }
    fprintf(file, "P6\n%d %d\n255\n", NES_WIDTH, NES_HEIGHT);
    for (y = 0; y < NES_HEIGHT; ++y) {
        int x;
        for (x = 0; x < NES_WIDTH; ++x) {
            uint32_t color = pixels[y * NES_WIDTH + x];
            uint8_t rgb[3] = {
                (uint8_t)(color >> 16),
                (uint8_t)(color >> 8),
                (uint8_t)color,
            };
            if (fwrite(rgb, 1, sizeof(rgb), file) != sizeof(rgb)) {
                fprintf(stderr, "failed to write %s\n", path);
                fclose(file);
                return false;
            }
        }
    }
    if (fclose(file) != 0) {
        fprintf(stderr, "failed to close %s\n", path);
        return false;
    }
    return true;
}

static bool write_scene_json(const char *path, Nes *nes)
{
    RenderScene *scene = malloc(sizeof(*scene));
    FILE *file;
    size_t i;
    if (scene == NULL) {
        fputs("out of memory while capturing scene\n", stderr);
        return false;
    }
    nes_capture_scene(nes, scene);
    file = fopen(path, "wb");
    if (file == NULL) {
        fprintf(stderr, "cannot create %s: %s\n", path, strerror(errno));
        free(scene);
        return false;
    }
    fprintf(file,
            "{\n  \"schema\": 1,\n  \"frame\": %llu,\n  \"native_size\": [%d, %d],\n"
            "  \"tiles\": [\n",
            (unsigned long long)scene->frame_number,
            scene->native_width, scene->native_height);
    for (i = 0; i < scene->tile_count; ++i) {
        const SceneTile *tile = &scene->tiles[i];
        fprintf(file,
                "    {\"asset\": \"%016llx\", \"xy\": [%d, %d], \"pattern\": %u, "
                "\"palette\": [%u, %u, %u, %u]}%s\n",
                (unsigned long long)tile->asset_key, tile->x, tile->y,
                tile->pattern_index,
                tile->palette.nes_color[0], tile->palette.nes_color[1],
                tile->palette.nes_color[2], tile->palette.nes_color[3],
                i + 1 == scene->tile_count ? "" : ",");
    }
    fputs("  ],\n  \"sprites\": [\n", file);
    for (i = 0; i < scene->sprite_count; ++i) {
        const SceneSprite *sprite = &scene->sprites[i];
        fprintf(file,
                "    {\"asset\": \"%016llx\", \"xy\": [%d, %d], \"size\": [%u, %u], "
                "\"pattern\": %u, \"palette\": [%u, %u, %u, %u], "
                "\"flip\": [%u, %u], \"behind\": %s, \"oam\": %u}%s\n",
                (unsigned long long)sprite->asset_key, sprite->x, sprite->y,
                sprite->width, sprite->height, sprite->pattern_index,
                sprite->palette.nes_color[0], sprite->palette.nes_color[1],
                sprite->palette.nes_color[2], sprite->palette.nes_color[3],
                sprite->flip_x, sprite->flip_y,
                sprite->behind_background ? "true" : "false", sprite->oam_index,
                i + 1 == scene->sprite_count ? "" : ",");
    }
    fputs("  ]\n}\n", file);
    if (fclose(file) != 0) {
        fprintf(stderr, "failed to close %s\n", path);
        free(scene);
        return false;
    }
    free(scene);
    return true;
}

static int run_headless(Nes *nes, const Options *options)
{
    unsigned frame;
    for (frame = 0; frame < options->frames; ++frame) {
        uint8_t buttons = 0;
        size_t pulse;
        if (frame >= options->start_frame && frame < options->start_frame + 2 &&
            options->start_frame != 0) {
            buttons |= NES_BUTTON_START;
        }
        for (pulse = 0; pulse < options->pulse_count; ++pulse) {
            if (frame >= options->pulses[pulse].frame &&
                frame < options->pulses[pulse].frame + 2) {
                buttons |= options->pulses[pulse].button;
            }
        }
        nes_set_controller(nes, 0, buttons);
        if (!nes_run_frame(nes)) {
            fprintf(stderr, "emulation stopped: %s\n", nes_error(nes));
            return 1;
        }
    }
    printf("frames=%u cpu_cycles=%llu frame_hash=%016llx\n",
           options->frames,
           (unsigned long long)nes->cpu.cycles,
           (unsigned long long)frame_hash(nes->framebuffer));
    if (options->screenshot_path != NULL &&
        !write_ppm(options->screenshot_path, nes->framebuffer)) {
        return 1;
    }
    if (options->scene_path != NULL && !write_scene_json(options->scene_path, nes)) {
        return 1;
    }
    return 0;
}

static void set_key(uint8_t *buttons, SDL_Keycode key, bool down, bool *running)
{
    uint8_t mask = 0;
    switch (key) {
    case SDLK_ESCAPE: if (down) { *running = false; } return;
    case SDLK_Z: mask = NES_BUTTON_A; break;
    case SDLK_X: mask = NES_BUTTON_B; break;
    case SDLK_RSHIFT: mask = NES_BUTTON_SELECT; break;
    case SDLK_RETURN: mask = NES_BUTTON_START; break;
    case SDLK_UP: mask = NES_BUTTON_UP; break;
    case SDLK_DOWN: mask = NES_BUTTON_DOWN; break;
    case SDLK_LEFT: mask = NES_BUTTON_LEFT; break;
    case SDLK_RIGHT: mask = NES_BUTTON_RIGHT; break;
    default: return;
    }
    if (down) {
        *buttons |= mask;
    } else {
        *buttons &= (uint8_t)~mask;
    }
}

static int run_interactive(Nes *nes, const Options *options)
{
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    SDL_Texture *texture = NULL;
    HdRenderer hd;
    bool hd_initialized = false;
    uint8_t buttons = 0;
    bool running = true;
    unsigned frames = 0;
    uint64_t next_frame;
    int result = 1;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    if (!SDL_CreateWindowAndRenderer("Marble Madness native/recomp",
                                     1024, 720, SDL_WINDOW_RESIZABLE,
                                     &window, &renderer)) {
        fprintf(stderr, "window creation failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    if (!SDL_SetRenderLogicalPresentation(renderer, NES_WIDTH, NES_HEIGHT,
                                           SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        fprintf(stderr, "logical presentation failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                SDL_TEXTUREACCESS_STREAMING, NES_WIDTH, NES_HEIGHT);
    if (texture == NULL) {
        fprintf(stderr, "texture creation failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    if (options->hd_asset_directory != NULL) {
        if (!hd_renderer_init(&hd, renderer, options->hd_asset_directory)) {
            fprintf(stderr, "HD renderer initialization failed: %s\n", SDL_GetError());
            goto cleanup;
        }
        hd_initialized = true;
    }
    next_frame = SDL_GetTicks();

    while (running && (options->frames == 0 || frames < options->frames)) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
                set_key(&buttons, event.key.key, event.type == SDL_EVENT_KEY_DOWN, &running);
            }
        }
        nes_set_controller(nes, 0, buttons);
        if (!nes_run_frame(nes)) {
            fprintf(stderr, "emulation stopped: %s\n", nes_error(nes));
            goto cleanup;
        }
        ++frames;
        if (hd_initialized) {
            if (!hd_renderer_draw(&hd, nes) || !SDL_RenderPresent(renderer)) {
                fprintf(stderr, "HD rendering failed: %s\n", SDL_GetError());
                goto cleanup;
            }
        } else if (!SDL_UpdateTexture(texture, NULL, nes->framebuffer,
                                      NES_WIDTH * (int)sizeof(uint32_t)) ||
                   !SDL_RenderClear(renderer) ||
                   !SDL_RenderTexture(renderer, texture, NULL, NULL) ||
                   !SDL_RenderPresent(renderer)) {
            fprintf(stderr, "rendering failed: %s\n", SDL_GetError());
            goto cleanup;
        }
        next_frame += nes->pal ? 20 : 17;
        if (SDL_GetTicks() < next_frame) {
            SDL_Delay((uint32_t)(next_frame - SDL_GetTicks()));
        } else if (SDL_GetTicks() - next_frame > 100) {
            next_frame = SDL_GetTicks();
        }
    }
    if (options->screenshot_path != NULL &&
        !write_ppm(options->screenshot_path, nes->framebuffer)) {
        goto cleanup;
    }
    result = 0;

cleanup:
    if (hd_initialized) {
        hd_renderer_destroy(&hd);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}

int main(int argc, char **argv)
{
    Options options;
    Nes *nes;
    int result;

    if (!parse_options(argc, argv, &options)) {
        usage(stderr, argv[0]);
        return 2;
    }
    nes = calloc(1, sizeof(*nes));
    if (nes == NULL) {
        fputs("out of memory\n", stderr);
        return 1;
    }
    if (!nes_load(nes, options.rom_path)) {
        fprintf(stderr, "ROM load failed: %s\n", nes_error(nes));
        free(nes);
        return 1;
    }
    if (options.info_only) {
        printf("ROM: %s\nmapper: %u (AxROM)\nPRG: %zu bytes (%u x 32 KiB banks)\n"
               "CHR: 8192 bytes RAM\ntiming: %s\nreset: $%04x\n",
               options.rom_path, nes->mapper, nes->prg_size, nes->prg_32k_banks,
               nes->pal ? "PAL" : "NTSC", nes->cpu.pc);
        free(nes);
        return 0;
    }
    result = options.headless ? run_headless(nes, &options)
                              : run_interactive(nes, &options);
    free(nes);
    return result;
}
