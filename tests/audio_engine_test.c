/*
 * Offline tests for the audio engine, plus WAV rendering for listening tests:
 *
 *   audio-engine-test                      run the checks
 *   audio-engine-test --demo FILE [LAYOUT] scripted gameplay to a WAV
 *   audio-engine-test --walk FILE          speaker identification walk (7.1)
 *
 * LAYOUT is stereo, 5.1, 7.1 or binaural.
 */
#include "audio_arcade_scores.h"
#include "audio_engine.h"
#include "audio_listener.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PI 3.14159265358979323846f

static int failures = 0;

#define CHECK(condition, ...)                                 \
    do {                                                      \
        if (condition) {                                      \
            printf("  ok    ");                               \
        } else {                                              \
            printf("  FAIL  ");                               \
            ++failures;                                       \
        }                                                     \
        printf(__VA_ARGS__);                                  \
        printf("\n");                                         \
    } while (0)

static AeConfig dry_config(AeLayout layout)
{
    AeConfig config = ae_default_config(layout);
    config.ambience_gain = 0;
    config.music_gain = 0;
    return config;
}

static AeParams idle_params(void)
{
    AeParams p;
    memset(&p, 0, sizeof(p));
    p.goal = (AeVec3){0, 40, 0};
    p.time_remaining = 60;
    p.playing = true;
    p.grounded = true;
    return p;
}

static float *render(AeEngine *e, size_t frames, int channels)
{
    float *out = malloc(frames * (size_t)channels * sizeof(float));
    if (out == NULL) abort();
    ae_render(e, out, frames);
    return out;
}

static void channel_energy(const float *buffer, size_t frames, int channels, double *energy)
{
    size_t n;
    int c;
    for (c = 0; c < channels; ++c) energy[c] = 0;
    for (n = 0; n < frames; ++n) {
        for (c = 0; c < channels; ++c) {
            energy[c] += (double)buffer[n * (size_t)channels + (size_t)c] *
                         (double)buffer[n * (size_t)channels + (size_t)c];
        }
    }
}

static void test_panner(void)
{
    static const struct { float degrees; int channel; const char *name; } cases[] = {
        {-30, AE_CH_FL, "FL"}, {30, AE_CH_FR, "FR"}, {0, AE_CH_FC, "FC"},
        {-100, AE_CH_SL, "SL"}, {100, AE_CH_SR, "SR"},
        {-142.5f, AE_CH_BL, "BL"}, {142.5f, AE_CH_BR, "BR"},
    };
    float g[AE_BED_CHANNELS];
    size_t i;
    int c;
    double power = 0;
    puts("panner");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        ae_pan_gains(cases[i].degrees * PI / 180.0f, 0, 0, g);
        CHECK(g[cases[i].channel] > 0.999f, "%s at %.1f degrees is discrete (%.3f)",
              cases[i].name, cases[i].degrees, g[cases[i].channel]);
    }
    ae_pan_gains(65.0f * PI / 180.0f, 0, 0, g);
    CHECK(g[AE_CH_FR] > 0.3f && g[AE_CH_SR] > 0.3f && g[AE_CH_FL] < 1e-4f,
          "65 degrees splits between FR and SR");
    ae_pan_gains(179.5f * PI / 180.0f, 0, 0, g);
    CHECK(g[AE_CH_BL] > 0.3f && g[AE_CH_BR] > 0.3f, "directly behind splits BL and BR");
    ae_pan_gains(0.7f, 0.5f, 0.4f, g);
    for (c = 0; c < AE_BED_CHANNELS; ++c) power += (double)(g[c] * g[c]);
    CHECK(fabs(power - 1.0) < 1e-4, "gains are power-normalized (%.5f)", power);
    CHECK(g[AE_CH_LFE] == 0, "the panner never feeds the LFE");
    ae_pan_gains(0.7f, 1.0f, 0, g);
    CHECK(g[AE_CH_TFR] > 0.5f && g[AE_CH_FR] < 1e-4f, "overhead objects use the height ring");
}

static void test_listener_axes(void)
{
    /* The arcade projection has +x lower-left and +y lower-right. */
    AeVec3 along_x = audio_listener_direction(4, 0, 0);
    AeVec3 along_y = audio_listener_direction(0, 4, 0);
    AeVec3 up = audio_listener_direction(0, 0, 3);
    puts("listener axes match the renderer");
    CHECK(along_x.right < 0 && along_x.front < 0, "+x is screen left and toward the viewer");
    CHECK(along_y.right > 0 && along_y.front < 0, "+y is screen right and toward the viewer");
    CHECK(up.up == 3 && up.right == 0 && up.front == 0, "+z is up");
}

static void test_placement(void)
{
    static const struct { const char *name; AeVec3 at; int loudest; } cases[] = {
        {"front right", {7, 12, 0}, 1},
        {"right side", {14, -2.5f, 0}, 7},
        {"behind left", {-8, -11, 0}, 4},
    };
    size_t i;
    puts("object placement in rendered 7.1");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        AeConfig config = dry_config(AE_LAYOUT_7_1);
        AeEngine *e = ae_create(&config);
        AeEvent ev = {AE_EVENT_IMPACT, cases[i].at, 8.0f, 0};
        double energy[8];
        float *out;
        int c, best = 0;
        ae_trigger(e, &ev);
        out = render(e, AE_RATE / 5, 8);
        channel_energy(out, AE_RATE / 5, 8, energy);
        for (c = 0; c < 8; ++c) {
            if (c != AE_CH_LFE && energy[c] > energy[best]) best = c;
        }
        CHECK(best == cases[i].loudest, "%s is loudest in channel %d (expected %d)",
              cases[i].name, best, cases[i].loudest);
        free(out);
        ae_destroy(e);
    }
}

static void test_lfe(void)
{
    AeConfig config = dry_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    AeEvent bar = {AE_EVENT_BUMPER, {0, 9, 0}, 1, 0};
    AeEvent wall = {AE_EVENT_WALL, {0, 9, 0}, 1, 0};
    double energy[8];
    float *out;
    double bar_lfe;
    puts("LFE");
    ae_trigger(e, &bar);
    out = render(e, AE_RATE / 4, 8);
    channel_energy(out, AE_RATE / 4, 8, energy);
    bar_lfe = energy[AE_CH_LFE];
    free(out);
    ae_trigger(e, &wall);
    out = render(e, AE_RATE / 4, 8);
    channel_energy(out, AE_RATE / 4, 8, energy);
    CHECK(energy[AE_CH_LFE] > bar_lfe * 100.0 + 0.01,
          "a wall's 44 Hz thud reaches the LFE (%.3f) and a bar's chord doesn't (%.5f)",
          energy[AE_CH_LFE], bar_lfe);
    free(out);
    ae_destroy(e);
}

static double rms(const float *buffer, size_t count)
{
    double sum = 0;
    size_t i;
    for (i = 0; i < count; ++i) sum += (double)buffer[i] * (double)buffer[i];
    return sqrt(sum / (double)count);
}

