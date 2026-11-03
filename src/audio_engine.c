#include "audio_engine.h"

#include "audio_arcade_scores.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define AE_PI 3.14159265358979323846f
#define AE_TAU (2.0f * AE_PI)

enum {
    BLOCK = 128,
    MAX_VOICES = 32,
    MAX_MODES = 6,
    MAX_SCHEDULED = 32,
    REVERB_LINES = 8,
    REVERB_MAX_DELAY = 3800,
    REVERB_MAX_ALLPASS = 360,
    LIMITER_LOOKAHEAD = 96,
    AMBIENCE_STREAMS = 5,
    MUSIC_VOICES = 4,
    MUSIC_PARTIALS = 3,
    BINAURAL_SPEAKERS = 11,
    BINAURAL_DELAY = 64,
    SCORE_CHANNELS = 8,
    SCORE_OPERATORS = 4,
    SCORE_SINE_SIZE = 4096,
    SCORE_ECHO_FRAMES = AE_RATE * 3 / 8,
    SHEPARD_PARTIALS = 6,
};

/* Speaker rings in ascending azimuth order (degrees). */
typedef struct RingSpeaker {
    float azimuth;
    int channel;
} RingSpeaker;

static const RingSpeaker ear_ring[] = {
    {-142.5f, AE_CH_BL}, {-100.0f, AE_CH_SL}, {-30.0f, AE_CH_FL}, {0.0f, AE_CH_FC},
    {30.0f, AE_CH_FR}, {100.0f, AE_CH_SR}, {142.5f, AE_CH_BR},
};
static const RingSpeaker top_ring[] = {
    {-135.0f, AE_CH_TBL}, {-45.0f, AE_CH_TFL}, {45.0f, AE_CH_TFR}, {135.0f, AE_CH_TBR},
};

static const int reverb_line_channel[REVERB_LINES] = {
    AE_CH_FL, AE_CH_FR, AE_CH_SL, AE_CH_SR, AE_CH_BL, AE_CH_BR, AE_CH_TFL, AE_CH_TFR,
};
static const int reverb_delays[REVERB_LINES] = {
    1447, 1699, 1951, 2311, 2593, 2903, 3257, 3701,
};
static const int reverb_allpass[REVERB_LINES] = {
    113, 149, 181, 211, 239, 277, 307, 337,
};

typedef struct ModeSpec {
    float frequency;
    float t60;
    float amplitude;
} ModeSpec;

/* Stone, ice, rubber, goal: order follows SurfaceMaterial. */
static const ModeSpec impact_modes[AE_MATERIAL_COUNT][4] = {
    {{420, 0.12f, 1.0f}, {870, 0.08f, 0.7f}, {1530, 0.06f, 0.5f}, {2610, 0.05f, 0.3f}},
    {{1180, 0.35f, 0.8f}, {2240, 0.28f, 0.7f}, {3720, 0.22f, 0.5f}, {5410, 0.16f, 0.3f}},
    {{150, 0.09f, 1.0f}, {310, 0.06f, 0.35f}, {640, 0.04f, 0.12f}, {980, 0.03f, 0.05f}},
    {{690, 0.70f, 0.8f}, {1184, 0.60f, 0.6f}, {2090, 0.50f, 0.45f}, {3310, 0.40f, 0.3f}},
};
static const float impact_reverb[AE_MATERIAL_COUNT] = {0.25f, 0.35f, 0.12f, 0.45f};
static const float impact_sub[AE_MATERIAL_COUNT] = {0.8f, 0.5f, 1.0f, 0.7f};

typedef struct RollingSpec {
    float f1, f1_speed, q1, g1;
    float f2, f2_speed, q2, g2;
    float grit_rate;   /* Grains per second per unit of speed. */
    float grit_gain;
    float grit_frequency;
    float grit_t60;
    float rumble;
} RollingSpec;

static const RollingSpec rolling_specs[AE_MATERIAL_COUNT] = {
    {280, 38, 1.2f, 0.55f, 1400, 160, 0.9f, 0.22f, 14, 0.30f, 2100, 0.012f, 0.80f},
    {500, 12, 1.4f, 0.17f, 3200, 240, 0.7f, 0.30f, 3, 0.16f, 4300, 0.040f, 0.25f},
    {120, 18, 1.0f, 0.60f, 420, 36, 1.0f, 0.10f, 8, 0.25f, 260, 0.018f, 1.00f},
    {600, 55, 2.2f, 0.24f, 2200, 120, 3.0f, 0.13f, 5, 0.22f, 3300, 0.090f, 0.50f},
};

/* One FM voice of the arcade score, one per original sound-chip channel. */
enum { OP_ATTACK, OP_DECAY, OP_SUSTAIN, OP_RELEASE, OP_OFF };

typedef struct ScoreOperator {
    float phase, level_db, amplitude;
    int stage;
} ScoreOperator;

typedef struct ScoreVoice {
    const ArcadePatch *patch;
    ScoreOperator op[SCORE_OPERATORS];
    float feedback[2];
    float off_time;
    float gains[AE_BED_CHANNELS];
    int midi;
    bool keyed;
} ScoreVoice;

typedef struct Svf {
    float ic1, ic2;
    float a1, a2, a3, k;
} Svf;

typedef struct Resonator {
    float b1, b2, y1, y2, input;
} Resonator;

/* A spatial object: a mono signal panned with ramped gains and reverb sends. */
typedef struct Obj {
    float gains[AE_BED_CHANNELS];
    float gains_target[AE_BED_CHANNELS];
    float sends[REVERB_LINES];
    float sends_target[REVERB_LINES];
    float lowpass, lowpass_state;
    bool primed;
} Obj;

typedef struct Voice {
    bool active;
    Resonator modes[MAX_MODES];
    int mode_count;
    int burst_left, burst_total;
    float burst_coef, burst_state, burst_gain;
    float click_gain;
    float gain, reverb;
    Obj obj;
    AeVec3 position;
    float spin;
    float sub_phase, sub_frequency, sub_end_frequency, sub_env, sub_decay;
    float chirp_phase, chirp_frequency, chirp_env, chirp_decay;
    int age, min_age;
    float level;
} Voice;

typedef struct Scheduled {
    int delay;
    float frequency, gain, spin, reverb;
    AeVec3 position;
} Scheduled;

typedef struct Binaural {
    float line[BINAURAL_DELAY];
    int delay[2];
    float coef[2], state[2], gain[2];
} Binaural;

struct AeEngine {
    AeConfig config;
    AeParams params;
    bool has_params;
    uint32_t rng;

    Voice voices[MAX_VOICES];
    Scheduled scheduled[MAX_SCHEDULED];

    float bed[AE_BED_CHANNELS][BLOCK];
    float background[AE_BED_CHANNELS][BLOCK];
    float duck_env, background_gain;
    float reverb_in[REVERB_LINES][BLOCK];
    float mono[BLOCK];

    /* Rolling */
    Svf roll_a[AE_MATERIAL_COUNT], roll_b[AE_MATERIAL_COUNT];
    Resonator roll_grit[AE_MATERIAL_COUNT];
    float material_gain[AE_MATERIAL_COUNT];
    float roll_gain, ripple_phase;
    float charge_phase, grid_phase;
    Svf charge_filter;
    Svf rumble;
    Obj roll_obj;

    /* Air */
    Svf air;
    float air_gain;
    Obj air_obj;

    /* The steelie: a heavy metal roll plus a pulse that quickens as it closes in */
    Svf steelie_low, steelie_ring, steelie_throb;
    float steelie_roll_gain, steelie_menace_gain, steelie_saw, steelie_pulse;
    Obj steelie_obj;

    /* Goal beacon and bumper hums */
    float beacon_phase[2], beacon_lfo, beacon_gain;
    Obj beacon_obj;
    float hum_phase[AE_MAX_BUMPERS], hum_gain;
    Obj hum_obj[AE_MAX_BUMPERS];

    /* Ambience */
    Svf ambience[AMBIENCE_STREAMS];
    float ambience_lfo[AMBIENCE_STREAMS];
    int chime_countdown;

    /* Score */
    float music_phase[MUSIC_VOICES][MUSIC_PARTIALS];
    float music_frequency[MUSIC_VOICES];
    float music_gains[MUSIC_VOICES][AE_BED_CHANNELS];
    float music_lfo;
    float root;
    uint32_t tonal_seed;
    float last_time;

    /* Score: the arcade's themes, driven by the race. */
    const ArcadeSong *song;
    ScoreVoice score_voice[SCORE_CHANNELS];
    ScoreVoice cue_voice[SCORE_CHANNELS];
    const ArcadeSong *cue;
    bool cue_active, cue_loops, song_held;
    float cue_gain;
    double cue_time;
    int cue_next;
    float score_sine[SCORE_SINE_SIZE];
    double song_time;
    float song_trim;
    bool kick_from_pulse;
    int pulse_hits;
    int song_next;
    int top_channel;
    int bass_hits;
    float pulse_last, bass_last;
    float beat_level, intensity, flight, flight_time;
    float kick_phase, kick_frequency, kick_env;
    float snare_env, snare_phase, hat_env, hat_state;
    float sub_phase, sub_env, sub_frequency;
    float shepard_phase[SHEPARD_PARTIALS], shepard_position;
    float score_echo[SCORE_ECHO_FRAMES];
    int score_echo_pos;
    int hat_side;

    /* Reverb */
    float reverb_line[REVERB_LINES][REVERB_MAX_DELAY];
    int reverb_pos[REVERB_LINES];
    float reverb_damp[REVERB_LINES];
    float reverb_feedback[REVERB_LINES];
    float reverb_ap[REVERB_LINES][REVERB_MAX_ALLPASS];
    int reverb_ap_pos[REVERB_LINES];

    /* Output */
    Binaural binaural[BINAURAL_SPEAKERS];
    int binaural_pos;
    float limiter_line[LIMITER_LOOKAHEAD * AE_MAX_OUTPUT_CHANNELS];
    int limiter_pos;
    float limiter_env1, limiter_env2;
    float output[BLOCK * AE_MAX_OUTPUT_CHANNELS];
    int output_available, output_read;
    int channels;
};

static float clamp01(float v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}

static float next_random(AeEngine *e)
{
    uint32_t x = e->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    e->rng = x;
    return (float)(int32_t)x / 2147483648.0f;
}

static void svf_set(Svf *s, float frequency, float q)
{
    float g = tanf(AE_PI * fminf(frequency, 20000.0f) / (float)AE_RATE);
    s->k = 1.0f / q;
    s->a1 = 1.0f / (1.0f + g * (g + s->k));
    s->a2 = g * s->a1;
    s->a3 = g * s->a2;
}

/* Returns the band-pass output and writes the low-pass output when requested. */
static float svf_tick(Svf *s, float input, float *low)
{
    float v3 = input - s->ic2;
    float v1 = s->a1 * s->ic1 + s->a2 * v3;
    float v2 = s->ic2 + s->a2 * s->ic1 + s->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    if (low != NULL) *low = v2;
    return v1;
}

