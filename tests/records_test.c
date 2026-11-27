#include "records.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    NativeRecords recs;
    NativeRecords loaded;
    const char *path = "build/test_records_tmp.txt";
    bool new_time = false;
    bool new_score = false;

    native_records_init(&recs);
    assert(recs.best_campaign_score == 0u);
    for (size_t i = 0; i < NATIVE_RECORDS_RACE_COUNT; ++i) {
        assert(recs.best_race_score[i] == 0u);
        assert(recs.best_race_time[i] == 0.0f);
    }

    assert(!native_records_load(&loaded, "build/nonexistent_records_999.txt"));

    assert(native_records_update_race(
        &recs, 2u, 37.25f, 38000u, 82000u, &new_time, &new_score));
    assert(new_time && new_score);
    assert(fabsf(recs.best_race_time[2] - 37.25f) < 1e-4f);
    assert(recs.best_race_score[2] == 38000u);
    assert(recs.best_campaign_score == 82000u);

    /* Slower time and lower scores must not overwrite existing records. */
    assert(!native_records_update_race(
        &recs, 2u, 42.10f, 31000u, 70000u, &new_time, &new_score));
    assert(!new_time && !new_score);
    assert(fabsf(recs.best_race_time[2] - 37.25f) < 1e-4f);
    assert(recs.best_race_score[2] == 38000u);
    assert(recs.best_campaign_score == 82000u);

    /* Faster time only triggers time improvement while keeping best score. */
    assert(native_records_update_race(
        &recs, 2u, 34.50f, 35000u, 79000u, &new_time, &new_score));
    assert(new_time && !new_score);
    assert(fabsf(recs.best_race_time[2] - 34.50f) < 1e-4f);
    assert(recs.best_race_score[2] == 38000u);

    assert(native_records_save(&recs, path));
    /* Second save exercises overwrite path (including Windows rename fallback). */
    assert(native_records_save(&recs, path));
    assert(native_records_load(&loaded, path));
    assert(loaded.best_campaign_score == 82000u);
    assert(loaded.best_race_score[2] == 38000u);
    assert(fabsf(loaded.best_race_time[2] - 34.50f) < 1e-3f);

    /* Malformed lines must be ignored safely without corrupting valid values. */
    {
        FILE *fp = fopen(path, "w");
        assert(fp != NULL);
        fprintf(fp,
                "campaign_score=-99\n"
                "race_score_1=12000\n"
                "race_time_1=nan\n"
                "race_score_9=999\n"
                "garbage_line\n"
                "race_time_6=29.1250\n");
        fclose(fp);
    }
    assert(native_records_load(&loaded, path));
    assert(loaded.best_campaign_score == 0u);
    assert(loaded.best_race_score[0] == 12000u);
    assert(loaded.best_race_time[0] == 0.0f);
    assert(fabsf(loaded.best_race_time[5] - 29.125f) < 1e-4f);

    remove(path);
    printf("records tests passed\n");
    return 0;
}
