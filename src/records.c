#include "records.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void native_records_init(NativeRecords *records)
{
    if (records == NULL) return;
    memset(records, 0, sizeof(*records));
}

static bool parse_u32(const char *s, uint32_t *out)
{
    char *end = NULL;
    unsigned long v;
    if (s == NULL || *s == '\0' || *s == '-' || isspace((unsigned char)*s)) {
        return false;
    }
    errno = 0;
    v = strtoul(s, &end, 10);
    if (errno != 0 || end == s || v > 0xfffffffful) return false;
    while (*end != '\0' && isspace((unsigned char)*end)) ++end;
    if (*end != '\0') return false;
    *out = (uint32_t)v;
    return true;
}

static bool parse_nonneg_f32(const char *s, float *out)
{
    char *end = NULL;
    float v;
    if (s == NULL || *s == '\0' || *s == '-' || isspace((unsigned char)*s)) {
        return false;
    }
    errno = 0;
    v = strtof(s, &end);
    if (errno != 0 || end == s || !isfinite(v) || v < 0.0f || v > 36000.0f) {
        return false;
    }
    while (*end != '\0' && isspace((unsigned char)*end)) ++end;
    if (*end != '\0') return false;
    *out = v;
    return true;
}

bool native_records_load(NativeRecords *records, const char *path)
{
    FILE *fp;
    char line[256];
    if (records == NULL || path == NULL || path[0] == '\0') return false;
    native_records_init(records);
    fp = fopen(path, "r");
    if (fp == NULL) return false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *eq;
        const char *val;
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (line[0] == '\0' || line[0] == '#') continue;
        eq = strchr(line, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        val = eq + 1;
        if (strcmp(line, "campaign_score") == 0) {
            uint32_t v;
            if (parse_u32(val, &v)) records->best_campaign_score = v;
        } else if (strncmp(line, "race_score_", 11) == 0 &&
                   line[11] >= '1' &&
                   line[11] <= ('0' + NATIVE_RECORDS_RACE_COUNT) &&
                   line[12] == '\0') {
            size_t idx = (size_t)(line[11] - '1');
            uint32_t v;
            if (parse_u32(val, &v)) records->best_race_score[idx] = v;
        } else if (strncmp(line, "race_time_", 10) == 0 &&
                   line[10] >= '1' &&
                   line[10] <= ('0' + NATIVE_RECORDS_RACE_COUNT) &&
                   line[11] == '\0') {
            size_t idx = (size_t)(line[10] - '1');
            float v;
            if (parse_nonneg_f32(val, &v)) records->best_race_time[idx] = v;
        }
    }
    fclose(fp);
    return true;
}

bool native_records_save(const NativeRecords *records, const char *path)
{
    char tmp_path[1024];
    FILE *fp;
    int n;
    if (records == NULL || path == NULL || path[0] == '\0') return false;
    n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    if (n < 0 || (size_t)n >= sizeof(tmp_path)) return false;
    fp = fopen(tmp_path, "w");
    if (fp == NULL) return false;
    if (fprintf(fp, "# Marble Madness: Native HD personal records\n") < 0 ||
        fprintf(fp, "campaign_score=%u\n", records->best_campaign_score) < 0) {
        fclose(fp);
        remove(tmp_path);
        return false;
    }
    for (size_t i = 0; i < NATIVE_RECORDS_RACE_COUNT; ++i) {
        if (fprintf(fp, "race_score_%zu=%u\n", i + 1u,
                    records->best_race_score[i]) < 0 ||
            fprintf(fp, "race_time_%zu=%.4f\n", i + 1u,
                    (double)records->best_race_time[i]) < 0) {
            fclose(fp);
            remove(tmp_path);
            return false;
        }
    }
    if (fclose(fp) != 0) {
        remove(tmp_path);
        return false;
    }
    if (rename(tmp_path, path) != 0) {
        /* Windows rename() fails if the destination file already exists. */
        remove(path);
        if (rename(tmp_path, path) != 0) {
            remove(tmp_path);
            return false;
        }
    }
    return true;
}

bool native_records_update_race(NativeRecords *records,
                                size_t race_index,
                                float finish_time,
                                uint32_t race_score,
                                uint32_t campaign_score,
                                bool *new_best_time,
                                bool *new_best_score)
{
    bool improved = false;
    bool best_time = false;
    bool best_score = false;

    if (records == NULL || race_index >= NATIVE_RECORDS_RACE_COUNT) {
        if (new_best_time != NULL) *new_best_time = false;
        if (new_best_score != NULL) *new_best_score = false;
        return false;
    }
    if (isfinite(finish_time) && finish_time > 0.0f &&
        (records->best_race_time[race_index] <= 0.0f ||
         finish_time < records->best_race_time[race_index])) {
        records->best_race_time[race_index] = finish_time;
        best_time = true;
        improved = true;
    }
    if (race_score > records->best_race_score[race_index]) {
        records->best_race_score[race_index] = race_score;
        best_score = true;
        improved = true;
    }
    if (campaign_score > records->best_campaign_score) {
        records->best_campaign_score = campaign_score;
        best_score = true;
        improved = true;
    }
    if (new_best_time != NULL) *new_best_time = best_time;
    if (new_best_score != NULL) *new_best_score = best_score;
    return improved;
}
