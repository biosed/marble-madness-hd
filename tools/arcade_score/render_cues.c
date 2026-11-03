/* Renders each collision cue to a WAV for listening and measuring. Reads no ROM.
 *
 *   cc -O2 -std=c11 -Isrc tools/arcade_score/render_cues.c src/audio_engine.c -lm -o render_cues
 *   ./render_cues OUT_DIR
 */
#include "audio_engine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Cue {
    const char *name;
    AeEventType type;
    float seconds;
} Cue;

static void put32(FILE *f, unsigned v)
{
    fputc((int)(v & 255), f);
    fputc((int)(v >> 8 & 255), f);
    fputc((int)(v >> 16 & 255), f);
    fputc((int)(v >> 24 & 255), f);
}

static void put16(FILE *f, unsigned v)
{
    fputc((int)(v & 255), f);
    fputc((int)(v >> 8 & 255), f);
}

static int save(const char *dir, const char *name, const float *pcm, size_t frames)
{
    char path[1024];
    FILE *f;
    size_t i;
    snprintf(path, sizeof(path), "%s/%s.wav", dir, name);
    f = fopen(path, "wb");
    if (f == NULL) return 1;
    fwrite("RIFF", 1, 4, f);
    put32(f, 36u + (unsigned)frames * 4u);
    fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16);
    put16(f, 1);
    put16(f, 2);
    put32(f, AE_RATE);
    put32(f, AE_RATE * 4u);
    put16(f, 4);
    put16(f, 16);
    fwrite("data", 1, 4, f);
    put32(f, (unsigned)frames * 4u);
    for (i = 0; i < frames * 2; ++i) {
        float v = pcm[i] * 32767.0f;
        if (v > 32767.0f) v = 32767.0f;
        if (v < -32767.0f) v = -32767.0f;
        put16(f, (unsigned)(int)v & 0xFFFFu);
    }
    fclose(f);
    printf("%s\n", path);
    return 0;
}

static AeParams params(uint32_t race, bool race_on)
{
    AeParams p;
    memset(&p, 0, sizeof(p));
    p.marble.front = 9;
    p.time_remaining = 60;
    p.grounded = true;
    p.tonal_seed = race;
    p.playing = race_on;
    p.beat = race_on;
    return p;
}

static AeEngine *engine(bool with_score, uint32_t race)
{
    AeConfig config = ae_default_config(AE_LAYOUT_STEREO);
    AeEngine *e;
    AeParams p = params(race, with_score);
    config.ambience_gain = 0;
    if (!with_score) config.music_gain = 0;
    e = ae_create(&config);
    if (e != NULL) ae_set_params(e, &p);
    return e;
}

int main(int argc, char **argv)
{
    static const Cue cues[] = {
        {"wall_0x34", AE_EVENT_WALL, 4.0f},
        {"bar_0x42", AE_EVENT_BUMPER, 1.6f},
        {"steelie_0x32", AE_EVENT_STEELIE_HIT, 2.2f},
        {"fall_0x45", AE_EVENT_FALL_START, 2.8f},
        {"land_0x46_0x5D", AE_EVENT_IMPACT, 0.6f},
        {"shatter_0x38_0x5F", AE_EVENT_SHATTER, 2.6f},
        {"crash_0x3D", AE_EVENT_FALL, 2.0f},
        {"reform_0x3C", AE_EVENT_RESPAWN, 1.6f},
    };
    const AeEvent at_marble = {AE_EVENT_WALL, {0, 9, 0}, 1, 0};
    size_t i, n;
    if (argc != 2) {
        fprintf(stderr, "usage: %s OUT_DIR\n", argv[0]);
        return 2;
    }
    for (i = 0; i < sizeof(cues) / sizeof(cues[0]); ++i) {
        const size_t frames = (size_t)(cues[i].seconds * (float)AE_RATE);
        float *pcm = malloc(frames * 2 * sizeof(float));
        AeEngine *e = engine(false, 1);
        AeEvent ev = at_marble;
        if (pcm == NULL || e == NULL) return 1;
        ev.type = cues[i].type;
        ae_trigger(e, &ev);
        ae_render(e, pcm, frames);
        if (save(argv[1], cues[i].name, pcm, frames)) return 1;
        ae_destroy(e);
        free(pcm);
    }
    /* The arcade's own scrape: 0x42 resent every physics body along a bar (p1 f1285..f1321). */
    {
        const size_t body = AE_RATE / 30;
        const size_t bodies = 48;
        float *pcm = malloc(body * bodies * 2 * sizeof(float));
        AeEngine *e = engine(false, 1);
        AeEvent ev = at_marble;
        if (pcm == NULL || e == NULL) return 1;
        ev.type = AE_EVENT_BUMPER;
        for (n = 0; n < bodies; ++n) {
            if (n < 24) ae_trigger(e, &ev);
            ae_render(e, pcm + n * body * 2, body);
        }
        if (save(argv[1], "bar_scrape_0x42_30hz", pcm, body * bodies)) return 1;
        ae_destroy(e);
        free(pcm);
    }
    /* All of them in order over the Beginner score, to judge the mix. */
    {
        const size_t second = AE_RATE;
        const size_t total = 24;
        float *pcm = malloc(second * total * 2 * sizeof(float));
        AeEngine *e = engine(true, 1);
        if (pcm == NULL || e == NULL) return 1;
        for (n = 0; n < total; ++n) {
            AeEvent ev = at_marble;
            if (n >= 3 && (n - 3) / 2 < sizeof(cues) / sizeof(cues[0]) && (n - 3) % 2 == 0) {
                ev.type = cues[(n - 3) / 2].type;
                ae_trigger(e, &ev);
            }
            ae_render(e, pcm + n * second * 2, second);
        }
        if (save(argv[1], "all_over_beginner_score", pcm, second * total)) return 1;
        ae_destroy(e);
        free(pcm);
    }
    return 0;
}