static void resonator_set(Resonator *r, float frequency, float t60, float amplitude)
{
    float w = AE_TAU * fminf(frequency, 20000.0f) / (float)AE_RATE;
    float radius = expf(-6.91f / (t60 * (float)AE_RATE));
    r->b1 = 2.0f * radius * cosf(w);
    r->b2 = -radius * radius;
    r->y1 = 0;
    r->y2 = 0;
    r->input = amplitude * sinf(w);
}

static float resonator_tick(Resonator *r, float x)
{
    float y = x * r->input + r->b1 * r->y1 + r->b2 * r->y2;
    r->y2 = r->y1;
    r->y1 = y;
    return y;
}

static void ring_pan(const RingSpeaker *ring, int count, float azimuth_degrees,
                     float *gains, float weight)
{
    float az = azimuth_degrees;
    int first = count - 1;
    int second = 0;
    float start, end, t;
    int i;
    while (az < -180.0f) az += 360.0f;
    while (az >= 180.0f) az -= 360.0f;
    for (i = 0; i + 1 < count; ++i) {
        if (az >= ring[i].azimuth && az < ring[i + 1].azimuth) {
            first = i;
            second = i + 1;
            break;
        }
    }
    start = ring[first].azimuth;
    end = ring[second].azimuth;
    if (first == count - 1) {
        end += 360.0f;
        if (az < start) az += 360.0f;
    }
    t = clamp01((az - start) / (end - start));
    gains[ring[first].channel] += weight * cosf(t * AE_PI * 0.5f);
    gains[ring[second].channel] += weight * sinf(t * AE_PI * 0.5f);
}

void ae_pan_gains(float azimuth, float elevation, float spread,
                  float gains[AE_BED_CHANNELS])
{
    const float degrees = azimuth * 180.0f / AE_PI;
    float height = clamp01(elevation);
    float ear_weight = cosf(height * AE_PI * 0.5f);
    float top_weight = sinf(height * AE_PI * 0.5f);
    float s = clamp01(spread);
    float focus = sqrtf(1.0f - s);
    float wide = sqrtf(s);
    const int ear_count = (int)(sizeof(ear_ring) / sizeof(ear_ring[0]));
    const int top_count = (int)(sizeof(top_ring) / sizeof(top_ring[0]));
    float power = 0;
    int i;

    memset(gains, 0, sizeof(float) * AE_BED_CHANNELS);
    ring_pan(ear_ring, ear_count, degrees, gains, ear_weight * focus);
    ring_pan(top_ring, top_count, degrees, gains, top_weight * focus);
    for (i = 0; i < ear_count; ++i) {
        gains[ear_ring[i].channel] += ear_weight * wide / sqrtf((float)ear_count);
    }
    for (i = 0; i < top_count; ++i) {
        gains[top_ring[i].channel] += top_weight * wide / sqrtf((float)top_count);
    }
    for (i = 0; i < AE_BED_CHANNELS; ++i) power += gains[i] * gains[i];
    if (power > 0) {
        float scale = 1.0f / sqrtf(power);
        for (i = 0; i < AE_BED_CHANNELS; ++i) gains[i] *= scale;
    }
}

static void obj_target(Obj *obj, AeVec3 p, float gain, float spread, float reverb,
                       float reference)
{
    float horizontal = sqrtf(p.right * p.right + p.front * p.front);
    float distance = sqrtf(horizontal * horizontal + p.up * p.up);
    float azimuth = atan2f(p.right, p.front);
    float elevation = atan2f(p.up, fmaxf(horizontal, 0.001f)) / (AE_PI * 0.5f);
    float attenuation = 1.0f / sqrtf(1.0f + (distance / reference) * (distance / reference));
    float cutoff = 18000.0f / (1.0f + distance / 25.0f);
    float wet = clamp01(reverb * (0.4f + distance / 30.0f));
    float pan[AE_BED_CHANNELS];
    int i;

    /* Sound from below loses air and treble and reads as further away. */
    if (elevation < 0) {
        cutoff *= 1.0f + 0.65f * elevation;
        wet = clamp01(wet * (1.0f - 0.5f * elevation));
    }
    ae_pan_gains(azimuth, elevation, spread, pan);
    for (i = 0; i < AE_BED_CHANNELS; ++i) {
        obj->gains_target[i] = pan[i] * gain * attenuation;
    }
    for (i = 0; i < REVERB_LINES; ++i) {
        float direction = pan[reverb_line_channel[i]];
        if (i < 2) direction += pan[AE_CH_FC] * 0.707f;
        if (i >= 6) direction += pan[i == 6 ? AE_CH_TBL : AE_CH_TBR] * 0.707f;
        obj->sends_target[i] = direction * gain * attenuation * wet;
    }
    obj->lowpass = 1.0f - expf(-AE_TAU * fmaxf(cutoff, 250.0f) / (float)AE_RATE);
    if (!obj->primed) {
        memcpy(obj->gains, obj->gains_target, sizeof(obj->gains));
        memcpy(obj->sends, obj->sends_target, sizeof(obj->sends));
        obj->primed = true;
    }
}

static void obj_mix(AeEngine *e, Obj *obj, float *mono)
{
    const float ramp = 1.0f / (float)BLOCK;
    int i, n;
    float state = obj->lowpass_state;
    for (n = 0; n < BLOCK; ++n) {
        state += obj->lowpass * (mono[n] - state);
        mono[n] = state;
    }
    obj->lowpass_state = state;
    for (i = 0; i < AE_BED_CHANNELS; ++i) {
        float g = obj->gains[i];
        float step = (obj->gains_target[i] - g) * ramp;
        if (fabsf(g) > 1e-6f || fabsf(obj->gains_target[i]) > 1e-6f) {
            float *out = e->bed[i];
            for (n = 0; n < BLOCK; ++n) {
                out[n] += mono[n] * g;
                g += step;
            }
        }
        obj->gains[i] = obj->gains_target[i];
    }
    for (i = 0; i < REVERB_LINES; ++i) {
        float g = obj->sends[i];
        float step = (obj->sends_target[i] - g) * ramp;
        if (fabsf(g) > 1e-6f || fabsf(obj->sends_target[i]) > 1e-6f) {
            float *out = e->reverb_in[i];
            for (n = 0; n < BLOCK; ++n) {
                out[n] += mono[n] * g;
                g += step;
            }
        }
        obj->sends[i] = obj->sends_target[i];
    }
}

static Voice *voice_alloc(AeEngine *e)
{
    Voice *quietest = &e->voices[0];
    int i;
    for (i = 0; i < MAX_VOICES; ++i) {
        Voice *v = &e->voices[i];
        if (!v->active) {
            memset(v, 0, sizeof(*v));
            v->active = true;
            return v;
        }
        if (v->level < quietest->level) quietest = v;
    }
    memset(quietest, 0, sizeof(*quietest));
    quietest->active = true;
    return quietest;
}

static void voice_start(Voice *v, float gain, float reverb, AeVec3 position,
                        int burst, float burst_cutoff, float click)
{
    v->gain = gain;
    v->reverb = reverb;
    v->position = position;
    v->burst_left = burst;
    v->burst_total = burst;
    v->burst_coef = 1.0f - expf(-AE_TAU * burst_cutoff / (float)AE_RATE);
    v->burst_gain = 1.0f / sqrtf((float)burst);
    v->click_gain = click;
    v->min_age = AE_RATE / 8;
    v->level = gain;
}

static void trigger_bell(AeEngine *e, float frequency, float gain, AeVec3 position,
                         float spin, float reverb)
{
    /* A harmonic series with fast upper decay reads as a synth pluck, not a bell. */
    static const float ratios[5] = {1.0f, 2.0f, 3.0f, 4.01f, 5.02f};
    static const float decay[5] = {1.8f, 1.1f, 0.7f, 0.45f, 0.3f};
    static const float amplitude[5] = {1.0f, 0.55f, 0.38f, 0.24f, 0.15f};
    Voice *v = voice_alloc(e);
    int i;
    for (i = 0; i < 5; ++i) {
        resonator_set(&v->modes[i], frequency * ratios[i], decay[i], amplitude[i]);
    }
    v->mode_count = 5;
    v->spin = spin;
    voice_start(v, gain, reverb, position, 24, 6500.0f, 0.05f);
}

static void schedule_bell(AeEngine *e, int delay, float frequency, float gain,
                          AeVec3 position, float spin, float reverb)
{
    int i;
    for (i = 0; i < MAX_SCHEDULED; ++i) {
        Scheduled *s = &e->scheduled[i];
        if (s->delay <= 0) {
            s->delay = delay > 0 ? delay : 1;
            s->frequency = frequency;
            s->gain = gain;
            s->spin = spin;
            s->reverb = reverb;
            s->position = position;
            return;
        }
    }
}

static void trigger_impact(AeEngine *e, const AeEvent *ev)
{
    int material = ev->material < 0 || ev->material >= AE_MATERIAL_COUNT ? 0 : ev->material;
    /* The physics reports impacts up to about 18 and bumper hits up to about 21. */
    float s = clamp01(ev->strength / 14.0f);
    Voice *v;
    int i;
    if (ev->strength < 0.15f) return;
    v = voice_alloc(e);
    for (i = 0; i < 4; ++i) {
        const ModeSpec *m = &impact_modes[material][i];
        float detune = 1.0f + 0.02f * next_random(e);
        float length = 1.0f + 0.1f * next_random(e);
        resonator_set(&v->modes[i], m->frequency * detune, m->t60 * length,
                      m->amplitude * (0.4f + 0.6f * s));
    }
    /* The glass marble's own clack grows with impact force. */
    resonator_set(&v->modes[4], 3100.0f * (1.0f + 0.02f * next_random(e)), 0.035f, 0.5f * s);
    resonator_set(&v->modes[5], 5400.0f * (1.0f + 0.02f * next_random(e)), 0.025f, 0.3f * s);
    v->mode_count = 6;
    if (s > 0.35f) {
        v->sub_frequency = 78.0f;
        v->sub_end_frequency = 42.0f;
        v->sub_env = (s - 0.35f) * impact_sub[material] * 1.4f;
        v->sub_decay = expf(-1.0f / (0.09f * (float)AE_RATE));
    }
    voice_start(v, 0.5f * (0.08f + 0.92f * powf(s, 1.2f)), impact_reverb[material], ev->position,
                12 + (int)((1.0f - s) * 100.0f), 1200.0f + 10000.0f * s, 0.25f);
}

