#include "levels_arcade_preview.h"
#include "native_arcade_dispatch_tables.h"
#include "native_arcade_player_body_sampler_whitebox.h"
#include "native_arcade_player_body_transaction.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures;

#define CHECK(condition, ...)                                              \
    do {                                                                   \
        if (!(condition)) {                                                \
            fprintf(stderr, "FAIL: ");                                    \
            fprintf(stderr, __VA_ARGS__);                                  \
            fputc('\n', stderr);                                           \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

typedef struct Fixture {
    const NativeLevel *level;
    NativeCourseDynamicRuntime dynamic;
} Fixture;

typedef struct Capture {
    NativeArcadeBarrierBody entry_body;
    NativeArcadePlayerGridScratch entry;
    uint32_t same_cell_reloads;
    uint32_t crossing_reloads;
    NativeCourseDynamicRuntime *dynamic;
    NativeArcadePlayerBodyBinding *body_binding;
    bool mutate_snapshot_word;
    bool mutate_grid;
    bool mutate_binding;
    bool veto;
    uint8_t halt;
} Capture;

typedef struct BothAxisSearch {
    int32_t desired_x;
    int32_t desired_y;
    int32_t velocity_x;
    int32_t velocity_y;
    bool found;
    int32_t east_desired_x;
    int32_t east_desired_y;
    bool east_found;
} BothAxisSearch;

typedef struct PhysicalCapture {
    NativeArcadeBarrierBody injected_body;
    NativeArcadeBarrierBody entry_body;
    NativeArcadeBarrierBody exit_body;
    NativeArcadePlayerGridScratch entry_grid;
    NativeArcadePlayerGridScratch exit_grid;
    bool inject_body;
    bool pre_resample;
    bool forge_grid_tie;
    bool hold_after;
    bool continued;
} PhysicalCapture;

static bool fixture_init(Fixture *fixture, size_t level_index)
{
    NativeCourseDynamicInput input = {0};
    fixture->level = native_arcade_preview_level(level_index);
    if (fixture->level == NULL || fixture->level->course == NULL ||
        fixture->level->arcade_runtime == NULL ||
        fixture->level->arcade_runtime->dynamic == NULL) {
        return false;
    }
    input.stream_position_valid = true;
    input.stream_position = 0;
    native_course_dynamic_power_on(&fixture->dynamic);
    return native_course_dynamic_setup(
        &fixture->dynamic, fixture->level->course,
        fixture->level->arcade_runtime->dynamic, input);
}

static bool complete_stage(
    void *context, const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    Capture *capture = context;
    (void)sampler;
    if (capture != NULL) {
        capture->entry_body = scratch->body;
        capture->entry = scratch->grid;
    }
    scratch->stage_complete = true;
    return true;
}

static bool ignore_context_stage(
    void *context, const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    (void)context;
    (void)sampler;
    scratch->stage_complete = true;
    return true;
}

static bool adversarial_stage(
    void *context, const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    Capture *capture = context;
    (void)sampler;
    capture->entry_body = scratch->body;
    capture->entry = scratch->grid;
    if (capture->mutate_snapshot_word) {
        capture->dynamic->words[0] ^= UINT16_C(1);
    }
    if (capture->mutate_binding) {
        capture->body_binding->opaque[0] ^= UINT8_C(1);
    }
    if (capture->mutate_grid) ++scratch->grid.fraction_a;
    scratch->halt = capture->halt;
    scratch->stage_complete = true;
    return !capture->veto;
}

static bool cache_probe_stage(
    void *context, const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    Capture *capture = context;
    int32_t original_x = scratch->body.x;
    capture->entry_body = scratch->body;
    capture->entry = scratch->grid;
    scratch->body.x += INT32_C(0x10000);
    if (!native_arcade_player_body_external_resample(sampler, scratch)) {
        return false;
    }
    capture->same_cell_reloads = scratch->grid.cache_reload_count;
    scratch->body.x += INT32_C(0x80000);
    if (!native_arcade_player_body_external_resample(sampler, scratch)) {
        return false;
    }
    capture->crossing_reloads = scratch->grid.cache_reload_count;
    scratch->body.x = original_x;
    if (!native_arcade_player_body_external_resample(sampler, scratch)) {
        return false;
    }
    scratch->stage_complete = true;
    return true;
}

static bool physical_capture_stage(
    void *context, const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    PhysicalCapture *capture = context;
    if (capture->inject_body) {
        scratch->body = capture->injected_body;
    }
    if (capture->pre_resample &&
        !native_arcade_player_body_external_resample(sampler, scratch)) {
        return false;
    }
    if (capture->forge_grid_tie) {
        scratch->grid.fraction_a = UINT8_C(4);
        scratch->grid.fraction_b = UINT8_C(4);
    }
    capture->entry_body = scratch->body;
    capture->entry_grid = scratch->grid;
    capture->continued =
        native_arcade_player_body_physical_continuation(
            NULL, sampler, scratch);
    if (capture->continued) {
        capture->exit_body = scratch->body;
        capture->exit_grid = scratch->grid;
        if (capture->hold_after) {
            scratch->halt = NATIVE_ARCADE_PLAYER_EXTERNAL_REMOVED;
        }
    }
    return capture->continued;
}

static bool physical_then_stale_stage(
    void *context, const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    Capture *capture = context;
    if (!native_arcade_player_body_physical_continuation(
            NULL, sampler, scratch)) {
        return false;
    }
    capture->dynamic->words[0] ^= UINT16_C(1);
    return true;
}

static bool both_axis_search_stage(
    void *context, const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    BothAxisSearch *search = context;
    NativeArcadePlayerBodyExternalScratch original = *scratch;
    const NativeCourseAsset *course =
        native_arcade_player_body_sampler_course(sampler);
    const NativeCoursePatch *patch;
    uint32_t cell_a;
    uint32_t cell_b;
    if (course == NULL) return false;
    patch = &course->patches[0];
    for (cell_b = 0;
         cell_b < patch->rows && !(search->found && search->east_found);
         ++cell_b) {
        for (cell_a = 0;
             cell_a < patch->columns &&
                 !(search->found && search->east_found);
             ++cell_a) {
            const uint32_t cell_index =
                patch->cell_offset + cell_b * patch->columns + cell_a;
            const int16_t *cache;
            unsigned quadrant;
            if (course->cells[cell_index].type_id == 0) continue;
            scratch->body.x =
                (int32_t)((cell_a * 8u + 2u) << 16) + INT32_C(32768);
            scratch->body.y =
                (int32_t)((cell_b * 8u + 2u) << 16) + INT32_C(32768);
            scratch->body.z = INT32_C(16000) << 16;
            if (!native_arcade_player_body_external_resample(
                    sampler, scratch)) {
                return false;
            }
            cache = scratch->grid.cache;
            if (!search->east_found &&
                cache[NATIVE_ARCADE_GRID_E_P00] ==
                    cache[NATIVE_ARCADE_GRID_E_P01] &&
                (cache[NATIVE_ARCADE_GRID_HERE_P10] <
                     cache[NATIVE_ARCADE_GRID_E_P00] ||
                 cache[NATIVE_ARCADE_GRID_HERE_P11] <
                     cache[NATIVE_ARCADE_GRID_E_P01]) &&
                cache[NATIVE_ARCADE_GRID_E_P00] >= 16001) {
                search->east_desired_x =
                    (int32_t)((cell_a * 8u + 4u) << 16) +
                    INT32_C(32768);
                search->east_desired_y =
                    (int32_t)((cell_b * 8u + 4u) << 16) +
                    INT32_C(32768);
                search->east_found = true;
            }
            for (quadrant = 0; quadrant < 4 && !search->found;
                 ++quadrant) {
                int16_t value;
                int16_t other0;
                int16_t other1;
                int16_t other2;
                unsigned fa = quadrant == 1 || quadrant == 2 ? 6u : 2u;
                unsigned fb = quadrant < 2 ? 6u : 2u;
                if (quadrant == 0) {
                    value = cache[NATIVE_ARCADE_GRID_NW_P10];
                    other0 = cache[NATIVE_ARCADE_GRID_HERE_P01];
                    other1 = cache[NATIVE_ARCADE_GRID_W_P11];
                    other2 = cache[NATIVE_ARCADE_GRID_N_P00];
                    search->velocity_x = -1000;
                    search->velocity_y = 1000;
                } else if (quadrant == 1) {
                    value = cache[NATIVE_ARCADE_GRID_NE_P00];
                    other0 = cache[NATIVE_ARCADE_GRID_HERE_P11];
                    other1 = cache[NATIVE_ARCADE_GRID_N_P10];
                    other2 = cache[NATIVE_ARCADE_GRID_E_P01];
                    search->velocity_x = 1000;
                    search->velocity_y = 1000;
                } else if (quadrant == 2) {
                    value = cache[NATIVE_ARCADE_GRID_SE_P01];
                    other0 = cache[NATIVE_ARCADE_GRID_HERE_P10];
                    other1 = cache[NATIVE_ARCADE_GRID_E_P00];
                    other2 = cache[NATIVE_ARCADE_GRID_S_P11];
                    search->velocity_x = 1000;
                    search->velocity_y = -1000;
                } else {
                    value = cache[NATIVE_ARCADE_GRID_SW_P11];
                    other0 = cache[NATIVE_ARCADE_GRID_HERE_P00];
                    other1 = cache[NATIVE_ARCADE_GRID_S_P01];
                    other2 = cache[NATIVE_ARCADE_GRID_W_P10];
                    search->velocity_x = -1000;
                    search->velocity_y = -1000;
                }
                if (value >= 16004 && other0 < value && other1 < value &&
                    other2 < value) {
                    search->desired_x =
                        (int32_t)((cell_a * 8u + fa) << 16) +
                        INT32_C(32768);
                    search->desired_y =
                        (int32_t)((cell_b * 8u + fb) << 16) +
                        INT32_C(32768);
                    search->found = true;
                    break;
                }
            }
        }
    }
    *scratch = original;
    scratch->stage_complete = true;
    return true;
}

static NativeArcadePlayerBodyState base_state(void)
{
    NativeArcadePlayerBodyState state;
    memset(&state, 0, sizeof(state));
    state.support.state = ARCADE_SUPPORT_AIRBORNE;
    state.progress.live_layer = 3;
    state.progress.saved_layer = 3;
    return state;
}

static NativeArcadePlayerBodyStatus run(
    Fixture *fixture, const NativeArcadePlayerBodyState *state,
    NativeArcadePlayerBodyExternalStage stage, void *context,
    size_t context_size, NativeArcadePlayerBodyResult *result)
{
    NativeArcadePlayerBodyBinding binding;
    NativeArcadePlayerBodyBindingStatus status =
        native_arcade_player_body_binding_init(
            fixture->level->course, fixture->level->arcade_runtime,
            &fixture->dynamic, state, context, context_size, result,
            &binding);
    if (status == NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_RUNTIME) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_RUNTIME;
    }
    if (status == NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP) {
        return NATIVE_ARCADE_PLAYER_BODY_STORAGE_OVERLAP;
    }
    if (status != NATIVE_ARCADE_PLAYER_BODY_BINDING_OK) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING;
    }
    return native_arcade_player_body_transaction(
        &binding, state, stage, context, context_size, result);
}