/* Zero-crossing rate is a simple stand-in for spectral brightness. */
static double crossings_per_second(const float *buffer, size_t frames, int channels, int channel)
{
    size_t n;
    int crossings = 0;
    for (n = 1; n < frames; ++n) {
        float a = buffer[(n - 1) * (size_t)channels + (size_t)channel];
        float b = buffer[n * (size_t)channels + (size_t)channel];
        if ((a < 0) != (b < 0)) ++crossings;
    }
    return (double)crossings * (double)AE_RATE / (double)frames;
}

/* Gaussian noise measures about 3; random surface grains push this higher. */
static double kurtosis(const float *buffer, size_t frames, int channels)
{
    double m2 = 0, m4 = 0;
    size_t n;
    for (n = 0; n < frames; ++n) {
        double x = (double)buffer[n * (size_t)channels];
        m2 += x * x;
        m4 += x * x * x * x;
    }
    m2 /= (double)frames;
    m4 /= (double)frames;
    return m4 / (m2 * m2 + 1e-30);
}

static double rolling_kurtosis(float speed)
{
    AeConfig config = dry_config(AE_LAYOUT_STEREO);
    AeEngine *e = ae_create(&config);
    AeParams p = idle_params();
    float *out;
    double result;
    p.goal = (AeVec3){0, 200, 0};
    p.marble = (AeVec3){0, 9, 0};
    p.speed = speed;
    ae_set_params(e, &p);
    free(render(e, AE_RATE, 2));
    out = render(e, AE_RATE * 2, 2);
    result = kurtosis(out, (size_t)AE_RATE * 2, 2);
    free(out);
    ae_destroy(e);
    return result;
}

static void test_rolling(void)
{
    double slow, fast;
    double brightness[AE_MATERIAL_COUNT];
    int m;
    puts("rolling");
    {
        AeConfig config = dry_config(AE_LAYOUT_STEREO);
        AeEngine *e = ae_create(&config);
        AeParams p = idle_params();
        float *out;
        p.goal = (AeVec3){0, 200, 0};
        p.marble = (AeVec3){0, 9, 0};
        p.speed = 2;
        p.angular_speed = 8;
        ae_set_params(e, &p);
        free(render(e, AE_RATE, 2));
        out = render(e, AE_RATE, 2);
        slow = rms(out, (size_t)AE_RATE * 2);
        free(out);
        p.speed = 14;
        p.angular_speed = 50;
        ae_set_params(e, &p);
        free(render(e, AE_RATE, 2));
        out = render(e, AE_RATE, 2);
        fast = rms(out, (size_t)AE_RATE * 2);
        free(out);
        CHECK(fast > slow * 1.5, "rolling gets louder with speed (%.4f to %.4f)", slow, fast);
        p.grounded = false;
        p.speed = 14;
        ae_set_params(e, &p);
        free(render(e, AE_RATE / 2, 2));
        out = render(e, AE_RATE / 2, 2);
        CHECK(rms(out, AE_RATE) < fast * 0.6, "contact sound drops when airborne (%.4f)",
              rms(out, AE_RATE));
        free(out);
        ae_destroy(e);
    }
    {
        double grain = rolling_kurtosis(4.0f);
        CHECK(grain > 3.4, "rolling has surface grain, not steady noise (kurtosis %.2f)", grain);
    }
    for (m = 0; m < AE_MATERIAL_COUNT; ++m) {
        AeConfig config = dry_config(AE_LAYOUT_STEREO);
        AeEngine *e = ae_create(&config);
        AeParams p = idle_params();
        float *out;
        p.goal = (AeVec3){0, 200, 0};
        p.marble = (AeVec3){0, 9, 0};
        p.speed = 10;
        p.angular_speed = 30;
        p.material = m;
        ae_set_params(e, &p);
        free(render(e, AE_RATE, 2));
        out = render(e, AE_RATE, 2);
        brightness[m] = crossings_per_second(out, AE_RATE, 2, 0);
        free(out);
        ae_destroy(e);
    }
    CHECK(brightness[1] > brightness[0] && brightness[0] > brightness[2],
          "materials differ: ice %.0f > stone %.0f > rubber %.0f crossings/s",
          brightness[1], brightness[0], brightness[2]);
}

static void test_stress(AeLayout layout, const char *name)
{
    AeConfig config = ae_default_config(layout);
    AeEngine *e = ae_create(&config);
    const int channels = ae_layout_channels(layout);
    AeParams p = idle_params();
    const size_t frames = (size_t)AE_RATE * 6;
    float *out = malloc(frames * (size_t)channels * sizeof(float));
    size_t chunk = 0, i;
    float peak = 0;
    bool finite = true;
    p.speed = 22;
    p.angular_speed = 70;
    p.marble = (AeVec3){1, 9, 0};
    p.bumper_count = AE_MAX_BUMPERS;
    for (i = 0; i < AE_MAX_BUMPERS; ++i) {
        p.bumpers[i] = (AeVec3){(float)i - 8.0f, 6, 0};
    }
    ae_set_params(e, &p);
    while (chunk < frames) {
        int v;
        size_t take = frames - chunk < 512 ? frames - chunk : 512;
        for (v = 0; v < 12; ++v) {
            AeEvent ev = {(AeEventType)(v % 12), {(float)v * 3 - 8, 9, 2}, 10.0f, v % 4};
            ae_trigger(e, &ev);
        }
        ae_render(e, out + chunk * (size_t)channels, take);
        chunk += take;
    }
    for (i = 0; i < frames * (size_t)channels; ++i) {
        if (!isfinite(out[i])) finite = false;
        peak = fmaxf(peak, fabsf(out[i]));
    }
    CHECK(finite, "%s: every sample is finite under event flood", name);
    CHECK(peak <= 0.8911f, "%s: peak %.3f stays under -1 dBFS", name, peak);
    free(out);
    ae_destroy(e);
}

/* Regression guard for the listening note that the mix felt "all together". */
static void test_separation(void)
{
    AeConfig config = ae_default_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    double energy[8], before[8], front, total = 0;
    AeParams p = idle_params();
    AeEvent hit = {AE_EVENT_BUMPER, {7, 12, 0}, 8.0f, 0};
    float *out;
    int c;
    puts("separation");
    p.playing = false;
    p.speed = 0;
    ae_set_params(e, &p);
    free(render(e, AE_RATE * 3, 8));
    out = render(e, AE_RATE * 3, 8);
    channel_energy(out, AE_RATE * 3, 8, energy);
    free(out);
    for (c = 0; c < 8; ++c) {
        if (c != AE_CH_LFE) total += energy[c];
    }
    front = energy[AE_CH_FL] + energy[AE_CH_FR] + energy[AE_CH_FC];
    CHECK(front / total < 0.20, "score and ambience stay out of the fronts (%.0f%%)",
          front / total * 100.0);
    ae_destroy(e);

    e = ae_create(&config);
    p = idle_params();
    p.marble = (AeVec3){7, 12, 0};
    ae_set_params(e, &p);
    free(render(e, AE_RATE * 3, 8));
    out = render(e, AE_RATE * 3, 8);
    channel_energy(out, AE_RATE * 3, 8, before);
    free(out);
    ae_trigger(e, &hit);
    out = render(e, AE_RATE * 15 / 100, 8);
    channel_energy(out, AE_RATE * 15 / 100, 8, energy);
    free(out);
    /* Energies are totals over different lengths, so compare per-frame power. */
    {
        double rise = 10.0 * log10((energy[AE_CH_FR] / (AE_RATE * 15.0 / 100.0)) /
                                   (before[AE_CH_FR] / (AE_RATE * 3.0)));
        CHECK(rise > 14.0, "a hit rises well above the bed in its speaker (%+.1f dB)", rise);
    }
    ae_destroy(e);
}

