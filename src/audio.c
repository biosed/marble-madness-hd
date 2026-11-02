#include "audio.h"

#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>

#include <math.h>
#include <stdint.h>

enum { AUDIO_MATERIAL_COUNT = 4, AUDIO_VOICE_COUNT = 8 };

struct NativeAudio {
    MIX_Mixer *mixer;
    MIX_Audio *rolling_audio[AUDIO_MATERIAL_COUNT];
    MIX_Audio *impact_audio[AUDIO_MATERIAL_COUNT];
    MIX_Audio *bumper_audio;
    MIX_Audio *checkpoint_audio;
    MIX_Audio *fall_audio;
    MIX_Audio *finish_audio;
    MIX_Track *rolling_track[AUDIO_MATERIAL_COUNT];
    MIX_Track *voices[AUDIO_VOICE_COUNT];
    float rolling_gain[AUDIO_MATERIAL_COUNT];
    float rolling_ratio[AUDIO_MATERIAL_COUNT];
    size_t next_voice;
    bool mixer_initialized;
    bool audio_initialized;
};

static const float pi = 3.14159265358979323846f;

static float clampf(float value, float low, float high)
{
    return fmaxf(low, fminf(high, value));
}

static float random_signed(uint32_t *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return ((float)(*state & UINT32_C(0xffff)) / 32767.5f) - 1.0f;
}

static MIX_Audio *load_samples(NativeAudio *audio, float *samples, size_t count)
{
    const SDL_AudioSpec spec = {SDL_AUDIO_F32, 1, 48000};
    MIX_Audio *result = MIX_LoadRawAudio(audio->mixer, samples,
                                         count * sizeof(*samples), &spec);
    SDL_free(samples);
    return result;
}

static MIX_Audio *make_rolling_audio(NativeAudio *audio,
                                     SurfaceMaterial material)
{
    const size_t count = 24000;
    const float base[AUDIO_MATERIAL_COUNT] = {54, 174, 38, 82};
    const float brightness[AUDIO_MATERIAL_COUNT] = {0.28f, 0.44f, 0.16f, 0.32f};
    float *samples = SDL_malloc(count * sizeof(*samples));
    size_t i;
    if (samples == NULL) return NULL;
    for (i = 0; i < count; ++i) {
        float t = (float)i / 48000.0f;
        float frequency = base[material];
        samples[i] = 0.34f * sinf(2.0f * pi * frequency * t) +
                     brightness[material] * sinf(2.0f * pi * frequency * 2.0f * t) +
                     0.12f * sinf(2.0f * pi * frequency * 5.0f * t);
    }
    return load_samples(audio, samples, count);
}

static MIX_Audio *make_impact_audio(NativeAudio *audio,
                                    SurfaceMaterial material)
{
    const size_t count = 12000;
    const float base[AUDIO_MATERIAL_COUNT] = {210, 510, 105, 280};
    const float noise_mix[AUDIO_MATERIAL_COUNT] = {0.35f, 0.16f, 0.12f, 0.24f};
    uint32_t random = UINT32_C(0x9e3779b9) + (uint32_t)material * 7919u;
    float *samples = SDL_malloc(count * sizeof(*samples));
    size_t i;
    if (samples == NULL) return NULL;
    for (i = 0; i < count; ++i) {
        float t = (float)i / 48000.0f;
        float envelope = expf(-22.0f * t);
        float tone = sinf(2.0f * pi * base[material] * t) +
                     0.35f * sinf(2.0f * pi * base[material] * 2.7f * t);
        samples[i] = envelope * (0.45f * tone +
                                 noise_mix[material] * random_signed(&random));
    }
    return load_samples(audio, samples, count);
}

static MIX_Audio *make_bumper_audio(NativeAudio *audio)
{
    const size_t count = 14400;
    float *samples = SDL_malloc(count * sizeof(*samples));
    float phase = 0;
    size_t i;
    if (samples == NULL) return NULL;
    for (i = 0; i < count; ++i) {
        float t = (float)i / 48000.0f;
        float envelope = expf(-10.0f * t);
        float frequency = 310.0f + 680.0f * t;
        phase += 2.0f * pi * frequency / 48000.0f;
        samples[i] = envelope * (0.52f * sinf(phase) +
                                 0.18f * sinf(phase * 2.03f));
    }
    return load_samples(audio, samples, count);
}