static void trigger_bumper(AeEngine *e, const AeEvent *ev)
{
    static const ModeSpec modes[4] = {
        {520, 0.9f, 1.0f}, {1434, 0.7f, 0.7f}, {2808, 0.45f, 0.5f}, {4230, 0.3f, 0.3f},
    };
    float s = clamp01(ev->strength / 20.0f);
    Voice *v = voice_alloc(e);
    int i;
    for (i = 0; i < 4; ++i) {
        float detune = 1.0f + 0.015f * next_random(e);
        resonator_set(&v->modes[i], modes[i].frequency * detune, modes[i].t60, modes[i].amplitude);
    }
    v->mode_count = 4;
    v->sub_frequency = 92.0f;
    v->sub_end_frequency = 44.0f;
    v->sub_env = 0.55f + 0.55f * s;
    v->sub_decay = expf(-1.0f / (0.16f * (float)AE_RATE));
    v->chirp_frequency = 1900.0f;
    v->chirp_env = 0.42f;
    v->chirp_decay = expf(-1.0f / (0.10f * (float)AE_RATE));
    voice_start(v, 0.55f * (0.45f + 0.55f * s), 0.42f, ev->position, 18, 9000.0f, 0.2f);
}

static void trigger_fall(AeEngine *e, const AeEvent *ev)
{
    Voice *v = voice_alloc(e);
    AeVec3 below = ev->position;
    below.up -= 14.0f;
    resonator_set(&v->modes[0], 120.0f, 1.0f, 1.0f);
    resonator_set(&v->modes[1], 210.0f, 0.8f, 0.6f);
    v->mode_count = 2;
    v->sub_frequency = 60.0f;
    v->sub_end_frequency = 28.0f;
    v->sub_env = 1.0f;
    v->sub_decay = expf(-1.0f / (0.50f * (float)AE_RATE));
    voice_start(v, 0.7f, 0.9f, below, 48, 900.0f, 0.0f);
}

static void start_cue(AeEngine *e, const ArcadeSong *cue, bool loops, float gain)
{
    e->cue = cue;
    e->cue_loops = loops;
    e->cue_gain = gain;
    e->cue_active = true;
    e->cue_time = 0;
    e->cue_next = 0;
}

/* The arcade ends each race's song with its own closing phrase (ROM 0x11A14). */
static void trigger_finish(AeEngine *e)
{
    e->song_held = true;
    start_cue(e, &arcade_finish_cues[e->tonal_seed % 6u], false, 0.30f);
}

/* The arcade's own dizzy sound, looped until the marble recovers. */
static void trigger_dizzy(AeEngine *e)
{
    if (e->song_held) return;
    start_cue(e, &arcade_dizzy_cue, true, 0.20f);
}

/* Glass bursts: a sharp crack, then shards scatter around the room. */
static void trigger_shatter(AeEngine *e, const AeEvent *ev)
{
    static const ModeSpec modes[6] = {
        {1840, 0.09f, 1.0f}, {2970, 0.08f, 0.9f}, {4310, 0.07f, 0.8f},
        {5870, 0.05f, 0.7f}, {7640, 0.04f, 0.6f}, {9820, 0.03f, 0.5f},
    };
    Voice *v = voice_alloc(e);
    int i;
    for (i = 0; i < 6; ++i) {
        resonator_set(&v->modes[i], modes[i].frequency * (1.0f + 0.03f * next_random(e)),
                      modes[i].t60, modes[i].amplitude);
    }
    v->mode_count = 6;
    v->sub_frequency = 72.0f;
    v->sub_end_frequency = 32.0f;
    v->sub_env = 1.0f;
    v->sub_decay = expf(-1.0f / (0.22f * (float)AE_RATE));
    voice_start(v, 0.48f, 0.55f, ev->position, 90, 12000.0f, 0.65f);
    for (i = 0; i < 12; ++i) {
        float angle = next_random(e) * AE_PI;
        float radius = 5.0f + 11.0f * fabsf(next_random(e));
        AeVec3 at = {ev->position.right + sinf(angle) * radius,
                     ev->position.front + cosf(angle) * radius, 2.0f * next_random(e)};
        schedule_bell(e, AE_RATE / 40 + i * (AE_RATE / 26) + (int)(fabsf(next_random(e)) * (float)(AE_RATE / 25)),
                      2200.0f + 4200.0f * fabsf(next_random(e)),
                      0.035f * (1.0f - (float)i / 16.0f), at, 0, 0.45f);
    }
}

/* Time up: the score's own root collapses downward. */
static void trigger_time_up(AeEngine *e, const AeEvent *ev)
{
    static const float steps[4] = {12, 7, 3, 0};
    Voice *v = voice_alloc(e);
    int i;
    resonator_set(&v->modes[0], 140.0f, 0.5f, 0.7f);
    v->mode_count = 1;
    v->sub_frequency = 66.0f;
    v->sub_end_frequency = 30.0f;
    v->sub_env = 0.8f;
    v->sub_decay = expf(-1.0f / (0.55f * (float)AE_RATE));
    voice_start(v, 0.45f, 0.6f, ev->position, 28, 1800.0f, 0.0f);
    for (i = 0; i < 4; ++i) {
        schedule_bell(e, i * (AE_RATE * 19 / 100), e->root * 6.0f * powf(2.0f, steps[i] / 12.0f),
                      0.24f, ev->position, 0, 0.65f);
    }
}

/* The steelie wakes: two dissonant low stabs and a rising whine. */
static void trigger_steelie_wake(AeEngine *e, const AeEvent *ev)
{
    Voice *v = voice_alloc(e);
    resonator_set(&v->modes[0], 92.0f, 0.5f, 1.0f);
    resonator_set(&v->modes[1], 131.0f, 0.42f, 0.8f);
    resonator_set(&v->modes[2], 277.0f, 0.25f, 0.4f);
    v->mode_count = 3;
    v->sub_frequency = 58.0f;
    v->sub_end_frequency = 40.0f;
    v->sub_env = 0.55f;
    v->sub_decay = expf(-1.0f / (0.30f * (float)AE_RATE));
    voice_start(v, 0.42f, 0.40f, ev->position, 40, 2600.0f, 0.1f);
}

/* Steel on glass: a hard, ringing clank. */
static void trigger_steelie_hit(AeEngine *e, const AeEvent *ev)
{
    static const ModeSpec modes[6] = {
        {340, 0.22f, 1.0f}, {873, 0.20f, 0.85f}, {1610, 0.16f, 0.7f},
        {2755, 0.11f, 0.55f}, {4120, 0.07f, 0.4f}, {6230, 0.04f, 0.3f},
    };
    float s = clamp01(ev->strength / 14.0f);
    Voice *v = voice_alloc(e);
    int i;
    for (i = 0; i < 6; ++i) {
        resonator_set(&v->modes[i], modes[i].frequency * (1.0f + 0.015f * next_random(e)),
                      modes[i].t60, modes[i].amplitude);
    }
    v->mode_count = 6;
    v->sub_frequency = 84.0f;
    v->sub_end_frequency = 44.0f;
    v->sub_env = 0.7f;
    v->sub_decay = expf(-1.0f / (0.12f * (float)AE_RATE));
    voice_start(v, 0.30f + 0.25f * s, 0.30f, ev->position, 14, 11000.0f, 0.35f);
}

void ae_trigger(AeEngine *e, const AeEvent *ev)
{
    switch (ev->type) {
    case AE_EVENT_IMPACT:
        trigger_impact(e, ev);
        break;
    case AE_EVENT_BUMPER:
        trigger_bumper(e, ev);
        break;
    case AE_EVENT_CHECKPOINT:
        /* The arcade plays nothing here, and it is the benchmark. */
        break;
    case AE_EVENT_FALL:
        trigger_fall(e, ev);
        break;
    case AE_EVENT_FINISH:
        trigger_finish(e);
        break;
    case AE_EVENT_COUNTDOWN:
        if (ev->strength > 0.5f) {
            trigger_bell(e, e->root * 16.0f, 0.22f, ev->position, 0, 0.55f);
            trigger_bell(e, e->root * 24.0f, 0.14f, ev->position, 0, 0.55f);
        } else {
            trigger_bell(e, e->root * 8.0f, 0.16f, ev->position, 0, 0.40f);
        }
        break;
    case AE_EVENT_RESPAWN:
        trigger_bell(e, e->root * 6.0f, 0.12f, ev->position, 0, 0.50f);
        schedule_bell(e, AE_RATE * 9 / 100, e->root * 9.0f, 0.10f, ev->position, 0, 0.50f);
        break;
    case AE_EVENT_DIZZY:
        trigger_dizzy(e);
        break;
    case AE_EVENT_SHATTER:
        trigger_shatter(e, ev);
        break;
    case AE_EVENT_TIME_UP:
        trigger_time_up(e, ev);
        break;
    case AE_EVENT_STEELIE_WAKE:
        trigger_steelie_wake(e, ev);
        break;
    case AE_EVENT_STEELIE_HIT:
        trigger_steelie_hit(e, ev);
        break;
    }
}

/* Lowest voice wraps the room; each higher voice sits wider and higher. */
static void select_song(AeEngine *e, unsigned index)
{
    /* Counted from the top line down: the themes lead wide of the action in front. */
    static const float azimuth[SCORE_CHANNELS] = {-70, 70, -120, 120, -150, 150, -95, 95};
    /* The songs differ widely in level; this evens the score between races. */
    static const float trim[6] = {1.70f, 1.10f, 1.04f, 1.78f, 1.46f, 0.84f};
    const ArcadeSong *song = &arcade_songs[index % 6u];
    int order[SCORE_CHANNELS];
    int used = 0, counts[128] = {0};
    int i, j, best = 0;
    e->song = song;
    e->song_time = 0;
    e->song_next = 0;
    e->bass_hits = 0;
    e->pulse_last = e->bass_last = -1.0f;
    for (i = 0; i < SCORE_CHANNELS; ++i) {
        ScoreVoice *v = &e->score_voice[i];
        int o;
        v->patch = NULL;
        v->keyed = false;
        for (o = 0; o < SCORE_OPERATORS; ++o) {
            v->op[o].stage = OP_OFF;
            v->op[o].level_db = 96.0f;
            v->op[o].amplitude = 0;
        }
        if (song->mean_pitch[i] > 0) order[used++] = i;
    }
    for (i = 1; i < used; ++i) {
        int c = order[i];
        for (j = i; j > 0 && song->mean_pitch[order[j - 1]] > song->mean_pitch[c]; --j) {
            order[j] = order[j - 1];
        }
        order[j] = c;
    }
    for (i = 0; i < used; ++i) {
        const int rank = used - 1 - i;
        const float height = used > 1 ? 0.45f * (float)i / (float)(used - 1) : 0;
        if (i == 0) {
            ae_pan_gains(AE_PI, 0, 0.8f, e->score_voice[order[i]].gains);
        } else {
            ae_pan_gains(azimuth[rank] * AE_PI / 180.0f, height, 0.0f,
                         e->score_voice[order[i]].gains);
        }
    }
    e->song_trim = trim[index % 6u];
    /* Some songs hold long bass notes; there the busiest voice carries the kick. */
    {
        int bass_notes = 0;
        for (i = 0; i < song->note_count; ++i) {
            if (song->notes[i].channel == song->bass_channel) ++bass_notes;
        }
        e->kick_from_pulse = (float)bass_notes / song->length < 1.5f;
    }
    e->pulse_hits = 0;
    e->top_channel = used > 0 ? order[used - 1] : 0;
    /* Sound effects tune to the song's home note. */
    for (i = 0; i < song->note_count; ++i) {
        if (song->notes[i].channel == song->bass_channel) ++counts[song->notes[i].midi & 127];
    }
    for (i = 0; i < 128; ++i) {
        if (counts[i] > counts[best]) best = i;
    }
    e->root = 440.0f * powf(2.0f, ((float)best - 69.0f) / 12.0f);
    while (e->root >= 82.0f) e->root *= 0.5f;
    while (e->root < 41.0f) e->root *= 2.0f;
    e->sub_frequency = e->root;
}