static void check_authority_aliases(
    Fixture *fixture, const char *name,
    const void *authority, size_t authority_size)
{
    NativeArcadePlayerBodyState input = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyBinding binding;
    const unsigned char *bytes = authority;
    const void *positions[2];
    unsigned position;
    CHECK(authority != NULL && authority_size > 1,
          "%s authority fixture", name);
    if (authority == NULL || authority_size <= 1) return;
    positions[0] = authority;
    positions[1] = &bytes[1];
    for (position = 0; position < 2; ++position) {
        const char *kind = position == 0 ? "exact" : "+partial";
        CHECK(native_arcade_player_body_binding_init(
                  fixture->level->course,
                  fixture->level->arcade_runtime, &fixture->dynamic,
                  (const NativeArcadePlayerBodyState *)positions[position],
                  NULL, 0, &result, &binding) ==
                  NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
              "%s input/%s authority alias", kind, name);
        CHECK(native_arcade_player_body_binding_init(
                  fixture->level->course,
                  fixture->level->arcade_runtime, &fixture->dynamic,
                  &input, NULL, 0,
                  (NativeArcadePlayerBodyResult *)positions[position],
                  &binding) ==
                  NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
              "%s result/%s authority alias", kind, name);
        CHECK(native_arcade_player_body_binding_init(
                  fixture->level->course,
                  fixture->level->arcade_runtime, &fixture->dynamic,
                  &input, (void *)positions[position], 1,
                  &result, &binding) ==
                  NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
              "%s context/%s authority alias", kind, name);
        CHECK(native_arcade_player_body_binding_init(
                  fixture->level->course,
                  fixture->level->arcade_runtime, &fixture->dynamic,
                  &input, NULL, 0, &result,
                  (NativeArcadePlayerBodyBinding *)positions[position]) ==
                  NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
              "%s binding/%s authority alias", kind, name);
    }
}

static void set_terrain(NativeArcadePlayerBodyState *state,
                        const uint8_t flags[4], const int16_t edges[4],
                        uint8_t bits, const int16_t corners[4])
{
    memcpy(state->terrain.edge_flag, flags, sizeof(state->terrain.edge_flag));
    memcpy(state->terrain.edge_height, edges,
           sizeof(state->terrain.edge_height));
    state->terrain.corner_bits = bits;
    memcpy(state->terrain.corner_height, corners,
           sizeof(state->terrain.corner_height));
}

static void test_signed_grid_cache_and_persistence(Fixture *fixture)
{
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    Capture capture = {0};
    const uint8_t flags[4] = {4, 3, 2, 1};
    const int16_t edges[4] = {1, 2, 3, 4};
    const int16_t corners[4] = {5, 6, 7, 8};
    size_t i;

    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = -INT32_C(0x10000);
    state.body.y = -INT32_C(0x80000);
    state.body.z = -INT32_C(0x20000);
    set_terrain(&state, flags, edges, UINT8_C(0xff), corners);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "negative out-of-range transaction");
    CHECK(result.grid.x_word == -1 && result.grid.y_word == -8 &&
              result.grid.z_word == -2,
          "signed high words: %d %d %d", result.grid.x_word,
          result.grid.y_word, result.grid.z_word);
    CHECK(result.grid.cell_a == -1 && result.grid.cell_b == -1 &&
              result.grid.fraction_a == 7 &&
              result.grid.fraction_b == 0 && result.grid.triangle == 0,
          "negative cell/fractions/triangle");
    CHECK(result.grid.cache_reload_count == 1,
          "initial out-of-range cache reload");
    for (i = 0; i < NATIVE_ARCADE_PLAYER_GRID_CACHE_WORDS; ++i) {
        CHECK(result.grid.cache[i] == 0,
              "raw-zero/out-of-range cache[%zu]=%d", i,
              result.grid.cache[i]);
    }
    CHECK(result.state.terrain.corner_bits == 0,
          "equal zero corner tie must not select a highest corner");
    for (i = 0; i < 4; ++i) {
        CHECK(result.state.terrain.edge_flag[i] == 0,
              "inactive edge flag %zu", i);
        CHECK(result.state.terrain.edge_height[i] == edges[i] + 2,
              "inactive edge height persistence %zu", i);
        CHECK(result.state.terrain.corner_height[i] == corners[i] + 2,
              "inactive corner height persistence %zu", i);
    }

    state = base_state();
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = -INT32_C(0x40000);
    state.body.y = -INT32_C(0x40000);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "negative tie transaction");
    CHECK(result.grid.fraction_a == 4 && result.grid.fraction_b == 4 &&
              result.grid.triangle == 1,
          "FB == FA selects triangle one");

    state = base_state();
    capture = (Capture){0};
    capture.halt = NATIVE_ARCADE_PLAYER_EXTERNAL_REMOVED;
    state.support.state = ARCADE_SUPPORT_EDGE;
    state.body.x = INT32_MAX;
    state.body.y = INT32_MIN;
    state.body.z = INT32_MAX;
    state.body.velocity_x = 1;
    state.body.velocity_y = -1;
    state.body.velocity_z = 1;
    CHECK(run(fixture, &state, adversarial_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD,
          "wrapped XYZ integration capture hold");
    CHECK(capture.entry_body.x == INT32_MIN &&
              capture.entry_body.y == INT32_MAX &&
              capture.entry_body.z == INT32_MIN,
          "wrapped fixed-point XYZ integration");
}

