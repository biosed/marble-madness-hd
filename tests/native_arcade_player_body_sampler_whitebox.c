#include "native_arcade_player_body_sampler_whitebox.h"
#include "native_arcade_player_body_transaction_private.h"

#include <string.h>

bool native_arcade_player_body_mutate_snapshot_stage(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    NativeCourseDynamicSnapshot *snapshot;
    (void)context;
    snapshot = (NativeCourseDynamicSnapshot *)(void *)sampler->snapshot;
    snapshot->words[0] ^= UINT16_C(1);
    scratch->stage_complete = true;
    return true;
}
bool native_arcade_player_body_sampler_probe_stage(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    NativeArcadePlayerBodySamplerProbe *probe = context;
    NativeCourseDynamicSnapshot forged_snapshot = *sampler->snapshot;
    NativeArcadePlayerBodySampler forged = *sampler;
    NativeArcadePlayerBodySampler *exact_sampler =
        (NativeArcadePlayerBodySampler *)(void *)sampler;
    NativeCourseDynamicSnapshot *exact_snapshot =
        (NativeCourseDynamicSnapshot *)(void *)sampler->snapshot;
    const NativeCourseDynamicSnapshot *original_snapshot = sampler->snapshot;
    NativeArcadePlayerBodyExternalScratch physical = *scratch;
    NativeArcadePlayerBodyExternalScratch physical_before;

    exact_snapshot->words[0] ^= UINT16_C(1);
    probe->exact_altered_snapshot_resample_accepted =
        native_arcade_player_body_external_resample(sampler, scratch);
    probe->exact_altered_snapshot_course_accepted =
        native_arcade_player_body_sampler_course(sampler) != NULL;
    physical_before = physical;
    probe->exact_altered_snapshot_physical_accepted =
        native_arcade_player_body_physical_continuation(
            NULL, sampler, &physical);
    probe->exact_altered_snapshot_physical_unchanged =
        memcmp(&physical, &physical_before, sizeof(physical)) == 0;
    exact_snapshot->words[0] ^= UINT16_C(1);

    forged_snapshot.words[0] ^= UINT16_C(1);
    exact_sampler->snapshot = &forged_snapshot;
    probe->exact_forged_pointer_resample_accepted =
        native_arcade_player_body_external_resample(sampler, scratch);
    probe->exact_forged_pointer_course_accepted =
        native_arcade_player_body_sampler_course(sampler) != NULL;
    physical = *scratch;
    physical_before = physical;
    probe->exact_forged_pointer_physical_accepted =
        native_arcade_player_body_physical_continuation(
            NULL, sampler, &physical);
    probe->exact_forged_pointer_physical_unchanged =
        memcmp(&physical, &physical_before, sizeof(physical)) == 0;
    exact_sampler->snapshot = original_snapshot;

    forged.self = &forged;
    forged.snapshot = &forged_snapshot;
    probe->repaired_copy_accepted =
        native_arcade_player_body_external_resample(&forged, scratch);
    physical = *scratch;
    physical_before = physical;
    probe->repaired_copy_physical_accepted =
        native_arcade_player_body_physical_continuation(
            NULL, &forged, &physical);
    probe->repaired_copy_physical_unchanged =
        memcmp(&physical, &physical_before, sizeof(physical)) == 0;
    scratch->stage_complete = true;
    return true;
}
