#ifndef MARBLE_AUDIO_ENGINE_H
#define MARBLE_AUDIO_ENGINE_H

/*
 * Object-based procedural audio engine. It has no SDL or game dependency, so it
 * can be rendered offline and measured in tests.
 *
 * Every sound is an object with a 3D position. Objects are mixed into an
 * internal 7.1.4 bed with a shared multichannel reverb, then folded to the
 * output layout. This is not Dolby Atmos: there is no Dolby encoder or object
 * metadata, and LPCM output carries at most eight channels.
 *
 * Threading: all calls on one AeEngine must be serialized by the caller.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    AE_RATE = 48000,
    AE_BED_CHANNELS = 12,
    AE_MAX_OUTPUT_CHANNELS = 8,
    AE_MAX_BUMPERS = 16,
    AE_MATERIAL_COUNT = 4,
};

/* Bed channel order. The first eight match SDL's 7.1 interleaving. */
enum {
    AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE,
    AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR,
    AE_CH_TFL, AE_CH_TFR, AE_CH_TBL, AE_CH_TBR,
};

typedef enum AeLayout {
    AE_LAYOUT_STEREO,
    AE_LAYOUT_5_1,
    AE_LAYOUT_7_1,
    AE_LAYOUT_BINAURAL, /* Headphone virtualization of the 7.1.4 bed. */
} AeLayout;

/* Listener-relative position in world units. */
typedef struct AeVec3 {
    float right;
    float front;
    float up;
} AeVec3;

typedef enum AeEventType {
    AE_EVENT_IMPACT, /* A landing: 0x46, which stops the fall sound, then 0x5D. */
    AE_EVENT_BUMPER, /* A bar: 0x42. */
    AE_EVENT_CHECKPOINT,
    AE_EVENT_FALL,
    AE_EVENT_FINISH,
    AE_EVENT_COUNTDOWN, /* Strength 0 is a count tick, 1 is the start signal. */
    AE_EVENT_RESPAWN,
    AE_EVENT_DIZZY,
    AE_EVENT_SHATTER,
    AE_EVENT_TIME_UP,
    AE_EVENT_STEELIE_WAKE,
    AE_EVENT_STEELIE_HIT, /* 0x32. */
    AE_EVENT_WALL, /* A terrain wall: 0x34. */
    AE_EVENT_FALL_START, /* 0x45, until AE_EVENT_IMPACT, AE_EVENT_FALL_STOP or AE_EVENT_FALL. */
    AE_EVENT_FALL_STOP, /* 0x46 alone. */
    AE_EVENT_HAZARD_HOP,
    AE_EVENT_HAZARD_CHOMP,
    AE_EVENT_ACID_DISSOLVE,
    AE_EVENT_WARP_TUBE,
} AeEventType;

typedef struct AeEvent {
    AeEventType type;
    AeVec3 position;
    float strength;
    int material;
} AeEvent;

typedef struct AeParams {
    AeVec3 marble;
    AeVec3 velocity;
    AeVec3 goal;
    AeVec3 bumpers[AE_MAX_BUMPERS];
    int bumper_count;
    float speed;
    float angular_speed;
    float time_remaining;
    int material;
    uint32_t tonal_seed; /* Selects the race's score: 0 to 5, Practice to Ultimate. */
    bool grounded;
    bool playing;
    bool falling;
    bool beat; /* Whether the score's rhythm section plays. */
    bool dizzy; /* The marble is stunned; its sound loops until this clears. */
    AeVec3 steelie;
    float steelie_speed;
    bool steelie_active;
    bool steelie_chasing;
    bool steelie_grounded;
} AeParams;

typedef struct AeConfig {
    AeLayout layout;
    uint32_t seed;
    float master_gain;
    float ambience_gain;
    float music_gain;
} AeConfig;

typedef struct AeEngine AeEngine;

AeConfig ae_default_config(AeLayout layout);
int ae_layout_channels(AeLayout layout);

AeEngine *ae_create(const AeConfig *config);
void ae_destroy(AeEngine *engine);

void ae_set_params(AeEngine *engine, const AeParams *params);
void ae_trigger(AeEngine *engine, const AeEvent *event);

/* Writes interleaved float frames in the layout's channel order. */
void ae_render(AeEngine *engine, float *interleaved, size_t frames);

/* Power-normalized bed gains for a direction. Azimuth is radians clockwise from
 * front, elevation runs from -1 (below) to 1 (overhead), spread from 0 to 1. */
void ae_pan_gains(float azimuth, float elevation, float spread,
                  float gains[AE_BED_CHANNELS]);

#endif