static void test_cache_reload_contract(Fixture *fixture)
{
    static const int16_t exact_cache[NATIVE_ARCADE_PLAYER_GRID_CACHE_WORDS] = {
        [NATIVE_ARCADE_GRID_NW_P10] = 16354,
        [NATIVE_ARCADE_GRID_N_P00] = 0,
        [NATIVE_ARCADE_GRID_HERE_P01] = 0,
        [NATIVE_ARCADE_GRID_W_P11] = 16354,
        [NATIVE_ARCADE_GRID_N_P10] = 0,
        [NATIVE_ARCADE_GRID_NE_P00] = 0,
        [NATIVE_ARCADE_GRID_E_P01] = 0,
        [NATIVE_ARCADE_GRID_HERE_P11] = 0,
        [NATIVE_ARCADE_GRID_HERE_P10] = 0,
        [NATIVE_ARCADE_GRID_E_P00] = 0,
        [NATIVE_ARCADE_GRID_SE_P01] = 0,
        [NATIVE_ARCADE_GRID_S_P11] = 0,
        [NATIVE_ARCADE_GRID_W_P10] = 16356,
        [NATIVE_ARCADE_GRID_HERE_P00] = 0,
        [NATIVE_ARCADE_GRID_S_P01] = 0,
        [NATIVE_ARCADE_GRID_SW_P11] = 16356,
    };
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    Capture capture = {0};
    NativeCourseDynamicSnapshot snapshot;
    NativeCourseCornerOverlay overlay;
    NativeCourseTerrainStepEval direct_terrain;
    size_t side;
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = INT32_C(324) << 16;
    state.body.y = INT32_C(221) << 16;
    state.body.z = INT32_C(16327) << 16;
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "diverse cache probe transaction");
    {
        size_t cache_index;
        for (cache_index = 0;
             cache_index < NATIVE_ARCADE_PLAYER_GRID_CACHE_WORDS;
             ++cache_index) {
            CHECK(result.grid.cache[cache_index] == exact_cache[cache_index],
                  "exact source-ordered cache[%zu]: %d", cache_index,
                  result.grid.cache[cache_index]);
        }
    }
    CHECK(result.grid.cell_a == 40 && result.grid.cell_b == 27 &&
              result.grid.cache[NATIVE_ARCADE_GRID_HERE_P00] == 0,
          "in-range raw-zero sentinel is a literal zero cache word");
    state = base_state();
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = (INT32_C(323) << 16) + INT32_C(80385);
    state.body.y = (INT32_C(221) << 16) + INT32_C(30000) -
                   INT32_C(163958);
    state.body.z = INT32_C(16327) << 16;
    state.body.velocity_x = -INT32_C(40385);
    state.body.velocity_y = INT32_C(163958);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "X restore probe transaction");
    CHECK(result.terrain_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.post_restore_resamples == 1 &&
              result.grid.x_word == 324 && result.grid.fraction_a == 4,
          "decoded X-only restore witness");
    CHECK(native_course_dynamic_snapshot(&fixture->dynamic, &snapshot),
          "terrain equivalence snapshot");
    overlay = native_course_dynamic_snapshot_overlay_current(&snapshot);
    CHECK(native_course_terrain_step_eval(
              fixture->level->course, &overlay, 323, 221, 324, 218,
              16327, &direct_terrain),
          "direct terrain owner X witness");
    CHECK(direct_terrain.x_rule == 1 && direct_terrain.y_rule == 0 &&
              direct_terrain.corner_bits ==
                  result.state.terrain.corner_bits,
          "transaction terrain rules equal existing exact owner");
    for (side = 0; side < 4; ++side) {
        CHECK(direct_terrain.edge_flag[side] ==
                  result.state.terrain.edge_flag[side],
              "terrain helper flag composition side %zu", side);
        if (direct_terrain.edge_flag[side] != 0) {
            CHECK(direct_terrain.edge_height[side] ==
                      result.state.terrain.edge_height[side],
                  "terrain helper active height composition side %zu",
                  side);
        }
    }

    state = base_state();
    capture = (Capture){0};
    capture.halt = NATIVE_ARCADE_PLAYER_EXTERNAL_REMOVED;
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.velocity_x = INT32_MIN;
    state.body.x = ((INT32_C(323) << 16) + INT32_C(40000)) + INT32_MIN;
    state.body.y = (INT32_C(221) << 16) + INT32_C(30000);
    state.body.z = INT32_C(16327) << 16;
    CHECK(run(fixture, &state, adversarial_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD,
          "INT32_MIN reflection capture hold");
    CHECK(capture.entry_body.x == state.body.x &&
              capture.entry_body.velocity_x == INT32_MIN,
          "wrapped INT32_MIN sign transform and full-axis restore");

    state = base_state();
    state.body.x = INT32_C(38616358);
    state.body.y = INT32_C(33141718);
    state.body.z = INT32_C(1071210496);
    state.body.velocity_x = -INT32_C(85462);
    state.body.velocity_y = INT32_C(163610);
    state.body.velocity_z = -INT32_C(73728);
    CHECK(run(fixture, &state, cache_probe_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "cache reload probe transaction");
    CHECK(capture.same_cell_reloads == capture.entry.cache_reload_count,
          "same cell must not reload cache");
    CHECK(capture.crossing_reloads == capture.entry.cache_reload_count + 1,
          "cell crossing must reload cache once");
}

static void test_confinement_composition(Fixture *fixture)
{
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    ArcadePlanarBody direct = {
        INT32_C(17391083), INT32_C(27085278),
        -INT32_C(97973), INT32_C(74540),
    };
    Capture capture = {0};
    const int32_t start_x = direct.position_x;
    const int32_t start_y = direct.position_y;
    arcade_physics_integrate(&direct);
    CHECK(arcade_physics_apply_confinement(&direct, start_x, start_y),
          "direct confinement owner fixture");
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = start_x;
    state.body.y = start_y;
    state.body.z = INT32_C(17000) << 16;
    state.body.velocity_x = -INT32_C(97973);
    state.body.velocity_y = INT32_C(74540);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "transaction confinement composition");
    CHECK(result.confinement_applied &&
              result.state.body.x == direct.position_x &&
              result.state.body.y == direct.position_y &&
              result.state.body.velocity_x == direct.velocity_x &&
              result.state.body.velocity_y == direct.velocity_y,
          "transaction equals exact confinement helper");
}

static void test_a2520_witnesses(Fixture *fixture)
{
    static const uint8_t first_flags[4] = {0, 0, 0, 0};
    static const int16_t first_edges[4] = {
        -15764, 3, 16499, -16343,
    };
    static const int16_t first_corners[4] = {
        1884, 28266, 28266, 28266,
    };
    static const uint8_t second_flags[4] = {0, 2, 0, 0};
    static const int16_t second_edges[4] = {
        -32107, 5, 156, -32686,
    };
    static const int16_t second_corners[4] = {
        -14459, 11923, 11923, 11923,
    };
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyResult physical_result;
    PhysicalCapture exact_face_capture = {0};
    NativeArcadePlayerBodyStatus exact_face_status;
    Capture capture = {0};
    const int32_t high_edge_z = INT32_C(0x40000000) -
                                INT32_C(288) * INT32_C(8192);
    const NativeArcadeBarrierBody unrelated_raw_zero = {
        INT32_C(51) * (INT32_C(1) << 19) +
            INT32_C(2) * (INT32_C(1) << 16) + INT32_C(0x4321),
        INT32_C(32) * (INT32_C(1) << 19) +
            INT32_C(2) * (INT32_C(1) << 16),
        high_edge_z - INT32_C(4) * (INT32_C(1) << 16),
        INT32_MIN, INT32_C(0x2468), INT32_MIN,
        INT32_C(50) * (INT32_C(1) << 19) +
            INT32_C(6) * (INT32_C(1) << 16) + INT32_C(0x1357),
        INT32_C(32) * (INT32_C(1) << 19) +
            (INT32_C(1) << 16) + INT32_C(0x3579),
        high_edge_z - INT32_C(4) * (INT32_C(1) << 16) +
            INT32_C(0x7777),
    };

    state.body.x = INT32_C(38616358);
    state.body.y = INT32_C(33141718);
    state.body.z = INT32_C(1071210496);
    state.body.velocity_x = -INT32_C(85462);
    state.body.velocity_y = INT32_C(163610);
    state.body.velocity_z = -INT32_C(73728);
    set_terrain(&state, first_flags, first_edges, 0, first_corners);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "a2520 f2554 transaction");
    CHECK(result.grid.x_word == 587 && result.grid.y_word == 508 &&
              result.grid.z_word == 16343 && result.grid.cell_a == 73 &&
              result.grid.cell_b == 63 && result.grid.fraction_a == 3 &&
              result.grid.fraction_b == 4 && result.grid.triangle == 1,
          "a2520 f2554 sampled grid");
    CHECK(result.terrain_restore_axes == 0 &&
              result.post_restore_resamples == 0,
          "a2520 f2554 midpoint 4 must miss reflection");
    CHECK(result.state.terrain.edge_flag[1] == 2 &&
              result.state.terrain.edge_height[1] == 5,
          "a2520 f2554 retained North evidence");
    CHECK(result.state.body.velocity_y == INT32_C(154394),
          "a2520 f2554 North 0x2400 push: %d",
          result.state.body.velocity_y);
    CHECK(run(fixture, &state,
              native_arcade_player_body_physical_continuation,
              NULL, 0, &physical_result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "a2520 f2554 sealed physical continuation");
    CHECK(physical_result.terrain_restore_axes == 0 &&
              physical_result.post_restore_resamples == 0 &&
              physical_result.state.body.y == result.state.body.y &&
              physical_result.state.body.velocity_y ==
                  result.state.body.velocity_y &&
              physical_result.grid.sample_count == result.grid.sample_count,
          "a2520 f2554 raw-zero tie cannot preempt strict terrain");

    exact_face_capture.inject_body = true;
    exact_face_capture.injected_body = unrelated_raw_zero;
    exact_face_capture.injected_body.body_start_x =
        result.state.body.body_start_x;
    exact_face_capture.injected_body.body_start_y =
        result.state.body.body_start_y;
    exact_face_capture.injected_body.body_start_z =
        result.state.body.body_start_z;
    exact_face_capture.pre_resample = true;
    exact_face_capture.forge_grid_tie = true;
    exact_face_capture.hold_after = true;
    exact_face_status = run(fixture, &state, physical_capture_stage,
                            &exact_face_capture,
                            sizeof(exact_face_capture), &physical_result);
    CHECK(exact_face_status == NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD &&
              exact_face_capture.continued &&
              exact_face_capture.exit_body.x ==
                  result.state.body.body_start_x,
          "a2520 retained Y=64 authority cannot transfer to a callback-modified raw-zero body: status=%d continued=%d x=%d start=%d",
          exact_face_status, exact_face_capture.continued,
          exact_face_capture.exit_body.x, result.state.body.body_start_x);

    state = base_state();
    state.body.x = INT32_C(38530896);
    state.body.y = INT32_C(33305328);
    state.body.z = INT32_C(1071112192);
    state.body.velocity_x = -INT32_C(85462);
    state.body.velocity_y = INT32_C(154394);
    state.body.velocity_z = -INT32_C(98304);
    set_terrain(&state, second_flags, second_edges, 0, second_corners);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "a2520 f2556 transaction");
    CHECK(result.terrain_restore_axes == NATIVE_COURSE_BARRIER_AXIS_Y &&
              result.post_restore_resamples == 1,
          "a2520 f2556 Y restore and one grid-only resample");
    CHECK(result.state.body.y == INT32_C(33305328) &&
              result.grid.y_word == 508 && result.grid.fraction_b == 4,
          "a2520 f2556 full body-start Y restored");
    CHECK(result.state.terrain.edge_flag[1] == 2 &&
              result.state.terrain.edge_height[1] == 6,
          "a2520 f2556 retains pre-reflection North evidence");
    CHECK(result.state.body.velocity_y == -INT32_C(163610),
          "a2520 f2556 reflection then 0x2400 push: %d",
          result.state.body.velocity_y);
    CHECK(result.retained_terrain_provenance,
          "mixed retained-terrain/final-grid provenance marker");
    CHECK(run(fixture, &state,
              native_arcade_player_body_physical_continuation,
              NULL, 0, &physical_result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "a2520 f2556 sealed physical continuation");
    CHECK(physical_result.state.body.y == result.state.body.y &&
              physical_result.state.body.velocity_y ==
                  result.state.body.velocity_y &&
              physical_result.grid.sample_count == result.grid.sample_count,
          "a2520 f2556 physical continuation preserves reflected result");
}