static void test_beat(void)
{
    AeConfig config = ae_default_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    AeParams p = idle_params();
    double quiet[8], beat[8], front = 0, total = 0;
    float *out;
    int c;
    puts("electronic score");
    p.goal = (AeVec3){0, 300, 0};
    ae_set_params(e, &p);
    free(render(e, AE_RATE, 8));
    out = render(e, AE_RATE * 2, 8);
    channel_energy(out, AE_RATE * 2, 8, quiet);
    free(out);
    p.beat = true;
    ae_set_params(e, &p);
    free(render(e, AE_RATE, 8));
    out = render(e, AE_RATE * 2, 8);
    channel_energy(out, AE_RATE * 2, 8, beat);
    free(out);
    CHECK(beat[AE_CH_LFE] > quiet[AE_CH_LFE] * 50.0 + 1.0,
          "the beat drives the LFE only once it's active (%.1f vs %.3f)",
          beat[AE_CH_LFE], quiet[AE_CH_LFE]);
    for (c = 0; c < 8; ++c) {
        if (c != AE_CH_LFE) total += beat[c];
    }
    front = beat[AE_CH_FL] + beat[AE_CH_FR] + beat[AE_CH_FC];
    CHECK(front / total < 0.30, "the score leaves room for the race up front (%.0f%%)",
          front / total * 100.0);
    ae_destroy(e);
}

/* Measures the bar length from the rhythm of the LFE using autocorrelation. */
/* The score's low hits follow its real bass notes, so counting them measures tempo. */
static double low_hits_per_second(float clock, uint32_t race)
{
    enum { ENV_RATE = 200, SECONDS = 24 };
    AeConfig config = ae_default_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    AeParams p = idle_params();
    const size_t frames = (size_t)AE_RATE * SECONDS;
    const size_t hop = AE_RATE / ENV_RATE;
    const size_t count = frames / hop;
    double *env = calloc(count, sizeof(double));
    double peak = 0;
    size_t i, hits = 0;
    bool high = false;
    float *out;
    p.goal = (AeVec3){0, 300, 0};
    p.time_remaining = clock;
    p.beat = true;
    p.tonal_seed = race;
    ae_set_params(e, &p);
    free(render(e, AE_RATE, 8));
    out = render(e, frames, 8);
    for (i = 0; i < count; ++i) {
        size_t n;
        for (n = 0; n < hop; ++n) {
            double x = (double)out[(i * hop + n) * 8 + AE_CH_LFE];
            env[i] += x * x;
        }
        if (env[i] > peak) peak = env[i];
    }
    for (i = 0; i < count; ++i) {
        if (!high && env[i] > peak * 0.25) {
            high = true;
            ++hits;
        } else if (high && env[i] < peak * 0.10) {
            high = false;
        }
    }
    free(out);
    free(env);
    ae_destroy(e);
    return (double)hits / (double)SECONDS;
}

static void test_urgency(void)
{
    /* Compare two fixed clocks; the sequencer reads time remaining directly. */
    double calm = low_hits_per_second(50.0f, 1);
    double late = low_hits_per_second(3.0f, 1);
    double loud_calm, loud_late;
    AeConfig config = ae_default_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    AeParams p = idle_params();
    float *out;
    puts("urgency follows the clock");
    p.goal = (AeVec3){0, 300, 0};
    p.beat = true;
    p.time_remaining = 50;
    ae_set_params(e, &p);
    free(render(e, AE_RATE * 2, 8));
    out = render(e, AE_RATE * 4, 8);
    loud_calm = rms(out, (size_t)AE_RATE * 32);
    free(out);
    p.time_remaining = 3;
    ae_set_params(e, &p);
    free(render(e, AE_RATE * 2, 8));
    out = render(e, AE_RATE * 4, 8);
    loud_late = rms(out, (size_t)AE_RATE * 32);
    free(out);
    ae_destroy(e);
    CHECK(late > calm * 1.05, "the tempo rises as time runs out (%.2f to %.2f hits per second)", calm, late);
    CHECK(loud_late > loud_calm, "the score intensifies as time runs out (%.4f to %.4f)",
          loud_calm, loud_late);
}

static void test_race_scores(void)
{
    double previous = -1;
    uint32_t race;
    bool all_differ = true;
    puts("every race has its own score");
    for (race = 0; race < 6; ++race) {
        AeConfig config = ae_default_config(AE_LAYOUT_7_1);
        AeEngine *e;
        AeParams p = idle_params();
        float *out;
        double level;
        config.ambience_gain = 0;
        e = ae_create(&config);
        p.goal = (AeVec3){0, 300, 0};
        p.beat = true;
        p.tonal_seed = race;
        ae_set_params(e, &p);
        free(render(e, AE_RATE, 8));
        out = render(e, AE_RATE * 2, 8);
        level = crossings_per_second(out, AE_RATE * 2, 8, AE_CH_SL);
        if (level == previous) all_differ = false;
        previous = level;
        free(out);
        ae_destroy(e);
    }
    CHECK(all_differ, "consecutive races don't render the same score");
}

static double steelie_energy(AeVec3 at, bool active, bool chasing, double *energy)
{
    AeConfig config = dry_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    AeParams p = idle_params();
    double total = 0;
    float *out;
    int c;
    p.goal = (AeVec3){0, 300, 0};
    p.marble = (AeVec3){0, 9, 0};
    p.steelie = at;
    p.steelie_speed = 9;
    p.steelie_active = active;
    p.steelie_chasing = chasing;
    p.steelie_grounded = true;
    ae_set_params(e, &p);
    free(render(e, AE_RATE, 8));
    out = render(e, AE_RATE * 2, 8);
    channel_energy(out, AE_RATE * 2, 8, energy);
    for (c = 0; c < 8; ++c) total += energy[c];
    free(out);
    ae_destroy(e);
    return total;
}

static void test_steelie(void)
{
    double e[8];
    double off = steelie_energy((AeVec3){-9, -11, 0}, false, false, e);
    double far = steelie_energy((AeVec3){0, 42, 0}, true, true, e);
    double close = steelie_energy((AeVec3){-9, -11, 0}, true, true, e);
    int c, best = 0;
    puts("steelie");
    for (c = 0; c < 8; ++c) {
        if (c != AE_CH_LFE && e[c] > e[best]) best = c;
    }
    CHECK(best == AE_CH_BL, "behind-left steelie is heard from the rear left (channel %d)", best);
    CHECK(close > off + 1.0, "an inactive steelie is silent (%.2f vs %.2f)", off, close);
    {
        double near_e = steelie_energy((AeVec3){3, 7, 0}, true, true, e);
        double throb_lfe = e[AE_CH_LFE];
        double distant = steelie_energy((AeVec3){3, 28, 0}, true, true, e);
        CHECK(throb_lfe > e[AE_CH_LFE] * 5.0 + 0.01,
              "the chase pulse hits the LFE only when close (%.3f vs %.3f)", throb_lfe, e[AE_CH_LFE]);
        CHECK(near_e > distant * 1.5, "it gets louder as it closes in (%.1f vs %.1f; far %.1f)",
              near_e, distant, far);
    }
}

