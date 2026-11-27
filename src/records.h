#ifndef MARBLE_RECORDS_H
#define MARBLE_RECORDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    NATIVE_RECORDS_RACE_COUNT = 6,
};

typedef struct NativeRecords {
    uint32_t best_campaign_score;
    uint32_t best_race_score[NATIVE_RECORDS_RACE_COUNT];
    float best_race_time[NATIVE_RECORDS_RACE_COUNT];
} NativeRecords;

void native_records_init(NativeRecords *records);
bool native_records_load(NativeRecords *records, const char *path);
bool native_records_save(const NativeRecords *records, const char *path);
bool native_records_update_race(NativeRecords *records,
                                size_t race_index,
                                float finish_time,
                                uint32_t race_score,
                                uint32_t campaign_score,
                                bool *new_best_time,
                                bool *new_best_score);

#endif