static void test_physical_continuation(Fixture *fixture)
{
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyResult result_before;
    NativeArcadePlayerBodyResult beginner_reference;
    NativeArcadePlayerBodyResult beginner_physical;
    NativeArcadeBarrierProvider provider;
    NativeCourseDynamicSnapshot snapshot;
    NativeCourseCornerOverlay overlay;
    NativeArcadeBarrierResult expected;
    NativeArcadeBarrierBody raw_zero;
    NativeArcadeBarrierBody proxy;
    PhysicalCapture capture = {0};
    NativeArcadePlayerBodyStatus status;
    Fixture beginner;
    Capture stale = {0};
    const int32_t high_edge_z = INT32_C(0x40000000) -
                                INT32_C(288) * INT32_C(8192);

    CHECK(native_arcade_barrier_provider_init(
              fixture->level->course, &provider) ==
              NATIVE_ARCADE_BARRIER_OK &&
              native_course_dynamic_snapshot(&fixture->dynamic, &snapshot),
          "physical continuation reference authority");
    overlay = native_course_dynamic_snapshot_overlay_current(&snapshot);

    raw_zero = (NativeArcadeBarrierBody){
        INT32_C(51) * (INT32_C(1) << 19) +
            INT32_C(2) * (INT32_C(1) << 16) + INT32_C(0x4321),
        INT32_C(32) * (INT32_C(1) << 19) +
            INT32_C(2) * (INT32_C(1) << 16),
        high_edge_z - INT32_C(4) * (INT32_C(1) << 16),
        INT32_MIN, INT32_C(0x2468), INT32_MIN,
        INT32_C(50) * (INT32_C(1) << 19) +
            INT32_C(6) * (INT32_C(1) << 16) + INT32_C(0x1357),
        INT32_C(32) * (INT32_C(1) << 19) +
            (INT32_C(1) << 16) + INT32_C(0x3579),
        high_edge_z - INT32_C(4) * (INT32_C(1) << 16) +
            INT32_C(0x7777),
    };
    CHECK(native_arcade_barrier_resolve(
              &provider, &overlay, &raw_zero, &expected) ==
              NATIVE_ARCADE_BARRIER_OK &&
              expected.terrain_restore_axes == 0 &&
              expected.raw_zero_restore_axes ==
                  NATIVE_COURSE_BARRIER_AXIS_X &&
              expected.proxy_restore_axes == 0,
          "standalone raw-zero reference vector");

    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = raw_zero.body_start_x;
    state.body.y = raw_zero.body_start_y;
    state.body.z = raw_zero.body_start_z;
    state.grounded_z = raw_zero.body_start_z;
    capture.inject_body = true;
    capture.injected_body = raw_zero;
    capture.pre_resample = true;
    capture.forge_grid_tie = true;
    capture.hold_after = true;
    memset(&result, 0xa5, sizeof(result));
    result_before = result;
    status = run(fixture, &state, physical_capture_stage,
                 &capture, sizeof(capture), &result);
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD &&
              capture.continued,
          "sealed standalone raw-zero continuation status=%d continued=%d",
          status, capture.continued);
    CHECK(memcmp(&result, &result_before, sizeof(result)) == 0,
          "raw-zero external hold publishes no body prefix");
    CHECK(memcmp(&capture.exit_body, &expected.body,
                 sizeof(expected.body)) == 0 &&
              capture.exit_grid.sample_count ==
                  capture.entry_grid.sample_count + 1 &&
              capture.exit_grid.cache_reload_count ==
                  capture.entry_grid.cache_reload_count + 1,
          "post-terrain raw-zero equivalence and one cross-cell resample");

    memset(state.terrain.edge_flag, UINT8_C(2),
           sizeof(state.terrain.edge_flag));
    for (size_t side = 0; side < 4; ++side) {
        state.terrain.edge_height[side] = 5;
    }
    memset(&capture, 0, sizeof(capture));
    capture.inject_body = true;
    capture.injected_body = raw_zero;
    capture.forge_grid_tie = true;
    capture.hold_after = true;
    status = run(fixture, &state, physical_capture_stage,
                 &capture, sizeof(capture), &result);
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD &&
              capture.continued &&
              memcmp(&capture.exit_body, &expected.body,
                     sizeof(expected.body)) == 0,
          "caller terrain/grid bytes cannot broaden suppression status=%d continued=%d",
          status, capture.continued);

    proxy = (NativeArcadeBarrierBody){
        (INT32_C(193) << 16) | INT32_C(0xa55a),
        (INT32_C(97) << 16) | INT32_C(0x5aa5),
        (INT32_C(0x4000) << 16) | INT32_C(0xc33c),
        INT32_C(0x1111), INT32_C(0x2222), INT32_C(0x3333),
        (INT32_C(194) << 16) | INT32_C(0x1357),
        (INT32_C(98) << 16) | INT32_C(0x2468),
        (INT32_C(0x4000) << 16) | INT32_C(0x369c),
    };
    CHECK(native_arcade_barrier_resolve(
              &provider, &overlay, &proxy, &expected) ==
              NATIVE_ARCADE_BARRIER_OK &&
              expected.terrain_restore_axes == 0 &&
              expected.raw_zero_restore_axes == 0 &&
              expected.proxy_restore_axes ==
                  (NATIVE_COURSE_BARRIER_AXIS_X |
                   NATIVE_COURSE_BARRIER_AXIS_Y),
          "authored proxy endpoint reference vector");
    state = base_state();
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = proxy.body_start_x;
    state.body.y = proxy.body_start_y;
    state.body.z = proxy.body_start_z;
    state.grounded_z = proxy.body_start_z;
    memset(&capture, 0, sizeof(capture));
    capture.inject_body = true;
    capture.injected_body = proxy;
    capture.pre_resample = true;
    capture.hold_after = true;
    memset(&result, 0x5a, sizeof(result));
    result_before = result;
    CHECK(run(fixture, &state, physical_capture_stage,
              &capture, sizeof(capture), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD &&
              capture.continued,
          "sealed authored-proxy continuation");
    CHECK(memcmp(&capture.exit_body, &expected.body,
                 sizeof(expected.body)) == 0 &&
              capture.exit_grid.sample_count ==
                  capture.entry_grid.sample_count + 1 &&
              capture.exit_grid.cache_reload_count ==
                  capture.entry_grid.cache_reload_count,
          "post-terrain proxy-cap equivalence and one same-cell resample");
    CHECK(memcmp(&result, &result_before, sizeof(result)) == 0,
          "proxy external hold publishes no body prefix");

    state = base_state();
    state.body.x = INT32_C(38616358);
    state.body.y = INT32_C(33141718);
    state.body.z = INT32_C(1071210496);
    stale.dynamic = &fixture->dynamic;
    memset(&result, 0x3c, sizeof(result));
    result_before = result;
    CHECK(run(fixture, &state, physical_then_stale_stage,
              &stale, sizeof(stale), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT,
          "physical continuation detects live snapshot mutation");
    fixture->dynamic.words[0] ^= UINT16_C(1);
    CHECK(memcmp(&result, &result_before, sizeof(result)) == 0,
          "physical stale-snapshot failure publishes no prefix");

    CHECK(fixture_init(&beginner, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "Beginner physical-continuation fixture");
    state = base_state();
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = INT32_C(523) << 16;
    state.body.y = INT32_C(496) << 16;
    state.body.z = INT32_C(16220) << 16;
    state.grounded_z = state.body.z;
    CHECK(run(&beginner, &state, ignore_context_stage,
              NULL, 0, &beginner_reference) ==
              NATIVE_ARCADE_PLAYER_BODY_OK &&
              run(&beginner, &state,
                  native_arcade_player_body_physical_continuation,
                  NULL, 0, &beginner_physical) ==
              NATIVE_ARCADE_PLAYER_BODY_OK,
          "Beginner physical continuation composes");
    CHECK(memcmp(&beginner_reference.state.body,
                 &beginner_physical.state.body,
                 sizeof(beginner_reference.state.body)) == 0 &&
              beginner_reference.grid.sample_count ==
                  beginner_physical.grid.sample_count &&
              beginner_reference.grid.cache_reload_count ==
                  beginner_physical.grid.cache_reload_count,
          "Beginner post-terrain continuation is exact no-op");
}

static void test_runup_witnesses(Fixture *fixture)
{
    static const uint8_t first_flags[4] = {0, 2, 0, 0};
    static const int16_t first_edges[4] = {19807, 2, 16639, -16345};
    static const int16_t first_corners[4] = {
        19807, -19347, -19347, -19347,
    };
    static const uint8_t second_flags[4] = {0, 2, 0, 0};
    static const int16_t second_edges[4] = {3462, 3, 294, -32690};
    static const int16_t second_corners[4] = {
        3462, 29844, 29844, 29844,
    };
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    Capture capture = {0};

    state.body.x = INT32_C(38542531);
    state.body.y = INT32_C(33084122);
    state.body.z = INT32_C(1071308800);
    state.body.velocity_x = INT32_C(2803);
    state.body.velocity_y = INT32_C(260959);
    state.body.velocity_z = -INT32_C(49152);
    set_terrain(&state, first_flags, first_edges, 0, first_corners);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "runup f2641 transaction");
    CHECK(result.grid.x_word == 588 && result.grid.y_word == 508 &&
              result.grid.z_word == 16345 && result.grid.fraction_a == 4 &&
              result.grid.fraction_b == 4 && result.grid.triangle == 1,
          "runup f2641 midpoint/tie grid");
    CHECK(result.terrain_restore_axes == 0 &&
              result.state.terrain.edge_flag[1] == 2 &&
              result.state.terrain.edge_height[1] == 3 &&
              result.state.body.velocity_y == INT32_C(251743),
          "runup f2641 North 0x2400 effect");

    state = base_state();
    state.body.x = INT32_C(38545334);
    state.body.y = INT32_C(33345081);
    state.body.z = INT32_C(1071235072);
    state.body.velocity_x = INT32_C(2803);
    state.body.velocity_y = INT32_C(251743);
    state.body.velocity_z = -INT32_C(73728);
    set_terrain(&state, second_flags, second_edges, 0, second_corners);
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "runup f2643 transaction");
    CHECK(result.terrain_restore_axes == NATIVE_COURSE_BARRIER_AXIS_Y &&
              result.post_restore_resamples == 1,
          "runup f2643 Y restore");
    CHECK(result.grid.cell_a == 73 && result.grid.cell_b == 63 &&
              result.grid.y_word == 508 && result.grid.fraction_b == 4,
          "runup f2643 restored final grid/cache cell");
    CHECK(result.state.terrain.edge_flag[3] == 4 &&
              result.state.terrain.edge_height[3] == 4 &&
              result.state.body.velocity_y == -INT32_C(251743),
          "runup f2643 retained South evidence, no invented North push");
    CHECK(result.region.event == NATIVE_ARCADE_REGION_EVENT_NONE,
          "runup f2643 departure consumes restored final cell");
}