void ae_set_params(AeEngine *e, const AeParams *params)
{
    if (params->tonal_seed != e->tonal_seed) {
        e->tonal_seed = params->tonal_seed;
        select_song(e, params->tonal_seed);
    }
    /* A quiet tick marks each of the last ten seconds. */
    if (params->playing && params->time_remaining < 10.0f && params->time_remaining > 0 &&
        floorf(params->time_remaining) < floorf(e->last_time)) {
        AeVec3 front = {0, 6, 1};
        trigger_bell(e, e->root * 16.0f, 0.10f, front, 0, 0.20f);
    }
    e->last_time = params->time_remaining;
    e->params = *params;
    e->has_params = true;
}

static void render_voices(AeEngine *e)
{
    const float dt = 1.0f / (float)AE_RATE;
    int vi, n, m;
    for (vi = 0; vi < MAX_VOICES; ++vi) {
        Voice *v = &e->voices[vi];
        float peak = 0;
        AeVec3 p;
        if (!v->active) continue;
        p = v->position;
        if (v->spin != 0) {
            float angle = v->spin * (float)v->age * dt;
            float c = cosf(angle);
            float s = sinf(angle);
            p.right = v->position.right * c - v->position.front * s;
            p.front = v->position.right * s + v->position.front * c;
        }
        obj_target(&v->obj, p, v->gain, 0.04f, v->reverb, 22.0f);
        for (n = 0; n < BLOCK; ++n) {
            float x = 0;
            float y = 0;
            float out;
            if (v->burst_left > 0) {
                v->burst_state += v->burst_coef * (next_random(e) - v->burst_state);
                x = v->burst_state * v->burst_gain * 6.0f;
                --v->burst_left;
            }
            for (m = 0; m < v->mode_count; ++m) {
                y += resonator_tick(&v->modes[m], x);
            }
            out = y + x * v->click_gain;
            if (v->chirp_env > 1e-4f) {
                v->chirp_phase += AE_TAU * v->chirp_frequency * dt;
                if (v->chirp_phase > AE_TAU) v->chirp_phase -= AE_TAU;
                v->chirp_frequency = fmaxf(v->chirp_frequency * 0.99988f, 170.0f);
                out += sinf(v->chirp_phase) * v->chirp_env;
                v->chirp_env *= v->chirp_decay;
            }
            if (v->sub_env > 1e-4f) {
                v->sub_phase += AE_TAU * v->sub_frequency * dt;
                if (v->sub_phase > AE_TAU) v->sub_phase -= AE_TAU;
                v->sub_frequency += (v->sub_end_frequency - v->sub_frequency) * 0.0002f;
                e->bed[AE_CH_LFE][n] += sinf(v->sub_phase) * v->sub_env * 0.5f;
                v->sub_env *= v->sub_decay;
            }
            e->mono[n] = out;
            peak = fmaxf(peak, fabsf(out));
        }
        obj_mix(e, &v->obj, e->mono);
        v->age += BLOCK;
        v->level = peak * v->gain;
        if (v->age >= v->min_age && peak < 2e-4f && v->sub_env <= 1e-4f &&
            v->chirp_env <= 1e-4f) {
            v->active = false;
        }
    }
}

static void render_rolling(AeEngine *e)
{
    const AeParams *p = &e->params;
    const float speed = p->speed;
    const float ramp = 1.0f / (float)BLOCK;
    float target = (p->playing && p->grounded)
                       ? powf(clamp01(speed / 14.0f), 0.8f) * clamp01(speed / 0.25f) : 0;
    float gain_start = e->roll_gain;
    float gain_end;
    float ripple_rate = p->angular_speed / AE_TAU;
    float material_start[AE_MATERIAL_COUNT];
    float material_step[AE_MATERIAL_COUNT];
    float rumble_amount = 0;
    int m, n;

    gain_end = gain_start + (target - gain_start) * (target > gain_start ? 0.10f : 0.07f);
    e->roll_gain = gain_end;
    for (m = 0; m < AE_MATERIAL_COUNT; ++m) {
        float goal = m == p->material ? 1.0f : 0.0f;
        float next = e->material_gain[m] + (goal - e->material_gain[m]) * 0.08f;
        const RollingSpec *r = &rolling_specs[m];
        material_start[m] = e->material_gain[m];
        material_step[m] = (next - e->material_gain[m]) * ramp;
        e->material_gain[m] = next;
        rumble_amount += next * r->rumble;
        svf_set(&e->roll_a[m], r->f1 + r->f1_speed * speed, r->q1);
        svf_set(&e->roll_b[m], r->f2 + r->f2_speed * speed, r->q2);
    }
    svf_set(&e->rumble, 55.0f + 3.0f * speed, 0.8f);
    svf_set(&e->charge_filter, 240.0f + 95.0f * speed, 1.6f);

    for (n = 0; n < BLOCK; ++n) {
        float noise = next_random(e);
        float gain = gain_start + (gain_end - gain_start) * (float)n * ramp;
        float ripple;
        float sum = 0;
        float low = 0;
        float charge;
        bool grid_tick = false;
        /* The floor is one-unit tiles, so one tick per unit of travel. */
        e->grid_phase += speed / (float)AE_RATE;
        if (e->grid_phase >= 1.0f) {
            e->grid_phase -= 1.0f;
            grid_tick = true;
        }
        /* A saw-like hum rises with speed, like an anti-gravity drive. */
        e->charge_phase += (58.0f + 13.0f * speed) / (float)AE_RATE;
        if (e->charge_phase >= 1.0f) e->charge_phase -= 1.0f;
        charge = svf_tick(&e->charge_filter, 2.0f * e->charge_phase - 1.0f, NULL);
        e->ripple_phase += ripple_rate / (float)AE_RATE;
        if (e->ripple_phase > 1.0f) e->ripple_phase -= 1.0f;
        ripple = 1.0f + 0.18f * sinf(AE_TAU * e->ripple_phase);
        for (m = 0; m < AE_MATERIAL_COUNT; ++m) {
            const RollingSpec *r = &rolling_specs[m];
            float mg = material_start[m] + material_step[m] * (float)n;
            float excite = 0;
            if (mg < 0.002f) {
                svf_tick(&e->roll_a[m], 0, NULL);
                svf_tick(&e->roll_b[m], 0, NULL);
                continue;
            }
            /* Surface grains arrive at random, faster as the marble speeds up. */
            if (next_random(e) * 0.5f + 0.5f < r->grit_rate * speed / (float)AE_RATE) {
                excite = (next_random(e) * 0.5f + 1.0f) * r->grit_gain;
            }
            if (grid_tick) excite += 0.55f;
            sum += mg * (r->g1 * svf_tick(&e->roll_a[m], noise, NULL) +
                         r->g2 * svf_tick(&e->roll_b[m], noise, NULL) +
                         resonator_tick(&e->roll_grit[m], excite));
        }
        svf_tick(&e->rumble, noise, &low);
        e->mono[n] = (sum + charge * 0.16f) * gain * ripple;
        e->bed[AE_CH_LFE][n] += low * gain * rumble_amount * 0.35f;
    }
    obj_target(&e->roll_obj, p->marble, 1.0f, 0.04f + 0.25f * clamp01(speed / 20.0f),
               0.10f, 30.0f);
    obj_mix(e, &e->roll_obj, e->mono);
}

static void render_air(AeEngine *e)
{
    const AeParams *p = &e->params;
    const float speed = p->speed;
    float amount = powf(clamp01((speed - 5.0f) / 18.0f), 1.6f) * 0.5f;
    float target = p->playing ? amount : 0;
    float start = e->air_gain;
    float end;
    float norm = fmaxf(speed, 0.001f);
    AeVec3 ahead = {p->velocity.right / norm * 8.0f, p->velocity.front / norm * 8.0f,
                    p->velocity.up / norm * 8.0f};
    int n;
    if (p->playing && p->falling) {
        /* The ground recedes below, so rushing air wraps from overhead. */
        target = fmaxf(target, 0.55f);
        ahead.up = 10.0f;
    }
    end = start + (target - start) * 0.05f;
    e->air_gain = end;
    svf_set(&e->air, 420.0f + 95.0f * speed, 0.8f);
    for (n = 0; n < BLOCK; ++n) {
        float gain = start + (end - start) * (float)n / (float)BLOCK;
        e->mono[n] = svf_tick(&e->air, next_random(e), NULL) * gain;
    }
    obj_target(&e->air_obj, ahead, 1.0f, 0.50f, 0.10f, 40.0f);
    obj_mix(e, &e->air_obj, e->mono);
}

