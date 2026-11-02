#include "audio.h"

#include "audio_engine.h"

#include <SDL3/SDL.h>

#include <math.h>
#include <string.h>

/*
 * Game-to-engine bridge. Messages cross from the game thread to SDL's audio
 * thread over a single-producer, single-consumer ring, so the audio thread never
 * waits on the game and the simulation never reads anything back from audio.
 */

enum {
    MESSAGE_CAPACITY = 512,
    RENDER_CHUNK_FRAMES = 512,
    DEVICE_BUFFER_FRAMES = 256,
};

/* The listener sits behind the screen plane, so the marble reads as front
 * centre and anything below the bottom of the screen moves into the rears. */
static const float listener_setback = 9.0f;

typedef enum MessageType {
    MESSAGE_PARAMS,
    MESSAGE_EVENT,
} MessageType;

typedef struct Message {
    MessageType type;
    union {
        AeParams params;
        AeEvent event;
    } data;
} Message;

struct NativeAudio {
    SDL_AudioStream *stream;
    AeEngine *engine;
    int channels;
    bool audio_initialized;
    SDL_AtomicInt read_index;
    SDL_AtomicInt write_index;
    Message messages[MESSAGE_CAPACITY];
    float buffer[RENDER_CHUNK_FRAMES * AE_MAX_OUTPUT_CHANNELS];
};

static void push_message(NativeAudio *audio, const Message *message)
{
    int write = SDL_GetAtomicInt(&audio->write_index);
    int next = (write + 1) % MESSAGE_CAPACITY;
    /* A full ring means the device has stalled; dropping is the safe choice. */
    if (next == SDL_GetAtomicInt(&audio->read_index)) return;
    audio->messages[write] = *message;
    SDL_SetAtomicInt(&audio->write_index, next);
}

static void SDLCALL audio_callback(void *userdata, SDL_AudioStream *stream,
                                   int additional_amount, int total_amount)
{
    NativeAudio *audio = userdata;
    const int frame_bytes = audio->channels * (int)sizeof(float);
    int read = SDL_GetAtomicInt(&audio->read_index);
    int write = SDL_GetAtomicInt(&audio->write_index);
    int frames = additional_amount / frame_bytes;
    (void)total_amount;

    while (read != write) {
        const Message *message = &audio->messages[read];
        if (message->type == MESSAGE_PARAMS) {
            ae_set_params(audio->engine, &message->data.params);
        } else {
            ae_trigger(audio->engine, &message->data.event);
        }
        read = (read + 1) % MESSAGE_CAPACITY;
    }
    SDL_SetAtomicInt(&audio->read_index, read);

    while (frames > 0) {
        int take = frames < RENDER_CHUNK_FRAMES ? frames : RENDER_CHUNK_FRAMES;
        ae_render(audio->engine, audio->buffer, (size_t)take);
        SDL_PutAudioStreamData(stream, audio->buffer, take * frame_bytes);
        frames -= take;
    }
}

static AeLayout choose_layout(int device_channels)
{
    const char *mode = SDL_getenv("MARBLE_AUDIO_MODE");
    if (mode != NULL) {
        if (SDL_strcmp(mode, "stereo") == 0) return AE_LAYOUT_STEREO;
        if (SDL_strcmp(mode, "5.1") == 0) return AE_LAYOUT_5_1;
        if (SDL_strcmp(mode, "7.1") == 0) return AE_LAYOUT_7_1;
        if (SDL_strcmp(mode, "binaural") == 0) return AE_LAYOUT_BINAURAL;
    }
    if (device_channels >= 8) return AE_LAYOUT_7_1;
    if (device_channels >= 6) return AE_LAYOUT_5_1;
    return AE_LAYOUT_STEREO;
}

NativeAudio *native_audio_create(void)
{
    NativeAudio *audio = SDL_calloc(1, sizeof(*audio));
    SDL_AudioSpec device_spec;
    SDL_AudioSpec spec;
    AeConfig config;
    int device_frames = 0;

    if (audio == NULL) return NULL;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) goto failure;
    audio->audio_initialized = true;

    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "256");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
    if (!SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device_spec,
                                  &device_frames)) {
        device_spec.channels = 2;
    }
    config = ae_default_config(choose_layout(device_spec.channels));
    audio->channels = ae_layout_channels(config.layout);
    audio->engine = ae_create(&config);
    if (audio->engine == NULL) goto failure;

    spec.format = SDL_AUDIO_F32;
    spec.channels = audio->channels;
    spec.freq = AE_RATE;
    audio->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                              audio_callback, audio);
    if (audio->stream == NULL || !SDL_ResumeAudioStreamDevice(audio->stream)) goto failure;
    return audio;