static void test_cues(void)
{
    static const struct { AeEventType type; const char *name; } cues[] = {
        {AE_EVENT_DIZZY, "dizzy"}, {AE_EVENT_SHATTER, "shatter"}, {AE_EVENT_TIME_UP, "time up"},
        {AE_EVENT_STEELIE_WAKE, "steelie wake"}, {AE_EVENT_STEELIE_HIT, "steelie hit"},
    };
    size_t i;
    puts("cues");
    for (i = 0; i < sizeof(cues) / sizeof(cues[0]); ++i) {
        AeConfig config = dry_config(AE_LAYOUT_7_1);
        AeEngine *e = ae_create(&config);
        AeEvent ev = {cues[i].type, {0, 9, 0}, 1, 0};
        float *first, *late;
        double a, b;
        ae_trigger(e, &ev);
        first = render(e, AE_RATE / 2, 8);
        late = render(e, AE_RATE / 2, 8);
        a = rms(first, (size_t)AE_RATE * 4);
        b = rms(late, (size_t)AE_RATE * 4);
        CHECK(a > 0.002 && b > 0.0001, "%s sounds and continues past half a second (%.4f, %.4f)",
              cues[i].name, a, b);
        free(first);
        free(late);
        ae_destroy(e);
    }
}

/* Energy of one frequency in the first of two interleaved channels mixed down. */
static double tone_power(const float *buffer, size_t frames, int channels, double hz)
{
    double re = 0, im = 0;
    size_t n;
    int c;
    for (n = 0; n < frames; ++n) {
        double x = 0;
        const double w = 0.5 - 0.5 * cos(2.0 * PI * (double)n / (double)frames);
        for (c = 0; c < channels; ++c) x += buffer[n * (size_t)channels + (size_t)c];
        re += x * w * cos(2.0 * PI * hz * (double)n / AE_RATE);
        im += x * w * sin(2.0 * PI * hz * (double)n / AE_RATE);
    }
    return (re * re + im * im) / (double)frames;
}

static const ArcadeNote *first_note(const ArcadeSfx *cue, int channel)
{
    int i;
    for (i = 0; i < cue->note_count; ++i) {
        if (cue->notes[i].channel == channel && cue->notes[i].patch < 0xFFFE) return &cue->notes[i];
    }
    return NULL;
}

/* Numbers from tools/arcade_score/sound_harness.c, which MAME's YM writes match register for
 * register for each of these commands (runs s_p1, s_b1, s_k1). */
static void test_arcade_tables(void)
{
    static const struct {
        const ArcadeSfx *cue;
        const char *name;
        int channel, midi, priority, connection, carrier_tl;
        float end;
    } cases[] = {
        {&arcade_sfx_wall, "0x34", 6, 29, 9, 0x20, 4, 3.8433f},
        {&arcade_sfx_bar, "0x42 high", 6, 51, 5, 0x00, 2, 1.3399f},
        {&arcade_sfx_bar, "0x42 mid", 7, 47, 5, 0x00, 2, 1.3395f},
        {&arcade_sfx_bar, "0x42 low", 5, 42, 5, 0x00, 1, 1.3404f},
        {&arcade_sfx_steelie, "0x32", 5, 29, 7, 0x3B, 0, 1.9197f},
        {&arcade_sfx_fall, "0x45", 5, 83, 9, 0x2E, 11, 2.1602f},
    };
    size_t i;
    int fades = 0;
    int slides = 0;
    int n;
    puts("arcade cue tables");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const ArcadeNote *note = first_note(cases[i].cue, cases[i].channel);
        const ArcadePatch *patch;
        if (note == NULL) {
            CHECK(false, "%s has a note on channel %d", cases[i].name, cases[i].channel);
            continue;
        }
        patch = &cases[i].cue->patches[note->patch];
        CHECK(note->midi == cases[i].midi, "%s plays note %d (%d)", cases[i].name, cases[i].midi, note->midi);
        CHECK(cases[i].cue->priority == cases[i].priority, "%s has priority %d", cases[i].name, cases[i].priority);
        CHECK(patch->connection == cases[i].connection, "%s patch connection %#x (%#x)", cases[i].name,
              cases[i].connection, patch->connection);
        CHECK(patch->tl[3] == cases[i].carrier_tl, "%s carrier TL %d (%d)", cases[i].name, cases[i].carrier_tl, patch->tl[3]);
        CHECK(fabsf(cases[i].cue->end[cases[i].channel] - cases[i].end) < 0.002f, "%s holds its channel for %.3f s",
              cases[i].name, cases[i].end);
    }
    /* The arcade fades 0x42's carriers by 3 dB steps, and bends 0x45 down as it falls. */
    for (n = 0; n < arcade_sfx_bar.note_count; ++n) {
        if (arcade_sfx_bar.notes[n].patch == 0xFFFE) ++fades;
    }
    for (n = 0; n < arcade_sfx_fall.note_count; ++n) {
        if (arcade_sfx_fall.notes[n].patch == 0xFFFF) ++slides;
    }
    CHECK(fades == 21, "0x42 fades its three carriers seven steps each (%d)", fades);
    CHECK(slides > 60, "0x45 keeps its pitch slide (%d moves)", slides);
    CHECK(arcade_sfx_fall.lfo_rate == 0xC8 && arcade_sfx_fall.lfo_pmd == 13 && arcade_sfx_fall.lfo_amd == 11,
          "0x45 keeps its vibrato (rate %#x, PMD %d, AMD %d)", arcade_sfx_fall.lfo_rate,
          arcade_sfx_fall.lfo_pmd, arcade_sfx_fall.lfo_amd);
    CHECK(arcade_cue_land.events[0].reg == 0 && arcade_cue_land.events[1].value == 0x47,
          "0x5D starts POKEY channel 1 at AUDC 0x47");
    CHECK(fabsf(arcade_cue_shards.events[0].time - 0.465f) < 0.01f,
          "0x5F waits 0.47 s before it sounds (%.3f)", arcade_cue_shards.events[0].time);
    CHECK(arcade_song_holds[1].channels == 15 && arcade_song_holds[1].priority == 6,
          "Beginner's song holds channels 0 to 3 at priority 6");
    CHECK(arcade_song_holds[2].channels == 255 && arcade_song_holds[2].priority == 8,
          "Intermediate's song holds all eight at priority 8");
}

static AeEngine *cue_engine(uint32_t race, const AeVec3 *marble)
{
    AeConfig config = dry_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    AeParams p = idle_params();
    p.tonal_seed = race;
    p.marble = marble != NULL ? *marble : (AeVec3){0, 9, 0};
    ae_set_params(e, &p);
    return e;
}

static double cue_rms(AeEventType type, uint32_t race, size_t frames)
{
    AeEngine *e = cue_engine(race, NULL);
    AeEvent ev = {type, {0, 9, 0}, 1, 0};
    float *out;
    double value;
    ae_trigger(e, &ev);
    out = render(e, frames, 8);
    value = rms(out, frames * 8);
    free(out);
    ae_destroy(e);
    return value;
}