static void render_steelie(AeEngine *e)
{
    const AeParams *p = &e->params;
    const float dt = 1.0f / (float)AE_RATE;
    const float dx = p->steelie.right - p->marble.right;
    const float dy = p->steelie.front - p->marble.front;
    const float dz = p->steelie.up - p->marble.up;
    const float distance = sqrtf(dx * dx + dy * dy + dz * dz);
    const float near = clamp01(1.0f - distance / 24.0f);
    const bool live = p->playing && p->steelie_active;
    const float roll_target = live && p->steelie_grounded
                                  ? 0.55f * powf(clamp01(p->steelie_speed / 10.0f), 0.7f) : 0;
    const float menace_target = live && p->steelie_chasing ? 0.34f * near * sqrtf(near) : 0;
    const float roll_start = e->steelie_roll_gain;
    const float menace_start = e->steelie_menace_gain;
    const float roll_end = roll_start + (roll_target - roll_start) * 0.06f;
    const float menace_end = menace_start + (menace_target - menace_start) * 0.04f;
    /* From a slow stalk to a frantic heartbeat as it closes in. */
    const float pulse_rate = 1.8f + 8.5f * near;
    const float pitch = 41.2f * (1.0f + 0.6f * near);
    float peak = fmaxf(fmaxf(roll_start, roll_end), fmaxf(menace_start, menace_end));
    int n;
    e->steelie_roll_gain = roll_end;
    e->steelie_menace_gain = menace_end;
    if (peak < 1e-4f) {
        e->steelie_obj.primed = false;
        return;
    }
    svf_set(&e->steelie_low, 150.0f + 22.0f * p->steelie_speed, 1.4f);
    svf_set(&e->steelie_ring, 640.0f + 42.0f * p->steelie_speed, 4.0f);
    svf_set(&e->steelie_throb, 170.0f + 480.0f * near, 2.0f);
    for (n = 0; n < BLOCK; ++n) {
        float t = (float)n / (float)BLOCK;
        float noise = next_random(e);
        float roll = 0.8f * svf_tick(&e->steelie_low, noise, NULL) +
                     0.28f * svf_tick(&e->steelie_ring, noise, NULL);
        float pulse, throb, low = 0;
        e->steelie_pulse += pulse_rate * dt;
        if (e->steelie_pulse >= 1.0f) e->steelie_pulse -= 1.0f;
        pulse = 1.0f - e->steelie_pulse;
        pulse = pulse * pulse * pulse;
        e->steelie_saw += pitch * dt;
        if (e->steelie_saw >= 1.0f) e->steelie_saw -= 1.0f;
        svf_tick(&e->steelie_throb, 2.0f * e->steelie_saw - 1.0f, &low);
        throb = low * pulse * (menace_start + (menace_end - menace_start) * t);
        e->mono[n] = roll * (roll_start + (roll_end - roll_start) * t) + throb;
        e->bed[AE_CH_LFE][n] += throb * 0.45f;
    }
    obj_target(&e->steelie_obj, p->steelie, 1.0f, 0.05f, 0.18f, 26.0f);
    obj_mix(e, &e->steelie_obj, e->mono);
}

static void render_world_objects(AeEngine *e)
{
    const AeParams *p = &e->params;
    const float dt = 1.0f / (float)AE_RATE;
    float beacon_target = p->playing ? 0.028f : 0;
    float hum_target = p->playing ? 0.07f : 0;
    float beacon_step = (beacon_target - e->beacon_gain) * 0.02f;
    float hum_start = e->hum_gain;
    float hum_end = hum_start + (hum_target - hum_start) * 0.02f;
    float f1 = e->root * 4.0f;
    int i, n;

    e->beacon_gain += beacon_step;
    if (e->beacon_gain > 1e-4f) {
        for (n = 0; n < BLOCK; ++n) {
            float lfo;
            e->beacon_lfo += 0.4f * dt;
            if (e->beacon_lfo > 1.0f) e->beacon_lfo -= 1.0f;
            e->beacon_phase[0] += AE_TAU * f1 * dt;
            e->beacon_phase[1] += AE_TAU * f1 * 1.5f * dt;
            if (e->beacon_phase[0] > AE_TAU) e->beacon_phase[0] -= AE_TAU;
            if (e->beacon_phase[1] > AE_TAU) e->beacon_phase[1] -= AE_TAU;
            lfo = 0.5f + 0.5f * sinf(AE_TAU * e->beacon_lfo);
            e->mono[n] = (sinf(e->beacon_phase[0]) + 0.5f * sinf(e->beacon_phase[1])) *
                         lfo * e->beacon_gain;
        }
        obj_target(&e->beacon_obj, p->goal, 1.0f, 0.10f, 0.55f, 26.0f);
        obj_mix(e, &e->beacon_obj, e->mono);
    }

    e->hum_gain = hum_end;
    if (hum_end > 1e-4f) {
        int count = p->bumper_count > AE_MAX_BUMPERS ? AE_MAX_BUMPERS : p->bumper_count;
        for (i = 0; i < count; ++i) {
            AeVec3 at = p->bumpers[i];
            float distance = sqrtf(at.right * at.right + at.front * at.front + at.up * at.up);
            float near = 1.0f / (1.0f + distance * distance * 0.02f);
            float frequency = e->root * (4.0f + (float)(i % 5) * 0.5f);
            float sum;
            if (near < 0.02f) {
                e->hum_obj[i].primed = false;
                continue;
            }
            for (n = 0; n < BLOCK; ++n) {
                e->hum_phase[i] += AE_TAU * frequency * dt;
                if (e->hum_phase[i] > AE_TAU) e->hum_phase[i] -= AE_TAU;
                sum = sinf(e->hum_phase[i]) + 0.3f * sinf(3.0f * e->hum_phase[i]);
                e->mono[n] = sum * hum_end * near;
            }
            obj_target(&e->hum_obj[i], at, 1.0f, 0.08f, 0.25f, 30.0f);
            obj_mix(e, &e->hum_obj[i], e->mono);
        }
    }
}

static void render_ambience(AeEngine *e)
{
    static const float frequency[AMBIENCE_STREAMS] = {58, 87, 131, 1250, 3100};
    static const float rate[AMBIENCE_STREAMS] = {0.031f, 0.047f, 0.023f, 0.067f, 0.041f};
    static const int pair[AMBIENCE_STREAMS][2] = {
        {AE_CH_SL, AE_CH_BL}, {AE_CH_SR, AE_CH_BR}, {AE_CH_BL, AE_CH_BR},
        {AE_CH_TFL, AE_CH_TFR}, {AE_CH_TBL, AE_CH_TBR},
    };
    const float gain = e->config.ambience_gain;
    int i, n;
    if (gain <= 0) return;
    for (i = 0; i < AMBIENCE_STREAMS; ++i) {
        float *a = e->background[pair[i][0]];
        float *b = e->background[pair[i][1]];
        float level;
        e->ambience_lfo[i] += rate[i] * (float)BLOCK / (float)AE_RATE;
        if (e->ambience_lfo[i] > 1.0f) e->ambience_lfo[i] -= 1.0f;
        level = gain * (0.55f + 0.45f * sinf(AE_TAU * e->ambience_lfo[i]));
        svf_set(&e->ambience[i], frequency[i] * (1.0f + 0.22f * sinf(AE_TAU * e->ambience_lfo[i] * 3.0f)), 2.2f);
        for (n = 0; n < BLOCK; ++n) {
            float s = svf_tick(&e->ambience[i], next_random(e), NULL) * level;
            a[n] += s;
            b[n] += s * 0.7f;
        }
    }
    e->chime_countdown -= BLOCK;
    if (e->chime_countdown <= 0) {
        static const float ratio[4] = {1.0f, 1.5f, 2.0f, 3.0f};
        float angle = next_random(e) * AE_PI;
        float radius = 24.0f + 14.0f * fabsf(next_random(e));
        AeVec3 at = {sinf(angle) * radius, cosf(angle) * radius, 3.0f + 16.0f * fabsf(next_random(e))};
        int pick = (int)(fabsf(next_random(e)) * 3.999f);
        trigger_bell(e, e->root * 16.0f * ratio[pick], 1.1f * gain, at, 0, 0.95f);
        e->chime_countdown = AE_RATE * 6 + (int)(fabsf(next_random(e)) * (float)(AE_RATE * 8));
    }
}

static void render_music(AeEngine *e)
{
    const float gain = e->config.music_gain;
    const float dt = 1.0f / (float)AE_RATE;
    static const float partial_gain[MUSIC_PARTIALS] = {0.60f, 0.25f, 0.10f};
    /* A plain fifth under the real bass line stays out of the themes' way. */
    static const float drone[MUSIC_VOICES] = {0, 7, 12, 19};
    float target[MUSIC_VOICES];
    int v, h, n;
    if (gain <= 0) return;
    for (v = 0; v < MUSIC_VOICES; ++v) {
        target[v] = e->sub_frequency * 2.0f * powf(2.0f, drone[v] / 12.0f);
        e->music_frequency[v] += (target[v] - e->music_frequency[v]) * 0.002f;
    }
    e->music_lfo += 0.05f * (float)BLOCK * dt;
    if (e->music_lfo > 1.0f) e->music_lfo -= 1.0f;
    for (v = 0; v < MUSIC_VOICES; ++v) {
        float level = gain * (0.7f + 0.3f * sinf(AE_TAU * (e->music_lfo + (float)v * 0.25f)));
        int ch;
        for (n = 0; n < BLOCK; ++n) {
            float s = 0;
            for (h = 0; h < MUSIC_PARTIALS; ++h) {
                e->music_phase[v][h] += AE_TAU * e->music_frequency[v] * (float)(h + 1) * dt;
                if (e->music_phase[v][h] > AE_TAU) e->music_phase[v][h] -= AE_TAU;
                s += sinf(e->music_phase[v][h]) * partial_gain[h];
            }
            e->mono[n] = s * level;
        }
        for (ch = 0; ch < AE_BED_CHANNELS; ++ch) {
            float g = e->music_gains[v][ch];
            if (g != 0) {
                for (n = 0; n < BLOCK; ++n) e->background[ch][n] += e->mono[n] * g;
            }
        }
        for (n = 0; n < BLOCK; ++n) {
            e->reverb_in[2 + v][n] += e->mono[n] * 0.15f;
        }
    }
}

/* Same shape as the sound chip's envelopes: rate maps to the time to fall 96 dB. */
static float score_rate_seconds(int rate)
{
    if (rate > 63) rate = 63;
    return 122.0f / powf(2.0f, (float)rate / 4.0f);
}

static void score_envelope(ScoreVoice *v, int o, int midi, float dt)
{
    const ArcadePatch *p = v->patch;
    ScoreOperator *op = &v->op[o];
    const int key_rate = ((midi - 13) / 3 & 31) >> (3 - (p->ks_ar[o] >> 6));
    const int sustain = p->d1l_rr[o] >> 4;
    const float sustain_db = sustain == 15 ? 93.0f : (float)sustain * 3.0f;
    int rate;
    switch (op->stage) {
    case OP_ATTACK:
        rate = (p->ks_ar[o] & 31) ? 2 * (p->ks_ar[o] & 31) + key_rate : 0;
        if (rate >= 62) {
            op->level_db = 0;
            op->stage = OP_DECAY;
        } else if (rate > 0) {
            op->level_db -= (op->level_db + 6.0f) * dt * 54.0f / score_rate_seconds(rate);
            if (op->level_db <= 0.05f) {
                op->level_db = 0;
                op->stage = OP_DECAY;
            }
        }
        break;
    case OP_DECAY:
        rate = (p->d1r[o] & 31) ? 2 * (p->d1r[o] & 31) + key_rate : 0;
        if (rate > 0) op->level_db += 96.0f * dt / score_rate_seconds(rate);
        if (op->level_db >= sustain_db) {
            op->level_db = sustain_db;
            op->stage = OP_SUSTAIN;
        }
        break;
    case OP_SUSTAIN:
        rate = (p->dt2_d2r[o] & 31) ? 2 * (p->dt2_d2r[o] & 31) + key_rate : 0;
        if (rate > 0) op->level_db += 96.0f * dt / score_rate_seconds(rate);
        if (op->level_db >= 96.0f) op->stage = OP_OFF;
        break;
    case OP_RELEASE:
        op->level_db += 96.0f * dt /
                        score_rate_seconds(4 * (p->d1l_rr[o] & 15) + 2 + key_rate);
        if (op->level_db >= 96.0f) op->stage = OP_OFF;
        break;
    default:
        break;
    }
}