static MIX_Audio *make_chime_audio(NativeAudio *audio, bool finish)
{
    const size_t count = finish ? 36000 : 12000;
    float *samples = SDL_malloc(count * sizeof(*samples));
    size_t i;
    if (samples == NULL) return NULL;
    for (i = 0; i < count; ++i) {
        float t = (float)i / 48000.0f;
        float envelope = expf(-(finish ? 3.8f : 8.0f) * t);
        if (finish) {
            samples[i] = envelope *
                (0.28f * sinf(2.0f * pi * 523.25f * t) +
                 0.24f * sinf(2.0f * pi * 659.25f * t) +
                 0.22f * sinf(2.0f * pi * 783.99f * t));
        } else {
            float frequency = t < 0.11f ? 659.25f : 880.0f;
            samples[i] = envelope * 0.46f * sinf(2.0f * pi * frequency * t);
        }
    }
    return load_samples(audio, samples, count);
}

static MIX_Audio *make_fall_audio(NativeAudio *audio)
{
    const size_t count = 24000;
    float *samples = SDL_malloc(count * sizeof(*samples));
    float phase = 0;
    size_t i;
    if (samples == NULL) return NULL;
    for (i = 0; i < count; ++i) {
        float t = (float)i / 48000.0f;
        float frequency = 260.0f - 360.0f * t;
        float envelope = expf(-3.2f * t);
        phase += 2.0f * pi * fmaxf(70.0f, frequency) / 48000.0f;
        samples[i] = envelope * (0.38f * sinf(phase) +
                                 0.12f * sinf(phase * 0.5f));
    }
    return load_samples(audio, samples, count);
}

static bool create_audio_objects(NativeAudio *audio)
{
    size_t i;
    for (i = 0; i < AUDIO_MATERIAL_COUNT; ++i) {
        audio->rolling_audio[i] = make_rolling_audio(audio, (SurfaceMaterial)i);
        audio->impact_audio[i] = make_impact_audio(audio, (SurfaceMaterial)i);
        if (audio->rolling_audio[i] == NULL || audio->impact_audio[i] == NULL) {
            return false;
        }
    }
    audio->bumper_audio = make_bumper_audio(audio);
    audio->checkpoint_audio = make_chime_audio(audio, false);
    audio->fall_audio = make_fall_audio(audio);
    audio->finish_audio = make_chime_audio(audio, true);
    return audio->bumper_audio != NULL && audio->checkpoint_audio != NULL &&
           audio->fall_audio != NULL && audio->finish_audio != NULL;
}

static bool create_tracks(NativeAudio *audio)
{
    SDL_PropertiesID looping = SDL_CreateProperties();
    size_t i;
    if (looping == 0 ||
        !SDL_SetNumberProperty(looping, MIX_PROP_PLAY_LOOPS_NUMBER, -1)) {
        SDL_DestroyProperties(looping);
        return false;
    }
    for (i = 0; i < AUDIO_MATERIAL_COUNT; ++i) {
        audio->rolling_track[i] = MIX_CreateTrack(audio->mixer);
        if (audio->rolling_track[i] == NULL ||
            !MIX_SetTrackAudio(audio->rolling_track[i], audio->rolling_audio[i]) ||
            !MIX_SetTrackGain(audio->rolling_track[i], 0) ||
            !MIX_PlayTrack(audio->rolling_track[i], looping)) {
            SDL_DestroyProperties(looping);
            return false;
        }
        audio->rolling_ratio[i] = 1.0f;
    }
    SDL_DestroyProperties(looping);
    for (i = 0; i < AUDIO_VOICE_COUNT; ++i) {
        audio->voices[i] = MIX_CreateTrack(audio->mixer);
        if (audio->voices[i] == NULL) return false;
    }
    return true;
}

NativeAudio *native_audio_create(void)
{
    NativeAudio *audio = SDL_calloc(1, sizeof(*audio));
    if (audio == NULL) return NULL;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) goto failure;
    audio->audio_initialized = true;
    if (!MIX_Init()) goto failure;
    audio->mixer_initialized = true;
    audio->mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (audio->mixer == NULL || !create_audio_objects(audio) ||
        !create_tracks(audio)) {
        goto failure;
    }
    return audio;