static void test_arcade_pitch(void)
{
    static const struct {
        AeEventType type;
        const char *name;
        double on, off;
    } cases[] = {
        {AE_EVENT_WALL, "0x34", 87.3, 75.0},
        {AE_EVENT_BUMPER, "0x42", 247.0, 215.0},
        {AE_EVENT_STEELIE_HIT, "0x32", 87.3, 75.0},
    };
    const size_t frames = AE_RATE / 4;
    size_t i;
    puts("arcade cue pitch");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        AeEngine *e = cue_engine(1, NULL);
        AeEvent ev = {cases[i].type, {0, 9, 0}, 1, 0};
        float *out;
        double on, off;
        ae_trigger(e, &ev);
        out = render(e, frames, 8);
        on = tone_power(out, frames, 8, cases[i].on);
        off = tone_power(out, frames, 8, cases[i].off);
        CHECK(on > off * 10.0, "%s carries its %.0f Hz partial, as MAME's does (%.2f against %.3f)",
              cases[i].name, cases[i].on, on, off);
        free(out);
        ae_destroy(e);
    }
}

static void test_arcade_retrigger(void)
{
    /* The arcade resends 0x42 every 30 Hz body along a bar: live, 931 of 1,155 gaps are one body. */
    const size_t body = AE_RATE / 30;
    const size_t bodies = 45;
    AeEngine *e = cue_engine(1, NULL);
    AeEvent bar = {AE_EVENT_BUMPER, {0, 9, 0}, 1, 0};
    float *burst = malloc(body * bodies * 8 * sizeof(float));
    double once, sustained;
    float peak = 0;
    size_t n;
    puts("arcade retrigger");
    if (burst == NULL) abort();
    once = cue_rms(AE_EVENT_BUMPER, 1, AE_RATE / 10);
    for (n = 0; n < bodies; ++n) {
        ae_trigger(e, &bar);
        ae_render(e, burst + n * body * 8, body);
    }
    for (n = 0; n < body * bodies * 8; ++n) {
        if (fabsf(burst[n]) > peak) peak = fabsf(burst[n]);
    }
    sustained = rms(burst + body * 8 * 15, body * 30 * 8);
    CHECK(peak <= 0.8911f, "a 30 Hz scrape stays under the limiter's ceiling (%.3f)", peak);
    CHECK(sustained < once * 2.0 && sustained > once * 0.5,
          "restarts replace the voice instead of stacking (%.4f against one hit %.4f)", sustained, once);
    free(burst);
    /* It rings out once the resends stop. */
    burst = render(e, AE_RATE * 2, 8);
    CHECK(rms(burst + (size_t)AE_RATE * 8 * 3 / 2, (size_t)AE_RATE * 8 / 2) < 0.002,
          "the last restart's voices end");
    free(burst);
    ae_destroy(e);
}

static void test_arcade_priority(void)
{
    const size_t frames = AE_RATE / 4;
    double alone, under_wall;
    float *out;
    AeEngine *e;
    AeEvent ev = {AE_EVENT_BUMPER, {0, 9, 0}, 1, 0};
    puts("arcade channel priority");
    /* 0x42 sounds note 51 (155.6 Hz) on channel 6, but 0x45 holds 5 and 6 at a higher
     * priority, so the harness shows that note missing. 0x34 does the same to channel 6. */
    e = cue_engine(1, NULL);
    ae_trigger(e, &ev);
    out = render(e, frames, 8);
    alone = tone_power(out, frames, 8, 155.56);
    free(out);
    ae_destroy(e);
    e = cue_engine(1, NULL);
    ev.type = AE_EVENT_FALL_START;
    ae_trigger(e, &ev);
    free(render(e, AE_RATE / 5, 8));
    ev.type = AE_EVENT_BUMPER;
    ae_trigger(e, &ev);
    out = render(e, frames, 8);
    under_wall = tone_power(out, frames, 8, 155.56);
    CHECK(alone > under_wall * 20.0, "a higher voice shuts 0x42 out of its channel (%.3f against %.4f)",
          alone, under_wall);
    free(out);
    ae_destroy(e);

    /* A kill stops 0x45; POKEY's landing cue then sounds and ends. */
    e = cue_engine(1, NULL);
    ev.type = AE_EVENT_FALL_START;
    ae_trigger(e, &ev);
    out = render(e, AE_RATE / 2, 8);
    alone = rms(out, (size_t)AE_RATE * 4);
    free(out);
    ev.type = AE_EVENT_FALL_STOP;
    ae_trigger(e, &ev);
    free(render(e, AE_RATE, 8));
    out = render(e, AE_RATE / 2, 8);
    CHECK(rms(out, (size_t)AE_RATE * 4) < alone * 0.1, "landing cuts the fall sound (%.5f against %.5f)",
          rms(out, (size_t)AE_RATE * 4), alone);
    free(out);
    ae_destroy(e);

    /* What the songs hold: Intermediate and Ultimate shut out 0x42 and 0x32; 0x34 outranks all. */
    {
        /* The goal's beacon is always there; a shut-out cue adds nothing to it. */
        const double base2 = cue_rms(AE_EVENT_CHECKPOINT, 2, AE_RATE / 4);
        const double base5 = cue_rms(AE_EVENT_CHECKPOINT, 5, AE_RATE / 4);
        const double bar2 = cue_rms(AE_EVENT_BUMPER, 2, AE_RATE / 4);
        const double steelie5 = cue_rms(AE_EVENT_STEELIE_HIT, 5, AE_RATE / 4);
        CHECK(bar2 < base2 * 1.02, "0x42 is silent in Intermediate, as in the harness (%.5f, base %.5f)", bar2, base2);
        CHECK(steelie5 < base5 * 1.02, "0x32 is silent in Ultimate, as in the harness (%.5f, base %.5f)", steelie5, base5);
    }
    CHECK(cue_rms(AE_EVENT_WALL, 2, AE_RATE / 4) > 0.003, "0x34 sounds in Intermediate, as in the harness");
    CHECK(cue_rms(AE_EVENT_BUMPER, 1, AE_RATE / 4) > 0.003, "0x42 sounds in Beginner, as in the harness");
}

static void test_arcade_position(void)
{
    const AeVec3 left = {-6, 6, 0};
    const AeVec3 right = {6, 6, 0};
    const AeEventType types[] = {AE_EVENT_WALL, AE_EVENT_BUMPER, AE_EVENT_IMPACT};
    size_t i;
    puts("arcade cue position");
    for (i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        const size_t frames = AE_RATE / 5;
        AeEngine *a = cue_engine(1, &left);
        AeEngine *b = cue_engine(1, &right);
        AeEvent ev = {types[i], {0, 9, 0}, 1, 0};
        double ea[8], eb[8];
        float *out;
        ae_trigger(a, &ev);
        ae_trigger(b, &ev);
        out = render(a, frames, 8);
        channel_energy(out, frames, 8, ea);
        free(out);
        out = render(b, frames, 8);
        channel_energy(out, frames, 8, eb);
        free(out);
        CHECK(ea[AE_CH_FL] > ea[AE_CH_FR] * 4.0 && eb[AE_CH_FR] > eb[AE_CH_FL] * 4.0,
              "cue %zu follows the marble, not the event (%.3f, %.3f)", i, ea[AE_CH_FL], eb[AE_CH_FR]);
        ae_destroy(a);
        ae_destroy(b);
    }
}