static void test_both_axis_restore(Fixture *fixture)
{
    NativeArcadePlayerBodyState search_state = base_state();
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    BothAxisSearch search = {0};
    Capture capture = {0};
    ArcadeSupportTerrain retained;
    ArcadePlanarBody expected_push;
    size_t index;
    search_state.support.state = ARCADE_SUPPORT_GROUNDED;
    search_state.body.x = -INT32_C(0x10000);
    search_state.body.y = -INT32_C(0x10000);
    CHECK(run(fixture, &search_state, both_axis_search_stage, &search,
              sizeof(search), &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "search exact production cache for both-axis corner");
    CHECK(search.found, "production corner witness for both-axis restore");
    if (!search.found) return;

    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.velocity_x = search.velocity_x;
    state.body.velocity_y = search.velocity_y;
    state.body.x = search.desired_x - state.body.velocity_x;
    state.body.y = search.desired_y - state.body.velocity_y;
    state.body.z = INT32_C(16000) << 16;
    for (index = 0; index < 4; ++index) {
        state.terrain.edge_height[index] = 17000;
        state.terrain.corner_height[index] = 17000;
    }
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "both-axis restore transaction");
    CHECK(result.terrain_restore_axes ==
              (NATIVE_COURSE_BARRIER_AXIS_X |
               NATIVE_COURSE_BARRIER_AXIS_Y) &&
              result.post_restore_resamples == 1,
          "both axes restore with exactly one grid-only resample");
    CHECK(result.state.body.x == state.body.x &&
              result.state.body.y == state.body.y,
          "both-axis full body-start position restore");
    memset(&retained, 0, sizeof(retained));
    memcpy(retained.edge_flag, result.state.terrain.edge_flag,
           sizeof(retained.edge_flag));
    memcpy(retained.edge_height, result.state.terrain.edge_height,
           sizeof(retained.edge_height));
    retained.corner_bits = result.state.terrain.corner_bits;
    memcpy(retained.corner_height, result.state.terrain.corner_height,
           sizeof(retained.corner_height));
    expected_push = (ArcadePlanarBody){
        result.state.body.x,
        result.state.body.y,
        -state.body.velocity_x,
        -state.body.velocity_y,
    };
    arcade_physics_apply_terrain_push(
        &expected_push, &retained, result.grid.x_word, result.grid.y_word);
    CHECK(result.state.body.velocity_x == expected_push.velocity_x &&
              result.state.body.velocity_y == expected_push.velocity_y,
          "retained corner/cardinal evidence composes with exact W,N,E,S,"
          "NW,NE,SE,SW push owner");

    CHECK(search.east_found,
          "production flat East edge for midpoint-four push witness");
    if (!search.east_found) return;
    state = base_state();
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.body.x = search.east_desired_x;
    state.body.y = search.east_desired_y;
    state.body.z = INT32_C(16000) << 16;
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "East midpoint-four terrain transaction");
    CHECK(result.grid.fraction_a == 4 &&
              result.terrain_restore_axes == 0 &&
              result.state.terrain.edge_flag[NATIVE_COURSE_STEP_EAST] == 2 &&
              result.state.terrain.edge_height[NATIVE_COURSE_STEP_EAST] > 0 &&
              result.state.body.velocity_x == -INT32_C(0x2400),
          "East push includes midpoint four while reflection is strict");
}