failure:
    native_audio_destroy(audio);
    return NULL;
}

static void play_event(NativeAudio *audio, const NativeGame *game,
                       const NativeGameEvent *event)
{
    MIX_Audio *sound = NULL;
    MIX_Track *track;
    MIX_StereoGains stereo;
    float gain = 0.35f;
    float pan;

    switch (event->type) {
    case GAME_EVENT_IMPACT:
        sound = audio->impact_audio[event->material];
        gain = clampf(0.15f + event->strength * 0.055f, 0.15f, 0.85f);
        break;
    case GAME_EVENT_BUMPER_HIT:
        sound = audio->bumper_audio;
        gain = clampf(0.25f + event->strength * 0.05f, 0.25f, 0.85f);
        break;
    case GAME_EVENT_CHECKPOINT:
        sound = audio->checkpoint_audio;
        gain = 0.28f;
        break;
    case GAME_EVENT_FALL:
        sound = audio->fall_audio;
        gain = 0.55f;
        break;
    case GAME_EVENT_FINISH:
        sound = audio->finish_audio;
        gain = 0.62f;
        break;
    case GAME_EVENT_SURFACE_CHANGE:
        return;
    }

    track = audio->voices[audio->next_voice++ % AUDIO_VOICE_COUNT];
    pan = clampf(0.5f + ((event->position.x - game->camera_x) -
                        (event->position.y - game->camera_y)) * 0.025f,
                 0.05f, 0.95f);
    stereo.left = sqrtf(1.0f - pan);
    stereo.right = sqrtf(pan);
    MIX_SetTrackAudio(track, sound);
    MIX_SetTrackGain(track, gain);
    MIX_SetTrackFrequencyRatio(track, 1.0f);
    MIX_SetTrackStereo(track, &stereo);
    MIX_PlayTrack(track, 0);
}

void native_audio_update(NativeAudio *audio, const NativeGame *game)
{
    float speed;
    float gain;
    float ratio;
    size_t i;
    if (audio == NULL || game == NULL) return;

    speed = sqrtf(game->marble_velocity.x * game->marble_velocity.x +
                  game->marble_velocity.y * game->marble_velocity.y +
                  game->marble_velocity.z * game->marble_velocity.z);
    gain = game->mode == GAME_PLAYING && game->grounded
               ? clampf(speed * 0.014f, 0, 0.20f) : 0;
    ratio = clampf(0.60f + speed * 0.10f, 0.60f, 2.30f);
    for (i = 0; i < AUDIO_MATERIAL_COUNT; ++i) {
        float target_gain = i == game->level->surfaces[game->current_surface].material
                                ? gain : 0;
        if (fabsf(target_gain - audio->rolling_gain[i]) > 0.002f) {
            MIX_SetTrackGain(audio->rolling_track[i], target_gain);
            audio->rolling_gain[i] = target_gain;
        }
        if (i == game->level->surfaces[game->current_surface].material &&
            fabsf(ratio - audio->rolling_ratio[i]) > 0.01f) {
            MIX_SetTrackFrequencyRatio(audio->rolling_track[i], ratio);
            audio->rolling_ratio[i] = ratio;
        }
    }
    for (i = 0; i < game->event_count; ++i) {
        play_event(audio, game, &game->events[i]);
    }
}

void native_audio_destroy(NativeAudio *audio)
{
    size_t i;
    if (audio == NULL) return;
    if (audio->mixer != NULL) MIX_DestroyMixer(audio->mixer);
    for (i = 0; i < AUDIO_MATERIAL_COUNT; ++i) {
        MIX_DestroyAudio(audio->rolling_audio[i]);
        MIX_DestroyAudio(audio->impact_audio[i]);
    }
    MIX_DestroyAudio(audio->bumper_audio);
    MIX_DestroyAudio(audio->checkpoint_audio);
    MIX_DestroyAudio(audio->fall_audio);
    MIX_DestroyAudio(audio->finish_audio);
    if (audio->mixer_initialized) MIX_Quit();
    if (audio->audio_initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_free(audio);
}