/* MAME's mix: each cue's first 100 ms by power subtraction, against the Beginner race's 0.0592. */
static void test_arcade_mix(void)
{
    static const struct {
        AeEventType type;
        const char *name;
        double arcade_ratio;
    } cases[] = {
        {AE_EVENT_WALL, "0x34", 0.94},
        {AE_EVENT_BUMPER, "0x42", 1.84},
        {AE_EVENT_STEELIE_HIT, "0x32", 1.28},
    };
    AeConfig config = ae_default_config(AE_LAYOUT_STEREO);
    AeEngine *e;
    AeParams p = idle_params();
    const size_t window = AE_RATE / 10;
    float *out;
    double score;
    double surrounds[2];
    size_t i;
    int pass;
    puts("arcade cue mix");
    config.ambience_gain = 0;
    p.tonal_seed = 1;
    p.beat = true;
    p.marble = (AeVec3){0, 9, 0};
    e = ae_create(&config);
    ae_set_params(e, &p);
    free(render(e, AE_RATE, 2));
    out = render(e, AE_RATE * 40, 2);
    score = rms(out, (size_t)AE_RATE * 80);
    free(out);
    ae_destroy(e);
    config.music_gain = 0;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        AeEvent ev = {cases[i].type, {0, 9, 0}, 1, 0};
        double level, ratio, db;
        e = ae_create(&config);
        ae_set_params(e, &p);
        ae_trigger(e, &ev);
        free(render(e, AE_RATE / 100, 2));
        out = render(e, window, 2);
        level = rms(out, window * 2);
        free(out);
        ae_destroy(e);
        ratio = level / score;
        db = 20.0 * log10(ratio / cases[i].arcade_ratio);
        printf("  info  %s against the score: %.2f, arcade %.2f (%+.1f dB)\n", cases[i].name, ratio,
               cases[i].arcade_ratio, db);
        CHECK(fabs(db) < 4.0, "%s stands over the score as in the arcade (%+.1f dB)", cases[i].name, db);
    }
    /* A long scrape doesn't push the score down: the same surrounds with or without it. */
    config = ae_default_config(AE_LAYOUT_7_1);
    config.ambience_gain = 0;
    for (pass = 0; pass < 2; ++pass) {
        const size_t body = AE_RATE / 30;
        double energy[8];
        double total = 0;
        size_t n;
        e = ae_create(&config);
        ae_set_params(e, &p);
        free(render(e, AE_RATE, 8));
        for (n = 0; n < 60; ++n) {
            AeEvent ev = {AE_EVENT_BUMPER, {0, 9, 0}, 1, 0};
            if (pass == 1) ae_trigger(e, &ev);
            out = render(e, body, 8);
            channel_energy(out, body, 8, energy);
            total += energy[AE_CH_BL] + energy[AE_CH_BR];
            free(out);
        }
        surrounds[pass] = total;
        ae_destroy(e);
    }
    CHECK(surrounds[1] > surrounds[0] * 0.8, "a scrape leaves the score's rears alone (%.3f to %.3f)",
          surrounds[0], surrounds[1]);
}

static void test_wall_axes(void)
{
    puts("wall detection");
    CHECK(audio_wall_axes(0.5f, 0.2f, -0.48f, 0.2f, true, false, true) == AUDIO_WALL_X,
          "arcade: a restored reversal is a wall, however slow");
    CHECK(audio_wall_axes(0.05f, 0, -0.05f, 0, false, false, true) == 0,
          "arcade: the sign crossing zero under steering isn't, without the restore");
    CHECK(audio_wall_axes(0.01f, 0, -0.01f, 0, true, false, true) == 0,
          "arcade: rounding around rest isn't");
    CHECK(audio_wall_axes(0, 3.0f, 0, 0, false, false, false) == AUDIO_WALL_Y,
          "other races: losing the speed on an axis is a wall");
    CHECK(audio_wall_axes(0, 3.0f, 0, 2.9f, false, false, false) == 0, "other races: drag isn't");
    CHECK(audio_wall_axes(-0.5f, 0, 0.5f, 0, false, false, false) == AUDIO_WALL_X,
          "other races: an exact reversal is a wall");
    CHECK(audio_wall_axes(-0.5f, 0, 0.1f, 0, false, false, false) == 0,
          "other races: slow steering through zero isn't");
    CHECK(audio_wall_axes(4, 4, -4, -4, true, true, true) == (AUDIO_WALL_X | AUDIO_WALL_Y),
          "both axes count as one contact");
}

static void test_determinism(void)
{
    AeConfig config = ae_default_config(AE_LAYOUT_7_1);
    AeEngine *a = ae_create(&config);
    AeEngine *b = ae_create(&config);
    AeParams p = idle_params();
    AeEvent ev = {AE_EVENT_IMPACT, {3, 9, 0}, 6, 0};
    float *x, *y;
    p.speed = 8;
    p.angular_speed = 20;
    ae_set_params(a, &p);
    ae_set_params(b, &p);
    ae_trigger(a, &ev);
    ae_trigger(b, &ev);
    x = render(a, AE_RATE, 8);
    y = render(b, AE_RATE, 8);
    puts("determinism");
    CHECK(memcmp(x, y, (size_t)AE_RATE * 8 * sizeof(float)) == 0,
          "identical inputs render identical samples");
    free(x);
    free(y);
    ae_destroy(a);
    ae_destroy(b);
}

static void test_chunking(void)
{
    AeConfig config = dry_config(AE_LAYOUT_STEREO);
    AeEngine *a = ae_create(&config);
    AeEngine *b = ae_create(&config);
    const size_t frames = 9000;
    float *x = malloc(frames * 2 * sizeof(float));
    float *y = malloc(frames * 2 * sizeof(float));
    AeEvent ev = {AE_EVENT_CHECKPOINT, {0, 9, 0}, 1, 0};
    size_t done = 0, size = 1;
    ae_trigger(a, &ev);
    ae_trigger(b, &ev);
    ae_render(a, x, frames);
    while (done < frames) {
        size_t take = frames - done < size ? frames - done : size;
        ae_render(b, y + done * 2, take);
        done += take;
        size = (size * 7 + 3) % 311 + 1;
    }
    puts("chunking");
    CHECK(memcmp(x, y, frames * 2 * sizeof(float)) == 0,
          "output doesn't depend on device buffer size");
    free(x);
    free(y);
    ae_destroy(a);
    ae_destroy(b);
}

static void test_decay(void)
{
    AeConfig config = dry_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    AeEvent ev = {AE_EVENT_FALL, {0, 9, 0}, 5, 0};
    float *start, *end;
    double loud, quiet;
    ae_trigger(e, &ev);
    start = render(e, AE_RATE / 2, 8);
    free(render(e, AE_RATE * 12, 8));
    end = render(e, AE_RATE / 2, 8);
    loud = rms(start, (size_t)AE_RATE * 4);
    quiet = rms(end, (size_t)AE_RATE * 4);
    puts("decay");
    CHECK(quiet < loud * 0.003, "reverb tail dies away (%.5f to %.7f)", loud, quiet);
    free(start);
    free(end);
    ae_destroy(e);
}

