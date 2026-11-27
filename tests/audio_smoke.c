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
    game.events[0] = (NativeGameEvent){
        .type = GAME_EVENT_IMPACT, .position = game.marble_position,
        .normal = {0, 0, 1}, .strength = 7, .material = SURFACE_STONE,
        .actor_index = NATIVE_GAME_NO_ACTOR,
    };
    game.events[1] = (NativeGameEvent){
        .type = GAME_EVENT_BUMPER_HIT, .position = game.marble_position,
        .normal = {1, 0, 0}, .strength = 6, .material = SURFACE_STONE,
        .actor_index = NATIVE_GAME_NO_ACTOR,
    };
    game.events[2] = (NativeGameEvent){
        .type = GAME_EVENT_CHECKPOINT, .position = game.marble_position,
        .normal = {0, 0, 1}, .material = SURFACE_STONE,
        .actor_index = NATIVE_GAME_NO_ACTOR,
    };
    game.events[3] = (NativeGameEvent){
        .type = GAME_EVENT_FALL, .position = game.marble_position,
        .normal = {0, 0, 1}, .strength = 1, .material = SURFACE_STONE,
        .actor_index = NATIVE_GAME_NO_ACTOR,
    };
    game.events[4] = (NativeGameEvent){
        .type = GAME_EVENT_FINISH, .position = game.marble_position,
        .normal = {0, 0, 1}, .strength = 1, .material = SURFACE_GOAL,
        .actor_index = NATIVE_GAME_NO_ACTOR,
    };
    native_audio_update(audio, &game);
    for (i = 0; i < 4; ++i) {
        game.current_surface = (unsigned)i;
        native_audio_update(audio, &game);
    }
    /* Exercise spatial hazard hop/chomp/acid and warp-tube cue edges. */
    game.countdown_time = 0.0f;
    game.hazard_count = 2;
    game.hazards[0].active = true;
    game.hazards[0].type = HAZARD_MARBLE_MUNCHER;
    game.hazards[0].phase = HAZARD_AIRBORNE;
    game.hazards[0].position = game.marble_position;
    game.hazards[1].active = true;
    game.hazards[1].type = HAZARD_ACID_OOZE;
    game.hazards[1].phase = HAZARD_CAPTURE;
    game.hazards[1].position = game.marble_position;
    game.marble_hidden = true;
    native_audio_update(audio, &game);
    game.hazards[0].phase = HAZARD_CAPTURE;
    game.marble_hidden = false;
    native_audio_update(audio, &game);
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

    native_audio_set_muted(audio, true);
    if (!native_audio_is_muted(audio)) {
        fprintf(stderr, "audio mute enable failed\n");
        return 1;
    }
    native_audio_update(audio, &game);
    SDL_Delay(10);
    native_audio_set_muted(audio, false);
    if (native_audio_is_muted(audio)) {
        fprintf(stderr, "audio mute disable failed\n");
        return 1;
    }

    native_audio_destroy(audio);
    SDL_Quit();
    puts("audio smoke test passed");
    return 0;
}