static void test_region_composition(Fixture *fixture)
{
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadeRegionResult direct;
    Capture capture = {0};
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.progress.live_layer = 0;
    state.body.x = INT32_C(527) << 16;
    state.body.y = INT32_C(444) << 16;
    state.body.z = INT32_C(17000) << 16;
    state.body.velocity_x = INT32_C(1) << 16;
    CHECK(run(fixture, &state, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "final-cell layer departure transaction");
    CHECK(result.grid.previous_cell_a == 65 &&
              result.grid.previous_cell_b == 55 &&
              result.grid.cell_a == 66 && result.grid.cell_b == 55,
          "region departure PA/PB and final A/B");
    CHECK(result.region.event == NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED &&
              result.region.record_index == 4 &&
              result.region.new_layer == 3 &&
              result.state.progress.live_layer == 3,
          "final-cell layer selection and local commit");
    CHECK(native_arcade_region_departure(
              fixture->level->arcade_runtime->tables->region, 0,
              result.grid.previous_cell_a, result.grid.previous_cell_b,
              result.grid.cell_a, result.grid.cell_b, &direct),
          "direct progress owner accepts transaction coordinates");
    CHECK(direct.event == result.region.event &&
              direct.record_index == result.region.record_index &&
              direct.old_layer == result.region.old_layer &&
              direct.new_layer == result.region.new_layer,
          "transaction region result composes with exact progress owner");
}

static void test_rollback_alias_and_snapshot(Fixture *fixture)
{
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyState finish_state;
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyResult before;
    Capture capture = {0};
    NativeArcadeRuntime crosswire;
    NativeArcadeRuntime resealed;
    NativeArcadePlayerBodyBinding body_binding;
    const NativeLevel *beginner = native_arcade_preview_level(
        NATIVE_ARCADE_PREVIEW_BEGINNER);
    const NativeCourseDynamicSidecar *sidecar =
        fixture->level->arcade_runtime->dynamic;
    const NativeCourseDynamicCornerBinding *binding;
    NativeArcadePlayerBodyState unresolved_state;
    uint16_t old_word;
    uint16_t invalid_word;
    uint32_t column;
    uint32_t row;
    uint16_t candidate;
    size_t variant;
    size_t word_index;

    state.body.x = INT32_C(38616358);
    state.body.y = INT32_C(33141718);
    state.body.z = INT32_C(1071210496);
    state.body.velocity_x = -INT32_C(85462);
    state.body.velocity_y = INT32_C(163610);
    state.body.velocity_z = -INT32_C(73728);
    memset(&result, 0xa5, sizeof(result));
    before = result;
    capture.veto = true;
    CHECK(run(fixture, &state, adversarial_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_CALLBACK_VETO,
          "callback veto status");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "callback veto rollback");

    capture = (Capture){0};
    capture.mutate_grid = true;
    CHECK(run(fixture, &state, adversarial_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_CALLBACK_INVALID,
          "unsealed callback grid mutation rejected");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "callback mutation rollback");

    CHECK(run(fixture, &state,
              native_arcade_player_body_mutate_snapshot_stage,
              NULL, 0,
              &result) == NATIVE_ARCADE_PLAYER_BODY_CALLBACK_INVALID,
          "borrowed by-value snapshot mutation rejected before dereference");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "borrowed snapshot mutation rollback");

    capture = (Capture){0};
    capture.halt = NATIVE_ARCADE_PLAYER_EXTERNAL_REMOVED;
    CHECK(run(fixture, &state, adversarial_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD,
          "early removal is enclosing-transaction HOLD");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "external removal rollback");

    finish_state = base_state();
    finish_state.support.state = ARCADE_SUPPORT_GROUNDED;
    finish_state.body.x = INT32_C(588) << 16;
    finish_state.body.y = INT32_C(511) << 16;
    finish_state.body.z = INT32_C(17000) << 16;
    finish_state.body.velocity_y = INT32_C(1) << 16;
    memset(&result, 0xa5, sizeof(result));
    before = result;
    capture = (Capture){0};
    CHECK(run(fixture, &finish_state, complete_stage, &capture,
              sizeof(capture), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_FINISH_HOLD,
          "finish/removal remains explicit enclosing HOLD");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "finish HOLD rollback");

    capture = (Capture){0};
    capture.dynamic = &fixture->dynamic;
    capture.mutate_snapshot_word = true;
    old_word = fixture->dynamic.words[0];
    CHECK(run(fixture, &state, adversarial_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT,
          "live snapshot word mutation rejected");
    fixture->dynamic.words[0] = old_word;
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "stale snapshot rollback");

    binding = &sidecar->bindings[0];
    word_index = binding->word_index;
    invalid_word = 0;
    for (candidate = 0; ; ++candidate) {
        bool matched = false;
        for (variant = 0; variant < binding->variant_count; ++variant) {
            if (sidecar->variants[binding->variant_offset + variant].raw_word ==
                candidate) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            invalid_word = candidate;
            break;
        }
        CHECK(candidate != UINT16_MAX,
              "binding must leave one unresolved raw word");
    }
    column = binding->cell_index % fixture->level->course->patches[0].columns;
    row = binding->cell_index / fixture->level->course->patches[0].columns;
    unresolved_state = base_state();
    unresolved_state.support.state = ARCADE_SUPPORT_GROUNDED;
    unresolved_state.body.x = (int32_t)((column * 8u + 4u) << 16);
    unresolved_state.body.y = (int32_t)((row * 8u + 4u) << 16);
    old_word = fixture->dynamic.words[word_index];
    fixture->dynamic.words[word_index] = invalid_word;
    memset(&result, 0xa5, sizeof(result));
    before = result;
    CHECK(run(fixture, &unresolved_state, complete_stage, &capture,
              sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_UNRESOLVED_TERRAIN,
          "unresolved dynamic overlay rejected");
    fixture->dynamic.words[word_index] = old_word;
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "unresolved overlay rollback");

    crosswire = *native_arcade_preview_level(
        NATIVE_ARCADE_PREVIEW_BEGINNER)->arcade_runtime;
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, &crosswire, &fixture->dynamic,
              &state, &capture, sizeof(capture), &result, &body_binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_RUNTIME,
          "Practice/Beginner runtime cross-wire rejected");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "cross-wire rollback");

    resealed = *fixture->level->arcade_runtime;
    resealed.dynamic = beginner->arcade_runtime->dynamic;
    resealed.dynamic_identity = resealed.dynamic->identity;
    resealed.identity = native_arcade_runtime_identity(&resealed);
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, &resealed, &fixture->dynamic,
              &state, &capture, sizeof(capture), &result, &body_binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_RUNTIME,
          "semantically resealed dynamic cross-wire rejected");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "resealed cross-wire rollback");

    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &state, NULL, 0,
              (NativeArcadePlayerBodyResult *)(void *)&state,
              &body_binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "exact input/output alias rejected");
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &state, NULL, 0,
              (NativeArcadePlayerBodyResult *)(void *)
                  ((unsigned char *)(void *)&state + 1),
              &body_binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "+partial input/output alias rejected");
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic,
              (const NativeArcadePlayerBodyState *)(const void *)
                  ((unsigned char *)(void *)&result + 1),
              NULL, 0, &result, &body_binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "-partial input/output alias rejected before dereference");
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &state, &result, 1, &result,
              &body_binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "callback context/public output alias rejected");
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &state, &capture, 65537, &result,
              &body_binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_ARGUMENT,
          "oversized callback scratch/capacity rejected before access");

    {
        struct AdjacentInputContext {
            NativeArcadePlayerBodyState input;
            unsigned char context[1];
        } adjacent;
        adjacent.input = state;
        CHECK((const unsigned char *)(const void *)adjacent.context ==
                  (const unsigned char *)(const void *)&adjacent.input +
                      sizeof(adjacent.input),
              "test fixture input/context are exactly adjacent");
        CHECK(native_arcade_player_body_binding_init(
                  fixture->level->course,
                  fixture->level->arcade_runtime, &fixture->dynamic,
                  &adjacent.input, adjacent.context,
                  sizeof(adjacent.context), &result, &body_binding) ==
                  NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
              "adjacent non-overlapping ranges bind");
        CHECK(native_arcade_player_body_transaction(
                  &body_binding, &adjacent.input, ignore_context_stage,
                  adjacent.context, sizeof(adjacent.context), &result) ==
                  NATIVE_ARCADE_PLAYER_BODY_OK,
              "adjacent non-overlapping ranges accepted");
    }
}

static void test_overlap_bound(Fixture *fixture)
{
    static unsigned char context[65536];
    NativeArcadePlayerBodyState state = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyBinding binding;
    clock_t start;
    double seconds;
    unsigned iteration;
    start = clock();
    for (iteration = 0; iteration < 64; ++iteration) {
        CHECK(native_arcade_player_body_binding_init(
                  fixture->level->course,
                  fixture->level->arcade_runtime, &fixture->dynamic,
                  &state, context, sizeof(context), &result,
                  &binding) == NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
              "large-context overlap pass %u", iteration);
    }
    seconds = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    CHECK(seconds < 5.0,
          "portable O(n+m) overlap gate exceeded bound: %.3f s", seconds);
    printf("player-body overlap gate: 64 x 64KiB in %.3f s\n", seconds);
}