failure:
    native_audio_destroy(audio);
    return NULL;
}

/* Matches the renderer's camera: the eye sits at target + (31, 31, 36.5). */
static AeVec3 to_listener(const NativeGame *game, Vec3 position, float reference_z)
{
    const float axis = 0.70710678f;
    float x = position.x - game->camera_x;
    float y = position.y - game->camera_y;
    AeVec3 result;
    result.right = (y - x) * axis;
    result.front = -(x + y) * axis + listener_setback;
    result.up = position.z - reference_z;
    return result;
}

static AeVec3 direction_to_listener(Vec3 v)
{
    const float axis = 0.70710678f;
    AeVec3 result;
    result.right = (v.y - v.x) * axis;
    result.front = -(v.x + v.y) * axis;
    result.up = v.z;
    return result;
}

static uint32_t hash_name(const char *name)
{
    uint32_t hash = UINT32_C(2166136261);
    while (name != NULL && *name != '\0') {
        hash = (hash ^ (uint8_t)*name++) * UINT32_C(16777619);
    }
    return hash;
}

void native_audio_update(NativeAudio *audio, const NativeGame *game)
{
    const NativeLevel *level;
    const float marble_z = game != NULL ? game->marble_position.z : 0;
    Message message;
    AeParams *p = &message.data.params;
    Vec3 v;
    size_t i;

    if (audio == NULL || game == NULL || game->level == NULL) return;
    level = game->level;
    v = game->marble_velocity;

    memset(&message, 0, sizeof(message));
    message.type = MESSAGE_PARAMS;
    p->marble = to_listener(game, game->marble_position, marble_z);
    p->velocity = direction_to_listener(v);
    p->goal = to_listener(game, level->goal, marble_z);
    p->bumper_count = level->bumper_count < AE_MAX_BUMPERS ? (int)level->bumper_count
                                                           : AE_MAX_BUMPERS;
    for (i = 0; i < (size_t)p->bumper_count; ++i) {
        Vec3 at = {level->bumpers[i].x, level->bumpers[i].y, marble_z};
        p->bumpers[i] = to_listener(game, at, marble_z);
    }
    p->speed = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    {
        Vec3 w = game->marble_angular_velocity;
        p->angular_speed = sqrtf(w.x * w.x + w.y * w.y + w.z * w.z);
    }
    p->time_remaining = game->time_remaining;
    p->material = game->current_surface < level->surface_count
                      ? (int)level->surfaces[game->current_surface].material : 0;
    p->tonal_seed = hash_name(level->name);
    p->grounded = game->grounded;
    p->playing = game->mode == GAME_PLAYING;
    p->falling = game->mode == GAME_PLAYING && !game->grounded && v.z < -6.0f;
    push_message(audio, &message);

    for (i = 0; i < game->event_count; ++i) {
        const NativeGameEvent *event = &game->events[i];
        Message out;
        memset(&out, 0, sizeof(out));
        out.type = MESSAGE_EVENT;
        out.data.event.position = to_listener(game, event->position, marble_z);
        out.data.event.strength = event->strength;
        out.data.event.material = (int)event->material;
        switch (event->type) {
        case GAME_EVENT_IMPACT:
            out.data.event.type = AE_EVENT_IMPACT;
            break;
        case GAME_EVENT_BUMPER_HIT:
            out.data.event.type = AE_EVENT_BUMPER;
            break;
        case GAME_EVENT_CHECKPOINT:
            out.data.event.type = AE_EVENT_CHECKPOINT;
            break;
        case GAME_EVENT_FALL:
            out.data.event.type = AE_EVENT_FALL;
            break;
        case GAME_EVENT_FINISH:
            out.data.event.type = AE_EVENT_FINISH;
            break;
        case GAME_EVENT_SURFACE_CHANGE:
            continue;
        }
        push_message(audio, &out);
    }
}

void native_audio_destroy(NativeAudio *audio)
{
    if (audio == NULL) return;
    /* Destroying the stream stops the callback before the engine goes away. */
    if (audio->stream != NULL) SDL_DestroyAudioStream(audio->stream);
    ae_destroy(audio->engine);
    if (audio->audio_initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_free(audio);
}