static inline float score_operator(const AeEngine *e, ScoreOperator *op, float increment,
                                   float gain, float modulation)
{
    float out;
    op->phase += increment;
    op->phase -= floorf(op->phase);
    out = e->score_sine[(int)((op->phase + modulation + 64.0f) * (float)SCORE_SINE_SIZE) &
                        (SCORE_SINE_SIZE - 1)];
    return out * gain;
}

/* Renders one voice into e->mono, using its real algorithm and operator settings. */
static bool render_score_voice(AeEngine *e, ScoreVoice *v, float lift)
{
    static const float dt2[4] = {1.0f, 1.41f, 1.57f, 1.73f};
    const ArcadePatch *p = v->patch;
    const float block_dt = (float)BLOCK / (float)AE_RATE;
    const float pitch = 440.0f * powf(2.0f, ((float)v->midi + lift - 69.0f) / 12.0f);
    const int connection = p->connection & 7;
    const int feedback = (p->connection >> 3) & 7;
    const float feedback_scale = feedback ? 8.0f * powf(2.0f, (float)feedback - 10.0f) : 0;
    const float depth = 4.0f; /* Operator output to phase, in cycles, as on the chip. */
    float increment[SCORE_OPERATORS], step[SCORE_OPERATORS], amp[SCORE_OPERATORS];
    bool alive = false;
    int o, n;
    for (o = 0; o < SCORE_OPERATORS; ++o) {
        const int mul = p->dt_mul[o] & 15;
        float attenuation, target = 0;
        score_envelope(v, o, v->midi, block_dt);
        if (v->op[o].stage != OP_OFF) {
            alive = true;
            attenuation = v->op[o].level_db + (float)(p->tl[o] & 127) * 0.75f;
            if (attenuation < 96.0f) target = powf(10.0f, -attenuation / 20.0f);
        }
        increment[o] = pitch * (mul ? (float)mul : 0.5f) * dt2[p->dt2_d2r[o] >> 6] / (float)AE_RATE;
        amp[o] = v->op[o].amplitude;
        step[o] = (target - amp[o]) / (float)BLOCK;
        v->op[o].amplitude = target;
    }
    if (!alive) {
        memset(e->mono, 0, sizeof(e->mono));
        return false;
    }
    for (n = 0; n < BLOCK; ++n) {
        float m1, c1, m2, c2, out;
        for (o = 0; o < SCORE_OPERATORS; ++o) amp[o] += step[o];
        /* Register order: 0 = M1, 1 = M2, 2 = C1, 3 = C2. */
        m1 = score_operator(e, &v->op[0], increment[0], amp[0],
                            (v->feedback[0] + v->feedback[1]) * feedback_scale);
        v->feedback[1] = v->feedback[0];
        v->feedback[0] = m1;
        switch (connection) {
        case 0:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], m1 * depth);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], c1 * depth);
            out = score_operator(e, &v->op[3], increment[3], amp[3], m2 * depth);
            break;
        case 1:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], 0);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], (m1 + c1) * depth);
            out = score_operator(e, &v->op[3], increment[3], amp[3], m2 * depth);
            break;
        case 2:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], 0);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], c1 * depth);
            out = score_operator(e, &v->op[3], increment[3], amp[3], (m1 + m2) * depth);
            break;
        case 3:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], m1 * depth);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], 0);
            out = score_operator(e, &v->op[3], increment[3], amp[3], (c1 + m2) * depth);
            break;
        case 4:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], m1 * depth);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], 0);
            c2 = score_operator(e, &v->op[3], increment[3], amp[3], m2 * depth);
            out = c1 + c2;
            break;
        case 5:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], m1 * depth);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], m1 * depth);
            c2 = score_operator(e, &v->op[3], increment[3], amp[3], m1 * depth);
            out = c1 + m2 + c2;
            break;
        case 6:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], m1 * depth);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], 0);
            c2 = score_operator(e, &v->op[3], increment[3], amp[3], 0);
            out = c1 + m2 + c2;
            break;
        default:
            c1 = score_operator(e, &v->op[2], increment[2], amp[2], 0);
            m2 = score_operator(e, &v->op[1], increment[1], amp[1], 0);
            c2 = score_operator(e, &v->op[3], increment[3], amp[3], 0);
            out = m1 + c1 + m2 + c2;
            break;
        }
        e->mono[n] = out;
    }
    return true;
}

/* Starts due notes. The bass and the busiest voice also drive the percussion, so
 * the drums always lock to the real song. */
static void advance_song(AeEngine *e, double rate)
{
    const ArcadeSong *song = e->song;
    int c;
    e->song_time += rate * (double)BLOCK / (double)AE_RATE;
    if (e->song_time >= (double)song->length) {
        e->song_time -= (double)song->length;
        e->song_next = 0;
        e->pulse_last = e->bass_last = -1.0f;
    }
    for (c = 0; c < SCORE_CHANNELS; ++c) {
        ScoreVoice *v = &e->score_voice[c];
        if (v->keyed && e->song_time >= (double)v->off_time) {
            int o;
            v->keyed = false;
            for (o = 0; o < SCORE_OPERATORS; ++o) {
                if (v->op[o].stage != OP_OFF) v->op[o].stage = OP_RELEASE;
            }
        }
    }
    while (e->song_next < song->note_count &&
           (double)song->notes[e->song_next].time <= e->song_time) {
        const ArcadeNote *note = &song->notes[e->song_next++];
        ScoreVoice *v = &e->score_voice[note->channel];
        int o;
        v->patch = &song->patches[note->patch];
        v->midi = note->midi;
        v->keyed = true;
        v->off_time = note->time + note->duration;
        for (o = 0; o < SCORE_OPERATORS; ++o) v->op[o].stage = OP_ATTACK;
        if (note->channel == song->bass_channel && note->time - e->bass_last > 0.09f) {
            float f = 440.0f * powf(2.0f, ((float)note->midi - 69.0f) / 12.0f);
            e->bass_last = note->time;
            while (f >= 82.0f) f *= 0.5f;
            while (f < 41.0f) f *= 2.0f;
            e->sub_frequency = f;
            e->sub_env = 1.0f;
            if (!e->kick_from_pulse) {
                e->kick_env = 1.0f;
                e->kick_frequency = 150.0f;
                if (++e->bass_hits % 4 == 2) e->snare_env = 1.0f;
            }
        }
        if (note->channel == song->pulse_channel && note->time - e->pulse_last > 0.07f) {
            e->pulse_last = note->time;
            e->hat_env = 1.0f;
            e->hat_side = !e->hat_side;
            if (e->kick_from_pulse) {
                const int hit = e->pulse_hits++ % 8;
                if (hit == 0 || hit == 4) {
                    e->kick_env = 1.0f;
                    e->kick_frequency = 150.0f;
                    e->sub_env = 1.0f;
                } else if (hit == 2 || hit == 6) {
                    e->snare_env = 1.0f;
                }
            }
        }
    }
}

static void render_dizzy_cue(AeEngine *e)
{
    const ArcadeSong *cue = e->cue;
    const float gain = e->cue_gain;
    float pan[AE_BED_CHANNELS];
    int c, n, ch;
    if (cue == NULL) return;
    if (e->cue_active) {
        e->cue_time += (double)BLOCK / (double)AE_RATE;
        if (e->cue_loops && e->has_params && !e->params.dizzy && e->cue_time > 0.15) {
            e->cue_active = false;
        }
        if (e->cue_time >= (double)cue->length) {
            if (e->cue_loops) {
                e->cue_time -= (double)cue->length;
                e->cue_next = 0;
            } else {
                e->cue_active = false;
            }
        }
    }
    for (c = 0; c < SCORE_CHANNELS; ++c) {
        ScoreVoice *v = &e->cue_voice[c];
        if (v->keyed && (!e->cue_active || e->cue_time >= (double)v->off_time)) {
            int o;
            v->keyed = false;
            for (o = 0; o < SCORE_OPERATORS; ++o) {
                if (v->op[o].stage != OP_OFF) v->op[o].stage = OP_RELEASE;
            }
        }
    }
    while (e->cue_active && e->cue_next < cue->note_count &&
           (double)cue->notes[e->cue_next].time <= e->cue_time) {
        const ArcadeNote *note = &cue->notes[e->cue_next++];
        ScoreVoice *v = &e->cue_voice[note->channel];
        int o;
        v->patch = &cue->patches[note->patch];
        v->midi = note->midi;
        v->keyed = true;
        v->off_time = note->time + note->duration;
        for (o = 0; o < SCORE_OPERATORS; ++o) v->op[o].stage = OP_ATTACK;
    }
    ae_pan_gains(0, 0.35f, 0.5f, pan);
    for (c = 0; c < SCORE_CHANNELS; ++c) {
        ScoreVoice *v = &e->cue_voice[c];
        if (v->patch == NULL || !render_score_voice(e, v, 0)) continue;
        for (ch = 0; ch < AE_BED_CHANNELS; ++ch) {
            if (pan[ch] != 0) {
                for (n = 0; n < BLOCK; ++n) e->bed[ch][n] += e->mono[n] * gain * pan[ch];
            }
        }
    }
}

/*
 * The arcade's themes, each original voice its own object in the room, scored to
 * what the player is doing. Speed adds energy. A flight thins the score to its
 * voices, and landing brings everything back with a low hit.
 * The clock drives the original's urgency: faster, up in key, brighter, and an
 * endlessly rising Shepard tone in the heights and surrounds for the last 30 s.
 */