static void test_authority_graph_aliases(Fixture *fixture)
{
    const NativeCourseAsset *course = fixture->level->course;
    const NativeArcadeRuntime *runtime = fixture->level->arcade_runtime;
    const NativeCourseDynamicSidecar *sidecar = runtime->dynamic;
    const NativeArcadeRaceTables *tables = runtime->tables;
    NativeArcadePlayerBodyState input = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyBinding binding;
    NativeArcadePlayerBodyBinding binding_before;
    NativeArcadeRegionTable region_before;
    NativeCourseAsset course_copy;
    NativeArcadeRuntime runtime_copy;
    NativeCourseDynamicRuntime dynamic_copy;
    struct PatchComposite {
        NativeArcadePlayerBodyBinding leading;
        NativeCoursePatch patch;
    } patch_composite;
    struct SidecarComposite {
        NativeArcadePlayerBodyResult leading;
        NativeCourseDynamicSidecar sidecar;
    } sidecar_composite;
    unsigned char *partial;
    unsigned char *adjacent;

    check_authority_aliases(fixture, "course descriptor",
                            course, sizeof(*course));
    check_authority_aliases(fixture, "course patch",
                            course->patches, sizeof(course->patches[0]));
    check_authority_aliases(fixture, "course extension",
                            course->extension, sizeof(*course->extension));
    check_authority_aliases(
        fixture, "course q32 corner backing",
        course->extension->cell_corner_deltas_q32,
        course->extension->cell_corner_delta_q32_count *
            sizeof(course->extension->cell_corner_deltas_q32[0]));
    check_authority_aliases(fixture, "runtime descriptor",
                            runtime, sizeof(*runtime));
    check_authority_aliases(fixture, "dynamic runtime",
                            &fixture->dynamic, sizeof(fixture->dynamic));
    check_authority_aliases(fixture, "dynamic sidecar",
                            sidecar, sizeof(*sidecar));
    check_authority_aliases(
        fixture, "dynamic binding backing", sidecar->bindings,
        sidecar->binding_count * sizeof(sidecar->bindings[0]));
    check_authority_aliases(fixture, "race tables",
                            tables, sizeof(*tables));
    check_authority_aliases(fixture, "region descriptor",
                            tables->region, sizeof(*tables->region));
    check_authority_aliases(fixture, "region backing",
                            tables->region->bytes,
                            tables->region->byte_count);
    check_authority_aliases(fixture, "respawn descriptor",
                            tables->respawn, sizeof(*tables->respawn));
    check_authority_aliases(fixture, "respawn backing",
                            tables->respawn->bytes,
                            tables->respawn->byte_count);
    check_authority_aliases(fixture, "dispatcher descriptor",
                            tables->dispatcher,
                            sizeof(*tables->dispatcher));
    check_authority_aliases(
        fixture, "dispatcher backing", tables->dispatcher->records,
        tables->dispatcher->record_count *
            sizeof(tables->dispatcher->records[0]));

    region_before = *tables->region;
    memset(&binding, 0xa5, sizeof(binding));
    binding_before = binding;
    CHECK(native_arcade_player_body_binding_init(
              course, runtime, &fixture->dynamic, &input, NULL, 0,
              (NativeArcadePlayerBodyResult *)(void *)tables->region,
              &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "exact result/region descriptor reproduction rejected");
    CHECK(memcmp(&binding, &binding_before, sizeof(binding)) == 0 &&
              memcmp(tables->region, &region_before,
                     sizeof(region_before)) == 0,
          "failed region alias bind changes no capability or authority");

    CHECK(course->patch_count == 1,
          "partial course-patch fixture assumes one patch");
    patch_composite.patch = course->patches[0];
    course_copy = *course;
    course_copy.patches = &patch_composite.patch;
    partial = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - sizeof(result) +
        _Alignof(NativeArcadePlayerBodyResult);
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic, &input,
              NULL, 0, (NativeArcadePlayerBodyResult *)(void *)partial,
              &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "-partial result/course-patch authority alias");

    partial = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - sizeof(input) +
        _Alignof(NativeArcadePlayerBodyState);
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic,
              (const NativeArcadePlayerBodyState *)(const void *)partial,
              NULL, 0, &result, &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "-partial input/course-patch authority alias");

    partial = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - sizeof(binding) +
        _Alignof(NativeArcadePlayerBodyBinding);
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic, &input,
              NULL, 0, &result,
              (NativeArcadePlayerBodyBinding *)(void *)partial) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "-partial binding/course-patch authority alias");

    partial = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - 1;
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic, &input,
              partial, 2, &result, &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "-partial context/course-patch authority alias");

    adjacent = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - 1;
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic, &input,
              adjacent, 1, &result, &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "authority-adjacent context is accepted");

    adjacent = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - sizeof(input);
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic,
              (const NativeArcadePlayerBodyState *)(const void *)adjacent,
              NULL, 0, &result, &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "authority-adjacent input is accepted");
    adjacent = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - sizeof(result);
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic, &input,
              NULL, 0, (NativeArcadePlayerBodyResult *)(void *)adjacent,
              &binding) == NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "authority-adjacent result is accepted");
    adjacent = (unsigned char *)(void *)&patch_composite +
        offsetof(struct PatchComposite, patch) - sizeof(binding);
    CHECK(native_arcade_player_body_binding_init(
              &course_copy, runtime, &fixture->dynamic, &input,
              NULL, 0, &result,
              (NativeArcadePlayerBodyBinding *)(void *)adjacent) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "authority-adjacent binding is accepted");

    sidecar_composite.sidecar = *sidecar;
    runtime_copy = *runtime;
    runtime_copy.dynamic = &sidecar_composite.sidecar;
    runtime_copy.dynamic_identity = sidecar_composite.sidecar.identity;
    runtime_copy.identity = native_arcade_runtime_identity(&runtime_copy);
    dynamic_copy = fixture->dynamic;
    dynamic_copy.sidecar = &sidecar_composite.sidecar;
    dynamic_copy.sidecar_identity = sidecar_composite.sidecar.identity;
    partial = (unsigned char *)(void *)&sidecar_composite +
        offsetof(struct SidecarComposite, sidecar) - sizeof(result) +
        _Alignof(NativeArcadePlayerBodyResult);
    CHECK(native_arcade_player_body_binding_init(
              course, &runtime_copy, &dynamic_copy, &input, NULL, 0,
              (NativeArcadePlayerBodyResult *)(void *)partial,
              &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP,
          "-partial result/dynamic-sidecar authority alias");
}

