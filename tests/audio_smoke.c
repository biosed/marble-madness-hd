#include "audio.h"

#include <SDL3/SDL.h>

#include <stdio.h>

int main(void)
{
    NativeAudio *audio;
    NativeGame game;
    const NativeLevel *level = native_practice_level();
    size_t i;

    if (!SDL_Init(0)) {
        fprintf(stderr, "SDL test initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    audio = native_audio_create();
    if (audio == NULL) {
        fprintf(stderr, "audio initialization failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    native_game_init(&game, level);
    native_game_start(&game);
    game.marble_velocity = (Vec3){5, 2, 0};
    game.event_count = 5;
    game.events[0] = (NativeGameEvent){GAME_EVENT_IMPACT, game.marble_position,
                                      {0, 0, 1}, 7, 0, SURFACE_STONE};
    game.events[1] = (NativeGameEvent){GAME_EVENT_BUMPER_HIT, game.marble_position,
                                      {1, 0, 0}, 6, 0, SURFACE_STONE};
    game.events[2] = (NativeGameEvent){GAME_EVENT_CHECKPOINT, game.marble_position,
                                      {0, 0, 1}, 0, 0, SURFACE_STONE};
    game.events[3] = (NativeGameEvent){GAME_EVENT_FALL, game.marble_position,
                                      {0, 0, 1}, 1, 0, SURFACE_STONE};
    game.events[4] = (NativeGameEvent){GAME_EVENT_FINISH, game.marble_position,
                                      {0, 0, 1}, 1, 0, SURFACE_GOAL};
    native_audio_update(audio, &game);
    for (i = 0; i < 4; ++i) {
        game.current_surface = (unsigned)i;
        native_audio_update(audio, &game);
    }
    SDL_Delay(20);

    /* A TV turning on or off changes the device layout while the game runs. */
    if (native_audio_set_device_channels(audio, 8) != 8 ||
        native_audio_set_device_channels(audio, 6) != 6 ||
        native_audio_set_device_channels(audio, 2) != 2 ||
        native_audio_set_device_channels(audio, 8) != 8) {
        fprintf(stderr, "audio layout change failed: %s\n", SDL_GetError());
        return 1;
    }
    native_audio_update(audio, &game);
    SDL_Delay(20);

    native_audio_destroy(audio);
    SDL_Quit();
    puts("audio smoke test passed");
    return 0;
}