static void render_beat(AeEngine *e)
{
    const float dt = 1.0f / (float)AE_RATE;
    const float block_dt = (float)BLOCK * dt;
    const bool active = e->has_params && e->params.beat;
    const float clock = e->has_params ? e->params.time_remaining : 60.0f;
    const float urgency = active ? clamp01((30.0f - clock) / 30.0f) : 0.0f;
    const float lift = !active ? 0.0f : (clock < 8.0f ? 3.0f : (clock < 15.0f ? 2.0f : (clock < 30.0f ? 1.0f : 0.0f)));
    const bool airborne = active && e->params.playing && (!e->params.grounded || e->params.falling);
    const float kick_decay = expf(-dt / 0.14f);
    const float snare_decay = expf(-dt / 0.07f);
    const float hat_decay = expf(-dt / (0.018f + 0.012f * e->intensity));
    const float sub_decay = expf(-dt / 0.55f);
    float target_intensity, voice_gain, percussion, shepard_gain;
    int c, n, i;
    if (e->config.music_gain <= 0) return;

    if (airborne) {
        e->flight_time += block_dt;
    } else {
        if (e->flight_time > 0.3f) {
            e->kick_env = 1.0f;
            e->kick_frequency = 150.0f;
            e->sub_env = 1.0f;
        }
        e->flight_time = 0;
    }
    e->flight += ((e->flight_time > 0.14f ? 1.0f : 0.0f) - e->flight) *
              (1.0f - expf(-block_dt / (e->flight_time > 0.14f ? 0.10f : 0.05f)));
    target_intensity = !active ? 0.2f : clamp01(0.30f + 0.45f * clamp01(e->params.speed / 9.0f) +
                                                0.35f * urgency +
                                                (e->params.steelie_chasing ? 0.15f : 0.0f));
    e->intensity += (target_intensity - e->intensity) * (1.0f - expf(-block_dt / 0.5f));
    e->beat_level += ((active ? 1.0f : 0.0f) - e->beat_level) * (1.0f - expf(-block_dt / 0.25f));

    if (e->song_held && active) {
        /* The next race's start ends the hold; its song begins from the top. */
        e->song_held = false;
        e->song_time = 0;
        e->song_next = 0;
        e->pulse_last = e->bass_last = -1.0f;
    }
    if (e->song_held) {
        for (c = 0; c < SCORE_CHANNELS; ++c) {
            ScoreVoice *v = &e->score_voice[c];
            int o;
            if (!v->keyed) continue;
            v->keyed = false;
            for (o = 0; o < SCORE_OPERATORS; ++o) {
                if (v->op[o].stage != OP_OFF) v->op[o].stage = OP_RELEASE;
            }
        }
    } else {
        advance_song(e, 1.0 + 0.16 * (double)urgency);
    }

    /* The title screen keeps the theme, far back. */
    voice_gain = e->config.music_gain * e->song_trim * (active ? 3.4f + 1.8f * e->intensity : 1.2f) *
                 (1.0f - 0.55f * e->flight);
    for (c = 0; c < SCORE_CHANNELS; ++c) {
        ScoreVoice *v = &e->score_voice[c];
        int ch;
        if (v->patch == NULL || !render_score_voice(e, v, lift)) continue;
        for (n = 0; n < BLOCK; ++n) e->mono[n] *= voice_gain;
        for (ch = 0; ch < AE_BED_CHANNELS; ++ch) {
            const float g = v->gains[ch];
            if (g != 0) {
                for (n = 0; n < BLOCK; ++n) e->background[ch][n] += e->mono[n] * g;
            }
        }
        for (n = 0; n < BLOCK; ++n) e->reverb_in[2 + c % 4][n] += e->mono[n] * 0.10f;
        if (c == e->song->bass_channel) {
            for (n = 0; n < BLOCK; ++n) e->bed[AE_CH_LFE][n] += e->mono[n] * 0.10f * e->beat_level;
        }
        if (c == e->top_channel) {
            /* The top line echoes overhead. */
            for (n = 0; n < BLOCK; ++n) {
                const int read = e->score_echo_pos;
                const float echoed = e->score_echo[read];
                e->score_echo[read] = e->mono[n] + echoed * 0.32f;
                e->score_echo_pos = read + 1 >= SCORE_ECHO_FRAMES ? 0 : read + 1;
                e->background[AE_CH_TFL][n] += echoed * 0.30f;
                e->background[AE_CH_TBR][n] += echoed * 0.22f;
            }
        }
    }

    percussion = e->config.music_gain * 6.0f * e->beat_level * (1.0f - e->flight) *
                 (0.55f + 0.45f * e->intensity);
    for (n = 0; n < BLOCK; ++n) {
        const float noise = next_random(e);
        float kick_out, snare_out, hat_out, sub_out;
        e->kick_frequency += (46.0f - e->kick_frequency) * 0.0016f;
        e->kick_phase += AE_TAU * e->kick_frequency * dt;
        if (e->kick_phase > AE_TAU) e->kick_phase -= AE_TAU;
        kick_out = sinf(e->kick_phase) * e->kick_env;
        e->kick_env *= kick_decay;
        e->snare_phase += AE_TAU * 190.0f * dt;
        if (e->snare_phase > AE_TAU) e->snare_phase -= AE_TAU;
        snare_out = (noise * 0.75f + sinf(e->snare_phase) * 0.35f) * e->snare_env;
        e->snare_env *= snare_decay;
        e->hat_state += 0.9f * (noise - e->hat_state);
        hat_out = (noise - e->hat_state) * e->hat_env;
        e->hat_env *= hat_decay;
        e->sub_phase += AE_TAU * e->sub_frequency * dt;
        if (e->sub_phase > AE_TAU) e->sub_phase -= AE_TAU;
        sub_out = sinf(e->sub_phase) * e->sub_env;
        e->sub_env *= sub_decay;

        e->bed[AE_CH_LFE][n] += (kick_out * 0.16f + sub_out * 0.10f) * percussion;
        e->background[AE_CH_FL][n] += kick_out * 0.02f * percussion;
        e->background[AE_CH_FR][n] += kick_out * 0.02f * percussion;
        e->background[AE_CH_SL][n] += (kick_out * 0.05f + snare_out * 0.10f + sub_out * 0.03f) * percussion;
        e->background[AE_CH_SR][n] += (kick_out * 0.05f + snare_out * 0.10f + sub_out * 0.03f) * percussion;
        e->background[AE_CH_BL][n] += ((e->hat_side ? hat_out * 0.05f : 0) + sub_out * 0.02f) * percussion;
        e->background[AE_CH_BR][n] += ((e->hat_side ? 0 : hat_out * 0.05f) + sub_out * 0.02f) * percussion;
        e->reverb_in[2][n] += snare_out * 0.04f * percussion;
        e->reverb_in[3][n] += snare_out * 0.04f * percussion;
    }

    /* The Shepard rise never arrives: partials fade in low and out high. */
    shepard_gain = e->config.music_gain * 2.2f * urgency * urgency * (1.0f - 0.5f * e->flight);
    if (shepard_gain > 0.0001f) {
        e->shepard_position += block_dt * (0.010f + 0.018f * urgency);
        if (e->shepard_position >= 1.0f) e->shepard_position -= 1.0f;
        for (i = 0; i < SHEPARD_PARTIALS; ++i) {
            float position = (float)i / (float)SHEPARD_PARTIALS + e->shepard_position;
            float frequency, level, offset;
            if (position >= 1.0f) position -= 1.0f;
            frequency = 50.0f * powf(2.0f, position * (float)SHEPARD_PARTIALS);
            offset = (position - 0.5f) / 0.22f;
            level = expf(-0.5f * offset * offset) * shepard_gain;
            for (n = 0; n < BLOCK; ++n) {
                float out;
                e->shepard_phase[i] += AE_TAU * frequency * dt;
                if (e->shepard_phase[i] > AE_TAU) e->shepard_phase[i] -= AE_TAU;
                out = sinf(e->shepard_phase[i]) * level;
                e->background[AE_CH_TFL][n] += out * 0.5f;
                e->background[AE_CH_TFR][n] += out * 0.5f;
                e->background[AE_CH_TBL][n] += out * 0.5f;
                e->background[AE_CH_TBR][n] += out * 0.5f;
                e->background[AE_CH_SL][n] += out * 0.3f;
                e->background[AE_CH_SR][n] += out * 0.3f;
            }
        }
    }
}

static void render_reverb(AeEngine *e)
{
    /* A quieter tail up front keeps the direct sound clear. */
    static const float wet_gain[REVERB_LINES] = {
        0.45f, 0.45f, 0.75f, 0.75f, 0.75f, 0.75f, 0.80f, 0.80f,
    };
    const float duck = 1.0f - 0.35f * e->duck_env;
    int n, i;
    for (n = 0; n < BLOCK; ++n) {
        float out[REVERB_LINES];
        float sum = 0;
        for (i = 0; i < REVERB_LINES; ++i) {
            float y = e->reverb_line[i][e->reverb_pos[i]];
            e->reverb_damp[i] += 0.24f * (y - e->reverb_damp[i]);
            out[i] = e->reverb_damp[i] * e->reverb_feedback[i];
            sum += out[i];
        }
        sum *= 2.0f / (float)REVERB_LINES;
        for (i = 0; i < REVERB_LINES; ++i) {
            /* A short all-pass per line raises echo density straight away. */
            int ap = e->reverb_ap_pos[i];
            float delayed = e->reverb_ap[i][ap];
            float input = e->reverb_in[i][n] + 1e-18f;
            float diffused = delayed - 0.6f * input;
            int size = reverb_allpass[i];
            e->reverb_ap[i][ap] = input + 0.6f * diffused;
            e->reverb_ap_pos[i] = ap + 1 >= size ? 0 : ap + 1;

            e->reverb_line[i][e->reverb_pos[i]] = out[i] - sum + diffused;
            e->reverb_pos[i] = e->reverb_pos[i] + 1 >= reverb_delays[i] ? 0 : e->reverb_pos[i] + 1;

            e->bed[reverb_line_channel[i]][n] += out[i] * wet_gain[i] * duck;
        }
        /* The rear height channels take decorrelated mixes of the tail. */
        e->bed[AE_CH_TBL][n] += (out[4] - out[6]) * 0.55f * duck;
        e->bed[AE_CH_TBR][n] += (out[5] - out[7]) * 0.55f * duck;
    }
}

static void binaural_init(AeEngine *e)
{
    static const struct { float azimuth, elevation; } speakers[BINAURAL_SPEAKERS] = {
        {-30, 0}, {30, 0}, {0, 0}, {-142.5f, 0}, {142.5f, 0},
        {-100, 0}, {100, 0}, {-45, 45}, {45, 45}, {-135, 45}, {135, 45},
    };
    int i;
    for (i = 0; i < BINAURAL_SPEAKERS; ++i) {
        Binaural *b = &e->binaural[i];
        float az = speakers[i].azimuth * AE_PI / 180.0f;
        float el = speakers[i].elevation * AE_PI / 180.0f;
        float lateral = sinf(az) * cosf(el);
        float itd = 0.00068f * fabsf(lateral) * (float)AE_RATE;
        int far_ear = lateral >= 0 ? 0 : 1; /* Sound on the right reaches the left ear late. */
        float near_cut = cosf(az) < 0 ? 9000.0f : 18000.0f;
        float far_cut = fmaxf(1400.0f, near_cut * (1.0f - 0.85f * fabsf(lateral)));
        b->delay[far_ear] = (int)(itd + 0.5f);
        b->delay[1 - far_ear] = 0;
        b->coef[far_ear] = 1.0f - expf(-AE_TAU * far_cut / (float)AE_RATE);
        b->coef[1 - far_ear] = 1.0f - expf(-AE_TAU * near_cut / (float)AE_RATE);
        b->gain[far_ear] = 0.72f - 0.22f * fabsf(lateral);
        b->gain[1 - far_ear] = 0.72f + 0.10f * fabsf(lateral);
    }
}