static void test_binding_adversaries(Fixture *fixture)
{
    NativeArcadePlayerBodyState input = base_state();
    NativeArcadePlayerBodyState other_input = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyResult other_result;
    NativeArcadePlayerBodyResult before;
    NativeArcadePlayerBodyBinding binding;
    NativeArcadePlayerBodyBinding binding_before;
    NativeArcadePlayerBodyBinding copied;
    NativeCourseDynamicProgram
        programs[NATIVE_COURSE_DYNAMIC_MAX_OWNERS];
    NativeCourseDynamicSidecar sidecar;
    NativeArcadeRuntime runtime;
    NativeCourseDynamicRuntime dynamic;
    Capture capture = {0};
    Capture other_context = {0};
    NativeArcadePlayerBodySamplerProbe sampler_probe = {0};
    size_t old_owner_count;

    memset(&result, 0xa5, sizeof(result));
    before = result;
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &input, &capture, sizeof(capture),
              &result, &binding) == NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "valid sealed binding setup");
    copied = binding;
    CHECK(native_arcade_player_body_transaction(
              &copied, &input, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "copied/rebound capability rejected");
    binding_before = binding;
    CHECK(native_arcade_player_body_transaction(
              &binding, &input, complete_stage, &capture, sizeof(capture),
              (NativeArcadePlayerBodyResult *)(void *)binding.opaque) ==
              NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "result redirection into opaque handle rejected");
    CHECK(memcmp(&binding, &binding_before, sizeof(binding)) == 0,
          "redirected result leaves opaque handle unchanged");
    CHECK(native_arcade_player_body_transaction(
              &binding, &other_input, complete_stage, &capture,
              sizeof(capture), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "input slot rebound rejected");
    CHECK(native_arcade_player_body_transaction(
              &binding, &input, complete_stage, &capture, sizeof(capture),
              &other_result) == NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "result slot rebound rejected");
    CHECK(native_arcade_player_body_transaction(
              &binding, &input, complete_stage, &other_context,
              sizeof(other_context), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "context slot rebound rejected");

    binding.opaque[0] ^= UINT8_C(1);
    CHECK(native_arcade_player_body_transaction(
              &binding, &input, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "opaque capability byte corruption rejected");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "forged binding result rollback");

    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &input, &capture, sizeof(capture),
              &result, &binding) == NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "binding reseal after forgery");
    old_owner_count = fixture->dynamic.owner_count;
    fixture->dynamic.owner_count = old_owner_count + 1;
    CHECK(native_arcade_player_body_transaction(
              &binding, &input, complete_stage, &capture, sizeof(capture),
              &result) == NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "stale dynamic owner shape rejected");
    fixture->dynamic.owner_count = old_owner_count;

    capture = (Capture){0};
    capture.body_binding = &binding;
    capture.mutate_binding = true;
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &input, &capture, sizeof(capture),
              &result, &binding) == NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "callback-mutation binding setup");
    CHECK(native_arcade_player_body_transaction(
              &binding, &input, adversarial_stage, &capture,
              sizeof(capture), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "callback capability mutation rejected");
    CHECK(memcmp(&result, &before, sizeof(result)) == 0,
          "callback capability mutation result rollback");

    CHECK(run(fixture, &input,
              native_arcade_player_body_sampler_probe_stage,
              &sampler_probe, sizeof(sampler_probe), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_OK,
          "forged sampler probe transaction");
    CHECK(!sampler_probe.exact_altered_snapshot_resample_accepted &&
              !sampler_probe.exact_altered_snapshot_course_accepted &&
              !sampler_probe.exact_altered_snapshot_physical_accepted &&
              sampler_probe.exact_altered_snapshot_physical_unchanged &&
              !sampler_probe.exact_forged_pointer_resample_accepted &&
              !sampler_probe.exact_forged_pointer_course_accepted &&
              !sampler_probe.exact_forged_pointer_physical_accepted &&
              sampler_probe.exact_forged_pointer_physical_unchanged &&
              !sampler_probe.repaired_copy_accepted &&
              !sampler_probe.repaired_copy_physical_accepted &&
              sampler_probe.repaired_copy_physical_unchanged,
          "exact active sampler, physical provenance and copies rejected");

    CHECK(fixture->level->arcade_runtime->dynamic->program_count <=
              NATIVE_COURSE_DYNAMIC_MAX_OWNERS,
          "nested-shape fixture program capacity");
    memcpy(programs,
           fixture->level->arcade_runtime->dynamic->programs,
           fixture->level->arcade_runtime->dynamic->program_count *
               sizeof(programs[0]));
    sidecar = *fixture->level->arcade_runtime->dynamic;
    sidecar.programs = programs;
    sidecar.identity = native_course_dynamic_sidecar_hash(&sidecar);
    runtime = *fixture->level->arcade_runtime;
    runtime.dynamic = &sidecar;
    runtime.dynamic_identity = sidecar.identity;
    runtime.identity = native_arcade_runtime_identity(&runtime);
    dynamic = fixture->dynamic;
    dynamic.sidecar = &sidecar;
    dynamic.sidecar_identity = sidecar.identity;
    capture = (Capture){0};
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, &runtime, &dynamic, &input,
              &capture, sizeof(capture), &result, &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "nested-shape mutation binding setup");
    programs[0].state_count = SIZE_MAX;
    CHECK(native_arcade_player_body_transaction(
              &binding, &input, complete_stage, &capture,
              sizeof(capture), &result) ==
              NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING,
          "forged nested count rejected before traversal");
}

static void test_graph_overflow(Fixture *fixture)
{
    enum { STATE_COUNT = 60 };
    NativeCourseDynamicStatePatch states[STATE_COUNT];
    NativeCourseDynamicProgram program;
    NativeCourseDynamicSidecar sidecar;
    NativeArcadeRuntime runtime;
    NativeCourseDynamicRuntime dynamic;
    NativeArcadePlayerBodyState input = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyBinding binding;
    size_t index;

    CHECK(fixture->level->arcade_runtime->dynamic->program_count != 0,
          "graph-overflow source program");
    program = fixture->level->arcade_runtime->dynamic->programs[0];
    for (index = 0; index < STATE_COUNT; ++index) {
        states[index] = program.states[0];
    }
    program.states = states;
    program.state_count = STATE_COUNT;
    sidecar = *fixture->level->arcade_runtime->dynamic;
    sidecar.programs = &program;
    sidecar.program_count = 1;
    sidecar.identity = native_course_dynamic_sidecar_hash(&sidecar);
    runtime = *fixture->level->arcade_runtime;
    runtime.dynamic = &sidecar;
    runtime.dynamic_identity = sidecar.identity;
    runtime.identity = native_arcade_runtime_identity(&runtime);
    dynamic = fixture->dynamic;
    dynamic.sidecar = &sidecar;
    dynamic.sidecar_identity = sidecar.identity;
    dynamic.owner_count = 1;
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, &runtime, &dynamic, &input,
              NULL, 0, &result, &binding) ==
              NATIVE_ARCADE_PLAYER_BODY_BINDING_GRAPH_OVERFLOW,
          "validated oversized authority graph fails closed");
}

static void test_body_hot_path_bound(Fixture *fixture)
{
    enum { ITERATIONS = 1000 };
    NativeArcadePlayerBodyState input = base_state();
    NativeArcadePlayerBodyResult result;
    NativeArcadePlayerBodyBinding binding;
    Capture capture = {0};
    NativeArcadePlayerBodyStatus status = NATIVE_ARCADE_PLAYER_BODY_OK;
    clock_t start;
    double ordinary_seconds;
    double resample_seconds;
    double physical_seconds;
    unsigned iteration;

    input.body.x = INT32_C(38616358);
    input.body.y = INT32_C(33141718);
    input.body.z = INT32_C(1071210496);
    CHECK(native_arcade_player_body_binding_init(
              fixture->level->course, fixture->level->arcade_runtime,
              &fixture->dynamic, &input, &capture, sizeof(capture),
              &result, &binding) == NATIVE_ARCADE_PLAYER_BODY_BINDING_OK,
          "hot-path persistent binding setup");
    start = clock();
    for (iteration = 0; iteration < ITERATIONS; ++iteration) {
        status = native_arcade_player_body_transaction(
            &binding, &input, complete_stage, &capture,
            sizeof(capture), &result);
        if (status != NATIVE_ARCADE_PLAYER_BODY_OK) break;
    }
    ordinary_seconds = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_OK &&
              iteration == ITERATIONS,
          "ordinary hot-path benchmark completed");
    CHECK(ordinary_seconds < 0.0833,
          "ordinary body hot path exceeds 1%% frame: %.6f s",
          ordinary_seconds);

    start = clock();
    for (iteration = 0; iteration < ITERATIONS; ++iteration) {
        status = native_arcade_player_body_transaction(
            &binding, &input, cache_probe_stage, &capture,
            sizeof(capture), &result);
        if (status != NATIVE_ARCADE_PLAYER_BODY_OK) break;
    }
    resample_seconds = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_OK &&
              iteration == ITERATIONS,
          "callback-resample hot-path benchmark completed");
    CHECK(resample_seconds < 0.0833,
          "callback-resample body hot path exceeds 1%% frame: %.6f s",
          resample_seconds);
    start = clock();
    for (iteration = 0; iteration < ITERATIONS; ++iteration) {
        status = native_arcade_player_body_transaction(
            &binding, &input,
            native_arcade_player_body_physical_continuation,
            &capture, sizeof(capture), &result);
        if (status != NATIVE_ARCADE_PLAYER_BODY_OK) break;
    }
    physical_seconds = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_OK &&
              iteration == ITERATIONS,
          "physical-continuation hot-path benchmark completed");
    CHECK(physical_seconds < 0.0833,
          "physical continuation exceeds 1%% frame: %.6f s",
          physical_seconds);
    printf("player-body hot path: ordinary %.2f us, callback-resample %.2f us, physical %.2f us\n",
           ordinary_seconds * 1000000.0 / (double)ITERATIONS,
           resample_seconds * 1000000.0 / (double)ITERATIONS,
           physical_seconds * 1000000.0 / (double)ITERATIONS);
}

int main(void)
{
    Fixture fixture;
    CHECK(fixture_init(&fixture, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "Practice dynamic fixture setup");
    if (failures == 0) {
        test_signed_grid_cache_and_persistence(&fixture);
        test_confinement_composition(&fixture);
        test_cache_reload_contract(&fixture);
        test_a2520_witnesses(&fixture);
        test_physical_continuation(&fixture);
        test_runup_witnesses(&fixture);
        test_both_axis_restore(&fixture);
        test_region_composition(&fixture);
        test_rollback_alias_and_snapshot(&fixture);
        test_authority_graph_aliases(&fixture);
        test_binding_adversaries(&fixture);
        test_graph_overflow(&fixture);
        test_body_hot_path_bound(&fixture);
        test_overlap_bound(&fixture);
    }
    if (failures != 0) {
        fprintf(stderr, "%d player-body transaction test(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade player-body transaction tests passed");
    return 0;
}
