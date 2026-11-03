#include "audio.h"

#include "audio_engine.h"
#include "audio_listener.h"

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
    DEVICE_POLL_STEPS = 120, /* One second of 120 Hz simulation steps. */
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
    int device_channels;
    int steps_until_device_poll;
    float previous_countdown;
    float previous_respawn_cue;
    GameMode previous_mode;
    bool previous_steelie_chasing;
    bool previous_steelie_touching;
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

static int query_device_channels(void)
{
    SDL_AudioSpec spec;
    int frames = 0;
    return SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &frames)
               ? spec.channels : 2;
}

int native_audio_set_device_channels(NativeAudio *audio, int device_channels)
{
    AeConfig config = ae_default_config(choose_layout(device_channels));
    const int channels = ae_layout_channels(config.layout);
    SDL_AudioSpec spec;
    AeEngine *replacement;
    AeEngine *previous;

    audio->device_channels = device_channels;
    if (channels == audio->channels) return channels;
    replacement = ae_create(&config);
    if (replacement == NULL) return audio->channels;

    spec.format = SDL_AUDIO_F32;
    spec.channels = channels;
    spec.freq = AE_RATE;
    /* SDL holds this lock while running the callback, so the swap is atomic. */
    if (!SDL_LockAudioStream(audio->stream)) {
        ae_destroy(replacement);
        return audio->channels;
    }
    if (SDL_SetAudioStreamFormat(audio->stream, &spec, NULL)) {
        previous = audio->engine;
        audio->engine = replacement;
        audio->channels = channels;
    } else {
        previous = replacement;
    }
    SDL_UnlockAudioStream(audio->stream);
    ae_destroy(previous);
    return audio->channels;
}

NativeAudio *native_audio_create(void)
{
    NativeAudio *audio = SDL_calloc(1, sizeof(*audio));
    SDL_AudioSpec spec;
    AeConfig config;

    if (audio == NULL) return NULL;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) goto failure;
    audio->audio_initialized = true;

    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "256");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
    audio->device_channels = query_device_channels();
    audio->steps_until_device_poll = DEVICE_POLL_STEPS;
    config = ae_default_config(choose_layout(audio->device_channels));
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

static AeVec3 to_listener(const NativeGame *game, Vec3 position, float reference_z)
{
    AeVec3 result = audio_listener_direction(position.x - game->camera_x,
                                             position.y - game->camera_y,
                                             position.z - reference_z);
    result.front += listener_setback;
    return result;
}

/* Picks the race's score from its level name; unknown levels use the first. */
static uint32_t race_score_index(const char *name)
{
    static const char *const races[] = {
        "PRACTICE", "BEGINNER", "INTERMEDIATE", "AERIAL", "SILLY", "ULTIMATE",
    };
    size_t i;
    for (i = 0; name != NULL && i < sizeof(races) / sizeof(races[0]); ++i) {
        if (SDL_strncmp(name, races[i], SDL_strlen(races[i])) == 0) return (uint32_t)i;
    }
    return 0;
}

static void push_cue(NativeAudio *audio, AeEventType type, float strength, AeVec3 position);

static void push_state_cues(NativeAudio *audio, const NativeGame *game)
{
    const AeVec3 ahead = {0, listener_setback, 2.0f};
    const float count = ceilf(game->countdown_time);
    if (count != ceilf(audio->previous_countdown)) {
        push_cue(audio, AE_EVENT_COUNTDOWN, count <= 0 ? 1.0f : 0.0f, ahead);
    }
    if (game->respawn_cue_time > audio->previous_respawn_cue) {
        push_cue(audio, AE_EVENT_RESPAWN, 1.0f,
                 to_listener(game, game->marble_position, game->marble_position.z));
    }
    if (game->mode == GAME_TIME_UP && audio->previous_mode != GAME_TIME_UP) {
        push_cue(audio, AE_EVENT_TIME_UP, 1.0f, ahead);
    }
    if (game->steelie_active && game->steelie_chasing && !audio->previous_steelie_chasing) {
        push_cue(audio, AE_EVENT_STEELIE_WAKE, 1.0f,
                 to_listener(game, game->steelie_position, game->marble_position.z));
    }
    if (game->steelie_touching_player && !audio->previous_steelie_touching) {
        Vec3 sv = game->steelie_velocity;
        Vec3 mv = game->marble_velocity;
        float rx = sv.x - mv.x;
        float ry = sv.y - mv.y;
        float rz = sv.z - mv.z;
        push_cue(audio, AE_EVENT_STEELIE_HIT, sqrtf(rx * rx + ry * ry + rz * rz),
                 to_listener(game, game->steelie_position, game->marble_position.z));
    }
    audio->previous_steelie_chasing = game->steelie_active && game->steelie_chasing;
    audio->previous_steelie_touching = game->steelie_touching_player;
    audio->previous_mode = game->mode;
    audio->previous_countdown = game->countdown_time;
    audio->previous_respawn_cue = game->respawn_cue_time;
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

    /* The default output can change while playing, such as when a TV turns on. */
    if (--audio->steps_until_device_poll <= 0) {
        int device_channels = query_device_channels();
        audio->steps_until_device_poll = DEVICE_POLL_STEPS;
        if (device_channels != audio->device_channels) {
            native_audio_set_device_channels(audio, device_channels);
        }
    }

    memset(&message, 0, sizeof(message));
    message.type = MESSAGE_PARAMS;
    p->marble = to_listener(game, game->marble_position, marble_z);
    p->velocity = audio_listener_direction(v.x, v.y, v.z);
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
    p->tonal_seed = race_score_index(level->name);
    p->grounded = game->grounded;
    p->playing = game->mode == GAME_PLAYING;
    p->falling = game->mode == GAME_PLAYING && !game->grounded && v.z < -6.0f;
    /* The beat drops on GO and stops at the finish. */
    p->beat = game->mode == GAME_PLAYING && game->countdown_time <= 0;
    p->dizzy = game->dizzy_time > 0;
    p->steelie_active = game->steelie_active;
    p->steelie_chasing = game->steelie_chasing;
    p->steelie_grounded = game->steelie_grounded;
    if (game->steelie_active) {
        Vec3 sv = game->steelie_velocity;
        p->steelie = to_listener(game, game->steelie_position, marble_z);
        p->steelie_speed = sqrtf(sv.x * sv.x + sv.y * sv.y + sv.z * sv.z);
    }
    push_message(audio, &message);
    push_state_cues(audio, game);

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
        case GAME_EVENT_DIZZY:
            out.data.event.type = AE_EVENT_DIZZY;
            break;
        case GAME_EVENT_SHATTER:
            out.data.event.type = AE_EVENT_SHATTER;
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
        case GAME_EVENT_HAZARD_PHASE:
            continue;
        }
        push_message(audio, &out);
    }
}

static void push_cue(NativeAudio *audio, AeEventType type, float strength, AeVec3 position)
{
    Message message;
    memset(&message, 0, sizeof(message));
    message.type = MESSAGE_EVENT;
    message.data.event.type = type;
    message.data.event.strength = strength;
    message.data.event.position = position;
    push_message(audio, &message);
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
