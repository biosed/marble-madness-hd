#ifndef MARBLE_TEST_NATIVE_ARCADE_PLAYER_BODY_SAMPLER_WHITEBOX_H
#define MARBLE_TEST_NATIVE_ARCADE_PLAYER_BODY_SAMPLER_WHITEBOX_H

#include "native_arcade_player_body_transaction.h"

typedef struct NativeArcadePlayerBodySamplerProbe {
    bool exact_altered_snapshot_resample_accepted;
    bool exact_altered_snapshot_course_accepted;
    bool exact_altered_snapshot_physical_accepted;
    bool exact_altered_snapshot_physical_unchanged;
    bool exact_forged_pointer_resample_accepted;
    bool exact_forged_pointer_course_accepted;
    bool exact_forged_pointer_physical_accepted;
    bool exact_forged_pointer_physical_unchanged;
    bool repaired_copy_accepted;
    bool repaired_copy_physical_accepted;
    bool repaired_copy_physical_unchanged;
} NativeArcadePlayerBodySamplerProbe;

bool native_arcade_player_body_mutate_snapshot_stage(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch);

bool native_arcade_player_body_sampler_probe_stage(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch);

#endif