/* ITU-R BS.1770 K-weighting at 48 kHz. */
typedef struct Biquad {
    double b0, b1, b2, a1, a2, z1, z2;
} Biquad;

static double biquad_tick(Biquad *f, double x)
{
    double y = f->b0 * x + f->z1;
    f->z1 = f->b1 * x - f->a1 * y + f->z2;
    f->z2 = f->b2 * x - f->a2 * y;
    return y;
}

static double loudness_lkfs(const float *buffer, size_t frames, int channels, AeLayout layout)
{
    const size_t block = AE_RATE * 4 / 10;
    const size_t hop = AE_RATE / 10;
    const size_t max_blocks = frames / hop + 1;
    double *energy = calloc(max_blocks, sizeof(double));
    double *power = malloc(frames * sizeof(double));
    size_t n, b, count = 0;
    int c;
    double total = 0, threshold, gated = 0;
    size_t kept = 0;
    memset(power, 0, frames * sizeof(double));
    for (c = 0; c < channels; ++c) {
        Biquad shelf = {1.53512485958697, -2.69169618940638, 1.19839281085285,
                        -1.69065929318241, 0.73248077421585, 0, 0};
        Biquad high = {1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621, 0, 0};
        double weight = 1.0;
        if (layout == AE_LAYOUT_7_1 || layout == AE_LAYOUT_5_1) {
            if (c == AE_CH_LFE) continue;
            if (c >= 4) weight = 1.41;
        }
        for (n = 0; n < frames; ++n) {
            double x = biquad_tick(&high, biquad_tick(&shelf,
                           (double)buffer[n * (size_t)channels + (size_t)c]));
            power[n] += weight * x * x;
        }
    }
    for (b = 0; b + block <= frames; b += hop) {
        double sum = 0;
        for (n = b; n < b + block; ++n) sum += power[n];
        energy[count++] = sum / (double)block;
    }
    for (b = 0; b < count; ++b) {
        if (-0.691 + 10.0 * log10(energy[b] + 1e-20) > -70.0) {
            total += energy[b];
            ++kept;
        }
    }
    if (kept == 0) {
        free(energy);
        free(power);
        return -100.0;
    }
    threshold = -0.691 + 10.0 * log10(total / (double)kept) - 10.0;
    total = 0;
    for (b = 0; b < count; ++b) {
        if (-0.691 + 10.0 * log10(energy[b] + 1e-20) > threshold) {
            gated += energy[b];
            ++total;
        }
    }
    free(energy);
    free(power);
    return -0.691 + 10.0 * log10(gated / (total > 0 ? total : 1.0) + 1e-20);
}

/*
 * A scripted run: accelerate over stone, a bumper, cross ice, a jump and landing,
 * rubber, a fall, then the finish on the goal plate.
 */
static void render_scenario(AeEngine *e, float *out, size_t frames, int channels)
{
    const float step = 1.0f / 120.0f;
    const size_t step_frames = AE_RATE / 120;
    AeParams p = idle_params();
    size_t done = 0;
    int i, tick = 0;
    float lateral = 0;
    p.bumper_count = 4;
    p.tonal_seed = 3;
    while (done < frames) {
        float t = (float)tick * step;
        size_t take = frames - done < step_frames ? frames - done : step_frames;
        float next_speed;
        AeEvent ev;
        bool fire = false;

        lateral = sinf(t * 0.45f) * 6.0f;
        p.marble = (AeVec3){lateral * 0.2f, 9, 0};
        p.goal = (AeVec3){-14.0f + t * 0.3f, 34.0f - t * 0.7f, -6};
        for (i = 0; i < 4; ++i) {
            p.bumpers[i] = (AeVec3){(float)(i * 8 - 12) - lateral, 10.0f - t * 0.2f, 0};
        }
        p.material = t < 9 ? 0 : (t < 15 ? 1 : (t < 21 ? 2 : (t < 27 ? 0 : 3)));
        next_speed = t < 8 ? 2.0f + t * 1.4f : 13.0f + 4.0f * sinf(t * 0.6f);
        p.speed = next_speed;
        p.angular_speed = next_speed * 3.0f;
        p.velocity = (AeVec3){0.3f * next_speed, 0.95f * next_speed, 0};
        p.grounded = !(t > 12.0f && t < 13.1f) && !(t > 23.0f && t < 25.0f);
        p.falling = t > 23.0f && t < 25.0f;
        p.time_remaining = fmaxf(0, 34.0f - t);
        p.playing = t < 34.0f;
        p.beat = p.playing;
        p.steelie_active = true;
        p.steelie_chasing = t > 2.0f && t < 23.0f;
        p.steelie_grounded = true;
        p.steelie_speed = 8.0f;
        p.steelie = (AeVec3){-10.0f + t * 0.8f, -14.0f + t * 1.15f, 0};
        ae_set_params(e, &p);

        memset(&ev, 0, sizeof(ev));
        ev.position = p.marble;
        ev.material = p.material;
        if (tick == (int)(5.0f * 120)) { ev.type = AE_EVENT_BUMPER; ev.strength = 7; fire = true;
            ev.position = (AeVec3){6, 12, 0}; }
        if (tick == (int)(8.5f * 120)) { ev.type = AE_EVENT_CHECKPOINT; fire = true; }
        if (tick == (int)(13.1f * 120)) { ev.type = AE_EVENT_IMPACT; ev.strength = 9; fire = true; }
        if (tick == (int)(17.0f * 120)) { ev.type = AE_EVENT_IMPACT; ev.strength = 2.5f; fire = true; }
        if (tick == (int)(19.0f * 120)) { ev.type = AE_EVENT_BUMPER; ev.strength = 9; fire = true;
            ev.position = (AeVec3){-9, 3, 0}; }
        if (tick == (int)(23.0f * 120)) { ev.type = AE_EVENT_FALL; ev.strength = 1; fire = true; }
        if (tick == (int)(30.0f * 120)) { ev.type = AE_EVENT_IMPACT; ev.strength = 5; fire = true; }
        if (tick == (int)(34.0f * 120)) { ev.type = AE_EVENT_FINISH; ev.strength = 1; fire = true; }
        if (fire) ae_trigger(e, &ev);

        ae_render(e, out + done * (size_t)channels, take);
        done += take;
        ++tick;
    }
}