static void fold_binaural(AeEngine *e, float *out)
{
    static const int source[BINAURAL_SPEAKERS] = {
        AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR,
        AE_CH_TFL, AE_CH_TFR, AE_CH_TBL, AE_CH_TBR,
    };
    int n, i;
    for (n = 0; n < BLOCK; ++n) {
        float l = e->bed[AE_CH_LFE][n] * 0.5f;
        float r = l;
        int pos = e->binaural_pos;
        for (i = 0; i < BINAURAL_SPEAKERS; ++i) {
            Binaural *b = &e->binaural[i];
            int read_l = (pos - b->delay[0] + BINAURAL_DELAY) % BINAURAL_DELAY;
            int read_r = (pos - b->delay[1] + BINAURAL_DELAY) % BINAURAL_DELAY;
            b->line[pos] = e->bed[source[i]][n];
            b->state[0] += b->coef[0] * (b->line[read_l] - b->state[0]);
            b->state[1] += b->coef[1] * (b->line[read_r] - b->state[1]);
            l += b->state[0] * b->gain[0];
            r += b->state[1] * b->gain[1];
        }
        e->binaural_pos = (pos + 1) % BINAURAL_DELAY;
        out[n * 2] = l;
        out[n * 2 + 1] = r;
    }
}

static void fold_output(AeEngine *e, float *out)
{
    /* Height channels fold to their nearest ear-level neighbours at equal power. */
    const float near = 0.8f;
    const float far = 0.6f;
    int n;
    if (e->config.layout == AE_LAYOUT_BINAURAL) {
        fold_binaural(e, out);
        return;
    }
    for (n = 0; n < BLOCK; ++n) {
        float fl = e->bed[AE_CH_FL][n] + e->bed[AE_CH_TFL][n] * near;
        float fr = e->bed[AE_CH_FR][n] + e->bed[AE_CH_TFR][n] * near;
        float sl = e->bed[AE_CH_SL][n] + (e->bed[AE_CH_TFL][n] + e->bed[AE_CH_TBL][n]) * far;
        float sr = e->bed[AE_CH_SR][n] + (e->bed[AE_CH_TFR][n] + e->bed[AE_CH_TBR][n]) * far;
        float bl = e->bed[AE_CH_BL][n] + e->bed[AE_CH_TBL][n] * near;
        float br = e->bed[AE_CH_BR][n] + e->bed[AE_CH_TBR][n] * near;
        float fc = e->bed[AE_CH_FC][n];
        float lfe = e->bed[AE_CH_LFE][n];
        switch (e->config.layout) {
        case AE_LAYOUT_7_1:
            out[n * 8 + 0] = fl;
            out[n * 8 + 1] = fr;
            out[n * 8 + 2] = fc;
            out[n * 8 + 3] = lfe;
            out[n * 8 + 4] = bl;
            out[n * 8 + 5] = br;
            out[n * 8 + 6] = sl;
            out[n * 8 + 7] = sr;
            break;
        case AE_LAYOUT_5_1:
            out[n * 6 + 0] = fl;
            out[n * 6 + 1] = fr;
            out[n * 6 + 2] = fc;
            out[n * 6 + 3] = lfe;
            out[n * 6 + 4] = bl + sl;
            out[n * 6 + 5] = br + sr;
            break;
        case AE_LAYOUT_STEREO:
        case AE_LAYOUT_BINAURAL:
            out[n * 2 + 0] = fl + 0.707f * (fc + sl + bl) + 0.5f * lfe;
            out[n * 2 + 1] = fr + 0.707f * (fc + sr + br) + 0.5f * lfe;
            break;
        }
    }
}

static void apply_limiter(AeEngine *e, float *block)
{
    const float ceiling = 0.891f; /* -1 dBFS */
    const float release = 1.0f - expf(-1.0f / (0.15f * (float)AE_RATE));
    const float attack = 1.0f - expf(-3.0f / (float)LIMITER_LOOKAHEAD);
    const int channels = e->channels;
    int n, c;
    for (n = 0; n < BLOCK; ++n) {
        float *frame = block + n * channels;
        float *delayed = e->limiter_line + e->limiter_pos * channels;
        float peak = 0;
        float target;
        for (c = 0; c < channels; ++c) {
            frame[c] *= e->config.master_gain;
            peak = fmaxf(peak, fabsf(frame[c]));
        }
        target = peak > ceiling ? ceiling / peak : 1.0f;
        e->limiter_env1 = target < e->limiter_env1
                              ? target
                              : e->limiter_env1 + (target - e->limiter_env1) * release;
        e->limiter_env2 += (e->limiter_env1 - e->limiter_env2) * attack;
        for (c = 0; c < channels; ++c) {
            float x = delayed[c] * e->limiter_env2;
            delayed[c] = frame[c];
            /* The ballistics catch nearly everything; this is the safety net. */
            if (x > ceiling) x = ceiling;
            if (x < -ceiling) x = -ceiling;
            frame[c] = x;
        }
        e->limiter_pos = e->limiter_pos + 1 >= LIMITER_LOOKAHEAD ? 0 : e->limiter_pos + 1;
    }
}

/* Hits push the score and ambience down briefly so they can punch through, and
 * the background sits lower at speed, when the marble needs the attention. */
static void mix_background(AeEngine *e)
{
    const float release = 1.0f - expf(-(float)BLOCK / (0.35f * (float)AE_RATE));
    const AeParams *p = &e->params;
    float foreground = 0;
    float speed_duck = 1.0f;
    float start = e->background_gain;
    float end, step;
    int i, n;
    for (i = 0; i < MAX_VOICES; ++i) {
        if (e->voices[i].active) foreground += e->voices[i].level;
    }
    foreground = clamp01((foreground - 0.03f) * 4.0f);
    e->duck_env += (foreground - e->duck_env) * (foreground > e->duck_env ? 0.5f : release);
    if (e->has_params && p->playing) {
        speed_duck = 1.0f - 0.25f * clamp01(p->speed / 18.0f);
    }
    end = (1.0f - 0.70f * e->duck_env) * speed_duck;
    e->background_gain = end;
    step = (end - start) / (float)BLOCK;
    for (i = 0; i < AE_BED_CHANNELS; ++i) {
        float gain = start;
        for (n = 0; n < BLOCK; ++n) {
            e->bed[i][n] += e->background[i][n] * gain;
            gain += step;
        }
    }
}

static void render_block(AeEngine *e)
{
    int i;
    memset(e->bed, 0, sizeof(e->bed));
    memset(e->background, 0, sizeof(e->background));
    memset(e->reverb_in, 0, sizeof(e->reverb_in));
    for (i = 0; i < MAX_SCHEDULED; ++i) {
        Scheduled *s = &e->scheduled[i];
        if (s->delay > 0) {
            s->delay -= BLOCK;
            if (s->delay <= 0) {
                trigger_bell(e, s->frequency, s->gain, s->position, s->spin, s->reverb);
            }
        }
    }
    render_ambience(e);
    render_music(e);
    render_beat(e);
    render_dizzy_cue(e);
    render_voices(e);
    if (e->has_params) {
        render_rolling(e);
        render_air(e);
        render_steelie(e);
        render_world_objects(e);
    }
    mix_background(e);
    render_reverb(e);
    fold_output(e, e->output);
    apply_limiter(e, e->output);
    e->output_available = BLOCK;
    e->output_read = 0;
}

void ae_render(AeEngine *e, float *interleaved, size_t frames)
{
    const int channels = e->channels;
    while (frames > 0) {
        size_t take;
        if (e->output_available == 0) render_block(e);
        take = frames < (size_t)e->output_available ? frames : (size_t)e->output_available;
        memcpy(interleaved, e->output + e->output_read * channels,
               take * (size_t)channels * sizeof(float));
        interleaved += take * (size_t)channels;
        e->output_read += (int)take;
        e->output_available -= (int)take;
        frames -= take;
    }
}

int ae_layout_channels(AeLayout layout)
{
    switch (layout) {
    case AE_LAYOUT_7_1:
        return 8;
    case AE_LAYOUT_5_1:
        return 6;
    case AE_LAYOUT_STEREO:
    case AE_LAYOUT_BINAURAL:
        return 2;
    }
    return 2;
}

AeConfig ae_default_config(AeLayout layout)
{
    AeConfig config;
    config.layout = layout;
    config.seed = UINT32_C(0x6d2b79f5);
    /* Calibrated so scripted gameplay measures about -24 LKFS in each layout,
     * which leaves the hardest impacts headroom instead of limiting them. */
    switch (layout) {
    case AE_LAYOUT_7_1:
        config.master_gain = 0.29f;
        break;
    case AE_LAYOUT_5_1:
        config.master_gain = 0.27f;
        break;
    case AE_LAYOUT_STEREO:
    case AE_LAYOUT_BINAURAL:
        config.master_gain = 0.20f;
        break;
    }
    config.ambience_gain = 0.03f;
    config.music_gain = 0.05f;
    return config;
}

AeEngine *ae_create(const AeConfig *config)
{
    /* The world lives in the surrounds and heights; the front stays with the action. */
    static const float music_azimuth[MUSIC_VOICES] = {-100.0f, 100.0f, -145.0f, 145.0f};
    static const float music_elevation[MUSIC_VOICES] = {0.35f, 0.35f, 0.35f, 0.35f};
    AeEngine *e = calloc(1, sizeof(*e));
    int i;
    if (e == NULL) return NULL;
    e->config = *config;
    e->channels = ae_layout_channels(config->layout);
    e->rng = config->seed != 0 ? config->seed : 1u;
    select_song(e, 0);
    for (i = 0; i < SCORE_SINE_SIZE; ++i) {
        e->score_sine[i] = sinf(AE_TAU * (float)i / (float)SCORE_SINE_SIZE);
    }
    e->background_gain = 1.0f;
    e->kick_frequency = 46.0f;
    e->intensity = 0.35f;
    e->limiter_env1 = 1.0f;
    e->limiter_env2 = 1.0f;
    e->chime_countdown = AE_RATE * 3;
    e->last_time = 1000.0f;
    for (i = 0; i < AE_MATERIAL_COUNT; ++i) {
        resonator_set(&e->roll_grit[i], rolling_specs[i].grit_frequency,
                      rolling_specs[i].grit_t60, 1.0f);
    }
    for (i = 0; i < REVERB_LINES; ++i) {
        /* A 2.6 second dark tail suggests vast space while the ducking keeps it clear. */
        e->reverb_feedback[i] = powf(10.0f, -3.0f * (float)reverb_delays[i] /
                                                ((float)AE_RATE * 2.6f));
    }
    for (i = 0; i < MUSIC_VOICES; ++i) {
        ae_pan_gains(music_azimuth[i] * AE_PI / 180.0f, music_elevation[i], 0.0f,
                     e->music_gains[i]);
        e->music_frequency[i] = e->root * 2.0f;
    }
    binaural_init(e);
    return e;
}

void ae_destroy(AeEngine *e)
{
    free(e);
}
