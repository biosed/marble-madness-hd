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
    Vec3 previous_velocity;
    ArcadeSupportState previous_support;
    unsigned previous_falls;
    int wall_cooldown;
    int air_steps;
    bool drop_sounding;
    bool previous_steelie_chasing;
    bool previous_steelie_touching;
    bool audio_initialized;
    const NativeLevel *previous_level;
    NativeHazardPhase previous_hazard_phase[NATIVE_GAME_MAX_HAZARDS];
    bool previous_marble_hidden;
    bool tracking_primed;
    SDL_AtomicInt read_index;
    SDL_AtomicInt write_index;
    SDL_AtomicInt muted;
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

static void drain_messages_to_engine(NativeAudio *audio)
{
    int read = SDL_GetAtomicInt(&audio->read_index);
    int write = SDL_GetAtomicInt(&audio->write_index);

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
}

static void SDLCALL audio_callback(void *userdata, SDL_AudioStream *stream,
                                   int additional_amount, int total_amount)
{
    NativeAudio *audio = userdata;
    const int frame_bytes = audio->channels * (int)sizeof(float);
    const bool muted = SDL_GetAtomicInt(&audio->muted) != 0;
    int frames = additional_amount / frame_bytes;
    (void)total_amount;

    drain_messages_to_engine(audio);

    while (frames > 0) {
        int take = frames < RENDER_CHUNK_FRAMES ? frames : RENDER_CHUNK_FRAMES;
        ae_render(audio->engine, audio->buffer, (size_t)take);
        if (muted) {
            memset(audio->buffer, 0,
                   (size_t)(take * audio->channels) * sizeof(float));
        }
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

static bool game_has_event(const NativeGame *game, NativeGameEventType type)
{
    size_t i;
    for (i = 0; i < game->event_count; ++i) {
        if (game->events[i].type == type) return true;
    }
    return false;
}

/* True where this game state carries the arcade's own support state ($36). */
static bool arcade_support_exact(const NativeGame *game)
{
    return game->level->arcade_physics_enabled && game->level->course != NULL &&
           native_course_arcade_support_available(game->level->course);
}

/* Whether an attempted marble centre is inside one of the course's bar footprints. */
static bool inside_bar(const NativeGame *game, float x, float y)
{
    const NativeCourseAsset *course = game->level->course;
    size_t i;
    if (course == NULL || course->extension == NULL) return false;
    for (i = 0; i < course->extension->wall_collision_box_count; ++i) {
        const NativeCourseWallCollisionBox *box = &course->extension->wall_collision_boxes[i];
        if (x > native_course_q_to_float(box->min_x_q) &&
            x < native_course_q_to_float(box->max_x_q) &&
            y > native_course_q_to_float(box->min_y_q) &&
            y < native_course_q_to_float(box->max_y_q)) {
            return true;
        }
    }
    return false;
}

/*
 * The collision cues, by what the arcade's main program sends them for:
 *
 *  0x34 wall     ROM 0x1B8FA at the end of FUN_1B5C2: the body's velocity was changed
 *                by a terrain reflection, airborne or not, at any speed, with no limit
 *                on how often. Live: 2,347 sends, as often as every 2 frames.
 *  0x42 bar      ROM 0x29FFC and siblings: the same for a bar. Live: p1 f1285..f1321.
 *                Native bars are the course's wall boxes.
 *  0x45 fall     ROM 0x16432, 0x12488, 0x16648: state $36 enters 2, unless tag $58 is
 *                0x12 or 0x20. Live: all 85 player entries in the object runs agree.
 *  0x46, 0x5D    ROM 0x124D4, 0x124E0: state 2 lands. 0x46 only kills 0x45.
 *
 * The arcade also sends 0x45, 0x46 and 0x5D for Steelies; only the player's are hooked.
 * The state hash and physics never see this: it only reads the game.
 */
static void push_contact_cues(NativeAudio *audio, const NativeGame *game)
{
    const AeVec3 at = to_listener(game, game->marble_position, game->marble_position.z);
    /* 4 position units a world unit, 19 fractional bits: see native_game.c. */
    const bool exact = arcade_support_exact(game);
    const bool respawned = game->falls != audio->previous_falls ||
                           game->respawn_cue_time > audio->previous_respawn_cue;
    const Vec3 v0 = audio->previous_velocity;
    const Vec3 v1 = game->marble_velocity;

    if (audio->wall_cooldown > 0) --audio->wall_cooldown;
    if (game->mode == GAME_PLAYING && !respawned && game->shatter_time <= 0 &&
        !game->player_captured && audio->wall_cooldown == 0 &&
        !game_has_event(game, GAME_EVENT_BUMPER_HIT)) {
        const bool arcade = game->level->arcade_physics_enabled;
        /* Well under a crawl's movement in one 120 Hz step, and over float rounding. */
        const float restored_tolerance = 2e-5f;
        const float start_x = (float)((double)game->arcade_body_start_x_q19 / 2097152.0);
        const float start_y = (float)((double)game->arcade_body_start_y_q19 / 2097152.0);
        const unsigned axes = audio_wall_axes(
            v0.x, v0.y, v1.x, v1.y,
            arcade && fabsf(game->marble_position.x - start_x) < restored_tolerance,
            arcade && fabsf(game->marble_position.y - start_y) < restored_tolerance, arcade);
        if (axes != 0) {
            /* Where it was trying to go, one body on, picks the bar from the terrain. */
            const float try_x = game->marble_position.x +
                                ((axes & AUDIO_WALL_X) ? v0.x / 30.0f : 0);
            const float try_y = game->marble_position.y +
                                ((axes & AUDIO_WALL_Y) ? v0.y / 30.0f : 0);
            push_cue(audio, inside_bar(game, try_x, try_y) ? AE_EVENT_BUMPER : AE_EVENT_WALL,
                     1.0f, at);
            audio->wall_cooldown = AUDIO_WALL_RETRIGGER_STEPS;
        }
    }
    audio->previous_velocity = v1;

    if (exact) {
        const ArcadeSupportState support = game->arcade_support_state;
        if (support == ARCADE_SUPPORT_AIRBORNE &&
            audio->previous_support != ARCADE_SUPPORT_AIRBORNE && !respawned &&
            game->arcade_support_surface_tag != 0x12 &&
            game->arcade_support_surface_tag != 0x20) {
            push_cue(audio, AE_EVENT_FALL_START, 1.0f, at);
        } else if (support != ARCADE_SUPPORT_AIRBORNE &&
                   audio->previous_support == ARCADE_SUPPORT_AIRBORNE && !respawned) {
            push_cue(audio, AE_EVENT_IMPACT, 1.0f, at);
        }
        audio->previous_support = support;
    } else {
        /* No support state here: the nearest is a short time off the ground. */
        if (game->mode == GAME_PLAYING && game->countdown_time <= 0 && !game->grounded) {
            if (++audio->air_steps == AUDIO_DROP_STEPS) {
                push_cue(audio, AE_EVENT_FALL_START, 1.0f, at);
                audio->drop_sounding = true;
            }
        } else {
            audio->air_steps = 0;
            if (audio->drop_sounding) push_cue(audio, AE_EVENT_FALL_STOP, 1.0f, at);
            audio->drop_sounding = false;
        }
    }
}

static void push_state_cues(NativeAudio *audio, const NativeGame *game)
{
    const AeVec3 ahead = {0, listener_setback, 2.0f};
    const float count = ceilf(game->countdown_time);
    if (count != ceilf(audio->previous_countdown)) {
        push_cue(audio, AE_EVENT_COUNTDOWN, count <= 0 ? 1.0f : 0.0f, ahead);
    }
    push_contact_cues(audio, game);
    /* A fall brings its own cue, 0x3D; other respawns play 0x3C. */
    if (game->respawn_cue_time > audio->previous_respawn_cue &&
        !game_has_event(game, GAME_EVENT_FALL)) {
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
    /* ROM 0x1BFA2: FUN_1BC88 sends 0x32 for any contact with a Steelie. Live: b1, k1. */
    if (game->steelie_touching_player && !audio->previous_steelie_touching) {
        push_cue(audio, AE_EVENT_STEELIE_HIT, 1.0f,
                 to_listener(game, game->marble_position, game->marble_position.z));
    }
    if (!audio->tracking_primed || game->level != audio->previous_level ||
        (game->mode == GAME_TITLE && audio->previous_mode != GAME_TITLE) ||
        game->falls != audio->previous_falls ||
        game->respawn_cue_time > audio->previous_respawn_cue) {
        size_t hi;
        for (hi = 0; hi < NATIVE_GAME_MAX_HAZARDS; ++hi) {
            audio->previous_hazard_phase[hi] = game->hazards[hi].phase;
        }
        audio->previous_marble_hidden = game->marble_hidden;
        audio->previous_level = game->level;
        audio->tracking_primed = true;
    } else if (game->mode == GAME_PLAYING) {
        size_t hi;
        size_t hcount = game->hazard_count < NATIVE_GAME_MAX_HAZARDS
                            ? game->hazard_count
                            : NATIVE_GAME_MAX_HAZARDS;
        for (hi = 0; hi < hcount; ++hi) {
            const NativeHazardState *hs = &game->hazards[hi];
            if (hs->active && hs->phase != audio->previous_hazard_phase[hi]) {
                AeVec3 hat = to_listener(game, hs->position,
                                         game->marble_position.z);
                if (hs->phase == HAZARD_CAPTURE) {
                    push_cue(audio,
                             hs->type == HAZARD_ACID_OOZE
                                 ? AE_EVENT_ACID_DISSOLVE
                                 : AE_EVENT_HAZARD_CHOMP,
                             1.0f, hat);
                } else if (hs->phase == HAZARD_DISSOLVE) {
                    push_cue(audio, AE_EVENT_ACID_DISSOLVE, 1.0f, hat);
                } else if (hs->phase == HAZARD_AIRBORNE) {
                    push_cue(audio, AE_EVENT_HAZARD_HOP, 1.0f, hat);
                }
            }
            audio->previous_hazard_phase[hi] = hs->phase;
        }
        if (game->marble_hidden != audio->previous_marble_hidden &&
            game->shatter_time <= 0.0f && !game->player_captured) {
            push_cue(audio, AE_EVENT_WARP_TUBE,
                     game->marble_hidden ? 1.0f : 0.25f,
                     to_listener(game, game->marble_position,
                                 game->marble_position.z));
        }
        audio->previous_marble_hidden = game->marble_hidden;
        audio->previous_level = game->level;
    }
    audio->previous_steelie_chasing = game->steelie_active && game->steelie_chasing;
    audio->previous_steelie_touching = game->steelie_touching_player;
    audio->previous_falls = game->falls;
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
    bool steelie_began;

    if (audio == NULL || game == NULL || game->level == NULL) return;
    level = game->level;
    v = game->marble_velocity;

    /* The default output can change while playing, such as when a TV turns on. */
    if (audio->stream != NULL && --audio->steps_until_device_poll <= 0) {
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
    if (level->surface_count > 0 && game->current_surface < level->surface_count) {
        p->material = (int)level->surfaces[game->current_surface].material;
    } else if (level->course != NULL) {
        float dg = hypotf(game->marble_position.x - level->goal.x,
                          game->marble_position.y - level->goal.y);
        uint8_t tag = game->arcade_support_surface_tag;
        if (dg <= fmaxf(0.4f, level->goal_radius * 1.25f)) {
            p->material = SURFACE_GOAL;
        } else if ((tag >= 0x2Du && tag <= 0x31u) ||
                   (tag >= 0x38u && tag <= 0x3Bu)) {
            p->material = SURFACE_ICE;
        } else {
            p->material = SURFACE_STONE;
        }
    } else {
        p->material = SURFACE_STONE;
    }
    p->tonal_seed = race_score_index(level->name);
    p->grounded = game->grounded;
    p->playing = game->mode == GAME_PLAYING;
    p->falling = game->mode == GAME_PLAYING && !game->grounded && v.z < -6.0f;
    /* The beat drops on GO and stops at the finish. */
    p->beat = game->mode == GAME_PLAYING && game->countdown_time <= 0;
    p->dizzy = game->dizzy_time > 0 || game->arcade_stun.active;
    p->steelie_active = game->steelie_active;
    p->steelie_chasing = game->steelie_chasing;
    p->steelie_grounded = game->steelie_grounded;
    if (game->steelie_active) {
        Vec3 sv = game->steelie_velocity;
        p->steelie = to_listener(game, game->steelie_position, marble_z);
        p->steelie_speed = sqrtf(sv.x * sv.x + sv.y * sv.y + sv.z * sv.z);
    }
    if (game->steelie2_active) {
        float d1 = game->steelie_active
                       ? hypotf(game->steelie_position.x - game->marble_position.x,
                                game->steelie_position.y - game->marble_position.y)
                       : 1e9f;
        float d2 = hypotf(game->steelie2_position.x - game->marble_position.x,
                          game->steelie2_position.y - game->marble_position.y);
        if (!game->steelie_active || d2 < d1) {
            p->steelie_active = true;
            p->steelie_grounded = true;
            p->steelie = to_listener(game, game->steelie2_position, marble_z);
            p->steelie_speed = hypotf(
                game->steelie2_position.x - game->previous_steelie2_position.x,
                game->steelie2_position.y - game->previous_steelie2_position.y) * 120.0f;
        }
    }
    push_message(audio, &message);
    /* The contact that starts a steelie touch also raises a bumper event: it is one hit. */
    steelie_began = game->steelie_touching_player && !audio->previous_steelie_touching;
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
            /* On exact races the support state, not impact speed, decides a landing. */
            if (arcade_support_exact(game)) continue;
            out.data.event.type = AE_EVENT_IMPACT;
            break;
        case GAME_EVENT_DIZZY:
            out.data.event.type = AE_EVENT_DIZZY;
            break;
        case GAME_EVENT_SHATTER:
            out.data.event.type = AE_EVENT_SHATTER;
            break;
        case GAME_EVENT_BUMPER_HIT:
            if (steelie_began) continue;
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

NativeAudio *native_audio_create_offline(void)
{
    NativeAudio *audio = SDL_calloc(1, sizeof(*audio));
    AeConfig config;

    if (audio == NULL) return NULL;
    config = ae_default_config(AE_LAYOUT_STEREO);
    audio->device_channels = 2;
    audio->channels = ae_layout_channels(config.layout);
    audio->engine = ae_create(&config);
    if (audio->engine == NULL) {
        SDL_free(audio);
        return NULL;
    }
    return audio;
}

void native_audio_render_offline(NativeAudio *audio, float *stereo_out,
                                 size_t frames)
{
    if (audio == NULL || audio->engine == NULL || stereo_out == NULL ||
        frames == 0) {
        return;
    }
    drain_messages_to_engine(audio);
    ae_render(audio->engine, stereo_out, frames);
}

void native_audio_set_muted(NativeAudio *audio, bool muted)
{
    if (audio == NULL) return;
    SDL_SetAtomicInt(&audio->muted, muted ? 1 : 0);
}

bool native_audio_is_muted(const NativeAudio *audio)
{
    if (audio == NULL) return false;
    return SDL_GetAtomicInt((SDL_AtomicInt *)&audio->muted) != 0;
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