static void test_mix(AeLayout layout, const char *name)
{
    AeConfig config = ae_default_config(layout);
    AeEngine *e = ae_create(&config);
    const int channels = ae_layout_channels(layout);
    const size_t frames = (size_t)AE_RATE * 40;
    float *out = malloc(frames * (size_t)channels * sizeof(float));
    double lkfs, energy[8];
    float peak = 0;
    size_t i;
    int c;
    render_scenario(e, out, frames, channels);
    for (i = 0; i < frames * (size_t)channels; ++i) peak = fmaxf(peak, fabsf(out[i]));
    lkfs = loudness_lkfs(out, frames, channels, layout);
    channel_energy(out, frames, channels, energy);
    printf("  info  %s: %.1f LKFS, peak %.1f dBFS, channel RMS dB:", name, lkfs,
           20.0 * log10((double)peak));
    for (c = 0; c < channels; ++c) {
        printf(" %.0f", 10.0 * log10(energy[c] / (double)frames + 1e-12));
    }
    printf("\n");
    if (layout == AE_LAYOUT_7_1) {
        AeConfig no_music = config;
        AeEngine *a;
        no_music.music_gain = 0;
        a = ae_create(&no_music);
        render_scenario(a, out, frames, channels);
        printf("  info  race without the score: %.1f LKFS\n",
               loudness_lkfs(out, frames, channels, layout));
        ae_destroy(a);
    }
    CHECK(lkfs > -26.0 && lkfs < -22.0, "%s: gameplay loudness is within 2 dB of -24 LKFS", name);
    CHECK(peak < 0.85f, "%s: normal play leaves headroom and doesn't hit the limiter", name);
    free(out);
    ae_destroy(e);
}

static void test_performance(void)
{
    AeConfig config = ae_default_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    const size_t frames = (size_t)AE_RATE * 40;
    float *out = malloc(frames * 8 * sizeof(float));
    struct timespec a, b;
    double seconds;
    puts("performance");
    timespec_get(&a, TIME_UTC);
    render_scenario(e, out, frames, 8);
    timespec_get(&b, TIME_UTC);
    seconds = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9;
    printf("  info  40 s of 7.1 rendered in %.3f s: %.1f%% of one core\n", seconds,
           seconds / 40.0 * 100.0);
    CHECK(seconds / 40.0 < 0.25, "the engine fits comfortably in real time");
    free(out);
    ae_destroy(e);
}

static void put_u32(FILE *f, uint32_t v)
{
    unsigned char b[4] = {(unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16),
                          (unsigned char)(v >> 24)};
    fwrite(b, 1, 4, f);
}

static void put_u16(FILE *f, unsigned v)
{
    unsigned char b[2] = {(unsigned char)v, (unsigned char)(v >> 8)};
    fwrite(b, 1, 2, f);
}

static int write_wav(const char *path, const float *data, size_t frames, int channels)
{
    static const unsigned char subformat[16] = {3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa,
                                                0, 0x38, 0x9b, 0x71};
    /* WAVE channel mask: FL FR FC LFE BL BR SL SR, in the same order as SDL. */
    uint32_t mask = channels == 8 ? 0x63Fu : (channels == 6 ? 0x60Fu : 0x3u);
    uint32_t bytes = (uint32_t)(frames * (size_t)channels * sizeof(float));
    FILE *f = fopen(path, "wb");
    if (f == NULL) return 1;
    fwrite("RIFF", 1, 4, f);
    put_u32(f, 4 + 8 + 40 + 8 + bytes);
    fwrite("WAVEfmt ", 1, 8, f);
    put_u32(f, 40);
    put_u16(f, 0xFFFE);
    put_u16(f, (unsigned)channels);
    put_u32(f, AE_RATE);
    put_u32(f, (uint32_t)(AE_RATE * channels * (int)sizeof(float)));
    put_u16(f, (unsigned)channels * (unsigned)sizeof(float));
    put_u16(f, 32);
    put_u16(f, 22);
    put_u16(f, 32);
    put_u32(f, mask);
    fwrite(subformat, 1, 16, f);
    fwrite("data", 1, 4, f);
    put_u32(f, bytes);
    fwrite(data, sizeof(float), frames * (size_t)channels, f);
    fclose(f);
    return 0;
}

static AeLayout parse_layout(const char *name)
{
    if (name == NULL || strcmp(name, "7.1") == 0) return AE_LAYOUT_7_1;
    if (strcmp(name, "5.1") == 0) return AE_LAYOUT_5_1;
    if (strcmp(name, "binaural") == 0) return AE_LAYOUT_BINAURAL;
    return AE_LAYOUT_STEREO;
}

static int demo(const char *path, AeLayout layout)
{
    AeConfig config = ae_default_config(layout);
    AeEngine *e = ae_create(&config);
    const int channels = ae_layout_channels(layout);
    const size_t frames = (size_t)AE_RATE * 40;
    float *out = malloc(frames * (size_t)channels * sizeof(float));
    int result;
    render_scenario(e, out, frames, channels);
    result = write_wav(path, out, frames, channels);
    free(out);
    ae_destroy(e);
    printf("wrote %s (%d channels, 40 s)\n", path, channels);
    return result;
}

/* A bell at each speaker in order: FL, FC, FR, SR, BR, BL, SL, then a sub thump. */
static int walk(const char *path)
{
    static const float degrees[7] = {-30, 0, 30, 100, 142.5f, -142.5f, -100};
    AeConfig config = dry_config(AE_LAYOUT_7_1);
    AeEngine *e = ae_create(&config);
    const size_t gap = AE_RATE * 18 / 10;
    const size_t frames = gap * 9;
    float *out = malloc(frames * 8 * sizeof(float));
    size_t done = 0;
    int i, result;
    for (i = 0; i < 8; ++i) {
        AeEvent ev;
        memset(&ev, 0, sizeof(ev));
        if (i < 7) {
            float a = degrees[i] * PI / 180.0f;
            ev.type = AE_EVENT_CHECKPOINT;
            ev.position = (AeVec3){sinf(a) * 8.0f, cosf(a) * 8.0f, 0};
        } else {
            ev.type = AE_EVENT_BUMPER;
            ev.strength = 10;
            ev.position = (AeVec3){0, 8, 0};
        }
        ae_trigger(e, &ev);
        ae_render(e, out + done * 8, gap);
        done += gap;
    }
    ae_render(e, out + done * 8, frames - done);
    result = write_wav(path, out, frames, 8);
    free(out);
    ae_destroy(e);
    printf("wrote %s\n", path);
    return result;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "--demo") == 0) {
        return demo(argv[2], parse_layout(argc > 3 ? argv[3] : NULL));
    }
    if (argc >= 3 && strcmp(argv[1], "--walk") == 0) {
        return walk(argv[2]);
    }
    test_panner();
    test_listener_axes();
    test_placement();
    test_lfe();
    test_rolling();
    puts("stress");
    test_stress(AE_LAYOUT_7_1, "7.1");
    test_stress(AE_LAYOUT_5_1, "5.1");
    test_stress(AE_LAYOUT_STEREO, "stereo");
    test_stress(AE_LAYOUT_BINAURAL, "binaural");
    test_separation();
    test_beat();
    test_urgency();
    test_race_scores();
    test_steelie();
    test_cues();
    test_arcade_tables();
    test_arcade_pitch();
    test_arcade_retrigger();
    test_arcade_priority();
    test_arcade_position();
    test_arcade_mix();
    test_wall_axes();
    test_determinism();
    test_chunking();
    test_decay();
    puts("mix");
    test_mix(AE_LAYOUT_7_1, "7.1");
    test_mix(AE_LAYOUT_5_1, "5.1");
    test_mix(AE_LAYOUT_STEREO, "stereo");
    test_mix(AE_LAYOUT_BINAURAL, "binaural");
    test_performance();
    if (failures != 0) {
        printf("%d audio engine check(s) FAILED\n", failures);
        return 1;
    }
    puts("audio engine tests passed");
    return 0;
}
