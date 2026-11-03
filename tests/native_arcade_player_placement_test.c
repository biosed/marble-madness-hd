#include "levels_arcade_preview.h"
#include "native_arcade_dispatch_tables.h"
#include "native_arcade_player_placement.h"
#include "native_arcade_runtime.h"
#include "native_course_dynamic.h"

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;

enum {
    RELEASE_BENCHMARK_ITERATIONS = 256,
};

#ifndef RELEASE_PLAYER_BODY_BUDGET_NS
#define RELEASE_PLAYER_BODY_BUDGET_NS UINT64_C(70000)
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || \
    __has_feature(undefined_behavior_sanitizer)
#define PLACEMENT_TEST_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) && !defined(PLACEMENT_TEST_SANITIZED)
#define PLACEMENT_TEST_SANITIZED 1
#endif

#define CHECK(condition, ...)                                                \
    do {                                                                     \
        if (!(condition)) {                                                  \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);            \
            fprintf(stderr, __VA_ARGS__);                                    \
            fputc('\n', stderr);                                             \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

typedef struct CourseFixture {
    const NativeLevel *level;
    const NativeArcadeRespawnTable *table;
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicSnapshot snapshot;
    NativeCourseCornerOverlay overlay;
} CourseFixture;

typedef struct PlayerFixture {
    NativeArcadeBody body;
    NativeArcadePlayerLifecycle lifecycle;
    NativeArcadeProgress progress;
    NativeArcadePlayerPlacementState placement;
    NativeArcadeOccupancySnapshot occupancy;
} PlayerFixture;

static bool course_fixture(CourseFixture *fixture, size_t index)
{
    NativeCourseDynamicInput input = {0};
    memset(fixture, 0, sizeof(*fixture));
    fixture->level = native_arcade_preview_level(index);
    fixture->table = index == NATIVE_ARCADE_PREVIEW_PRACTICE
                         ? &native_arcade_respawn_practice
                         : &native_arcade_respawn_beginner;
    if (fixture->level == NULL || fixture->level->course == NULL ||
        fixture->level->arcade_runtime == NULL ||
        fixture->level->arcade_runtime->dynamic == NULL) {
        return false;
    }
    input.stream_position_valid = true;
    native_course_dynamic_power_on(&fixture->runtime);
    if (!native_course_dynamic_setup(
            &fixture->runtime, fixture->level->course,
            fixture->level->arcade_runtime->dynamic, input) ||
        !native_course_dynamic_snapshot(
            &fixture->runtime, &fixture->snapshot)) {
        return false;
    }
    fixture->overlay =
        native_course_dynamic_snapshot_overlay_current(&fixture->snapshot);
    return true;
}

static int32_t position_word(int16_t word)
{
    uint32_t bits = (uint32_t)(uint16_t)word << 16;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static int16_t high_word(int32_t value)
{
    uint16_t bits = (uint16_t)((uint32_t)value >> 16);
    return bits <= (uint16_t)INT16_MAX
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int16_t word_from_bits(uint16_t bits)
{
    return bits <= (uint16_t)INT16_MAX
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int32_t arithmetic_half(int32_t value)
{
    return value >= 0 ? value / 2 : -((-value + 1) / 2);
}

static uint32_t expected_projection(const NativeArcadeBody *body,
                                    int16_t scroll_axis)
{
    int16_t x = high_word(body->x);
    int16_t y = high_word(body->y);
    int16_t z = high_word(body->z);
    uint16_t cross = (uint16_t)y - (uint16_t)x + UINT16_C(0x88);
    uint16_t progress = (uint16_t)scroll_axis + (uint16_t)z +
                        UINT16_C(0x54) -
                        (uint16_t)arithmetic_half((int32_t)x + (int32_t)y);
    return (uint32_t)cross << 16 | progress;
}

static void init_occupancy(NativeArcadeOccupancySnapshot *occupancy,
                           int16_t self_x, int16_t self_y)
{
    memset(occupancy, 0, sizeof(*occupancy));
    occupancy->player_count = 1;
    occupancy->players[0].present = true;
    occupancy->players[0].word_x = self_x;
    occupancy->players[0].word_y = self_y;
}

static void player_fixture(PlayerFixture *fixture,
                           uint8_t saved_layer,
                           int16_t saved_cell_x,
                           int16_t saved_cell_y)
{
    size_t index;
    memset(fixture, 0, sizeof(*fixture));
    fixture->body.active = NATIVE_ARCADE_BODY_LIVE;
    fixture->body.index = 0;
    fixture->body.state = NATIVE_ARCADE_MARBLE_NORMAL;
    fixture->body.layer = 3;
    fixture->body.support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    fixture->body.counter_57 = 0x64;
    fixture->body.x = position_word(3);
    fixture->body.y = position_word(5);
    fixture->body.z = INT32_C(0x11223344);
    fixture->body.velocity_x = INT32_C(0x12345678);
    fixture->body.velocity_y = -INT32_C(0x1234567);
    fixture->body.velocity_z = INT32_C(0x7654321);
    fixture->body.previous_x = INT32_C(0x01020304);
    fixture->body.previous_y = INT32_C(0x05060708);
    fixture->body.previous_z = INT32_C(0x11121314);
    fixture->body.last_ground_z = INT32_C(0x21222324);
    fixture->body.counter_56 = 7;
    fixture->body.surface_tag = 0x2f;
    native_arcade_player_lifecycle_init(&fixture->lifecycle);
    fixture->lifecycle.fatal_selector_20 = -321;
    fixture->lifecycle.hold_22 = UINT32_C(0x77777777);
    fixture->lifecycle.hold_26 = UINT32_C(0x88888888);
    fixture->lifecycle.animation =
        NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP;
    fixture->lifecycle.animation_cursor = 4;
    fixture->lifecycle.animation_tick = 17;
    fixture->lifecycle.animation_rate = 9;
    fixture->progress.live_layer = fixture->body.layer;
    fixture->progress.saved_layer = saved_layer;
    fixture->progress.saved_cell_x = saved_cell_x;
    fixture->progress.saved_cell_y = saved_cell_y;
    fixture->progress.saved_z_q16 = INT32_C(0x31415926);
    fixture->placement.projection_cross_1e = 1234;
    fixture->placement.orientation_ca = 0x55;
    fixture->placement.placement_counter_d2 = 17;
    for (index = 0; index < NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES;
         ++index) {
        fixture->placement.orientation_74[index] = (int16_t)(100 + index);
        fixture->placement.orientation_84[index] = (int16_t)(200 + index);
        fixture->placement.orientation_94[index] = (int16_t)(300 + index);
    }
    init_occupancy(&fixture->occupancy, 3, 5);
}

typedef struct LayerEffectProbe {
    unsigned calls;
    uint8_t expected_body_state;
    uint8_t expected_animation;
    uint16_t expected_counter;
    uint8_t expected_race;
    uint64_t expected_runtime_identity;
    uint64_t expected_tables_identity;
    bool check_binding;
    bool fail;
} LayerEffectProbe;

typedef struct MutatingLayerEffectProbe {
    LayerEffectProbe probe;
    NativeArcadeBody *live_body;
} MutatingLayerEffectProbe;

typedef struct AliasingLayerEffectProbe {
    LayerEffectProbe probe;
    void *target;
    bool callback_result;
} AliasingLayerEffectProbe;

static bool layer_effect_probe(
    void *context,
    const NativeArcadePlayerPlacementPreparedView *prepared)
{
    LayerEffectProbe *probe = context;
    ++probe->calls;
    CHECK(prepared != NULL && prepared->requires_layer_side_effect &&
              prepared->target_valid && prepared->target != NULL,
          "layer side effect receives a placement prefix");
    if (prepared == NULL) return false;
    CHECK(prepared->body->state == probe->expected_body_state &&
              prepared->lifecycle->animation == probe->expected_animation &&
              prepared->state->placement_counter_d2 ==
                  probe->expected_counter,
          "cue/$5A/state4/$D2 tail is not published before FUN_13966");
    CHECK(prepared->body->layer == prepared->progress->live_layer &&
              prepared->body->layer == prepared->target->layer,
          "side effect sees the prepared placed layer");
    if (probe->check_binding) {
        CHECK(prepared->runtime_race == probe->expected_race &&
                  prepared->runtime_identity ==
                      probe->expected_runtime_identity &&
                  prepared->tables_identity == probe->expected_tables_identity,
              "side effect sees sealed runtime race/table binding evidence");
    }
    return !probe->fail;
}

static bool mutating_layer_effect_probe(
    void *context,
    const NativeArcadePlayerPlacementPreparedView *prepared)
{
    MutatingLayerEffectProbe *mutating = context;
    bool result = layer_effect_probe(&mutating->probe, prepared);
    ++mutating->live_body->x;
    return result;
}

static bool aliasing_layer_effect_probe(
    void *context,
    const NativeArcadePlayerPlacementPreparedView *prepared)
{
    AliasingLayerEffectProbe *aliasing = context;
    unsigned char *bytes = aliasing->target;
    bool boundary_ok = layer_effect_probe(&aliasing->probe, prepared);
    bytes[0] ^= UINT8_C(0x5A);
    return boundary_ok && aliasing->callback_result;
}

static bool bind_plan(NativeArcadePlayerPlacementPlan *plan,
                      const CourseFixture *course,
                      PlayerFixture *player,
                      NativeArcadePlayerPlacementResult *result,
                      void *layer_context,
                      size_t layer_context_size)
{
    native_arcade_player_placement_plan_init(plan);
    return native_arcade_player_placement_plan_bind(
        plan, course->level->course, course->level->arcade_runtime,
        &course->runtime, &player->body, &player->lifecycle,
        &player->progress, &player->placement, &player->occupancy,
        result, layer_context, layer_context_size);
}

static bool commit_mode4(PlayerFixture *player,
                         const CourseFixture *course,
                         int16_t scroll_axis,
                         NativeArcadePlayerPlacementResult *result)
{
    PlayerFixture before = *player;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPreparedView view;
    LayerEffectProbe probe = {
        .expected_body_state = player->body.state,
        .expected_animation = player->lifecycle.animation,
        .expected_counter = player->placement.placement_counter_d2,
        .expected_race = course->level->arcade_runtime->race,
        .expected_runtime_identity =
            course->level->arcade_runtime->identity,
        .expected_tables_identity =
            course->level->arcade_runtime->tables_identity,
        .check_binding = true,
    };
    if (!bind_plan(&plan, course, player, result, &probe, sizeof(probe)) ||
        !native_arcade_player_place_mode4_prepare(
            &player->body, &player->lifecycle, &player->progress,
            &player->placement, course->level->course,
            course->level->arcade_runtime, &course->runtime,
            &player->occupancy, scroll_axis, &plan)) {
        return false;
    }
    CHECK(memcmp(player, &before, sizeof(*player)) == 0,
          "prepare leaves every public player input unchanged");
    CHECK(native_arcade_player_placement_plan_view(&plan, &view) &&
              view.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED &&
              view.requires_layer_side_effect &&
              view.runtime_race ==
                  course->level->arcade_runtime->race &&
              view.runtime_identity ==
                  course->level->arcade_runtime->identity &&
              view.tables_identity ==
                  course->level->arcade_runtime->tables_identity,
          "prepared initial placement requires the exact seam");
    if (!native_arcade_player_placement_finalize(
            &plan, &player->body, &player->lifecycle, &player->progress,
            &player->placement, layer_effect_probe, &probe, result)) {
        return false;
    }
    CHECK(probe.calls == 1, "initial placement runs one layer side effect");
    CHECK(!native_arcade_player_placement_plan_view(&plan, &view),
          "successful finalization consumes the plan");
    return true;
}

static bool commit_hold_body(PlayerFixture *player,
                             const CourseFixture *course,
                             int16_t scroll_axis,
                             NativeArcadePlayerPlacementResult *result)
{
    PlayerFixture before = *player;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPreparedView view;
    LayerEffectProbe probe = {
        .expected_body_state = player->body.state,
        .expected_animation = player->lifecycle.animation,
        .expected_counter = player->placement.placement_counter_d2,
    };
    NativeArcadePlayerPlacementLayerSideEffect effect = NULL;
    void *effect_context = NULL;
    if (!bind_plan(&plan, course, player, result, &probe, sizeof(probe)) ||
        !native_arcade_player_placement_hold_prepare(
            &player->body, &player->lifecycle, &player->progress,
            &player->placement, course->level->course,
            course->level->arcade_runtime, &course->runtime,
            &player->occupancy, scroll_axis, &plan) ||
        !native_arcade_player_placement_plan_view(&plan, &view)) {
        return false;
    }
    CHECK(memcmp(player, &before, sizeof(*player)) == 0,
          "hold prepare leaves every public player input unchanged");
    if (view.requires_layer_side_effect) {
        effect = layer_effect_probe;
        effect_context = &probe;
    }
    if (!native_arcade_player_placement_finalize(
            &plan, &player->body, &player->lifecycle, &player->progress,
            &player->placement, effect, effect_context, result)) {
        return false;
    }
    CHECK(probe.calls == (view.requires_layer_side_effect ? 1u : 0u),
          "only an occupied retry crosses the layer-effect seam");
    return true;
}

static void expect_prepare_failure(
    PlayerFixture *player,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    int16_t scroll_axis,
    const char *label)
{
    PlayerFixture before = *player;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan before_plan;
    LayerEffectProbe layer_context = {0};
    NativeArcadePlayerPlacementResult result;
    (void)scroll_axis;
    memset(&plan, 0x96, sizeof(plan));
    before_plan = plan;
    CHECK(!native_arcade_player_placement_plan_bind(
              &plan, course, runtime, dynamic_runtime,
              &player->body, &player->lifecycle, &player->progress,
              &player->placement, &player->occupancy, &result,
              &layer_context, sizeof(layer_context)),
          "%s rejects authority binding", label);
    CHECK(memcmp(player, &before, sizeof(*player)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "%s rolls back player and pending plan", label);
}

static void first_query(const NativeArcadeRespawnTable *table,
                        uint8_t *layer, int16_t *x, int16_t *y)
{
    *x = table->bytes[0];
    *y = table->bytes[1];
    *layer = table->bytes[2];
}

static void check_orientation_reset(
    const NativeArcadePlayerPlacementState *state)
{
    static const int16_t a[8] = {
        4096, 4096, 0, -4096, -8192, -4096, 0, 8192,
    };
    static const int16_t b[8] = {
        4096, -4096, -8192, -4096, 0, 4096, 8192, 0,
    };
    size_t index;
    CHECK(state->orientation_ca == 0, "$CA reset");
    for (index = 0; index < 8; ++index) {
        CHECK(state->orientation_74[index] == a[index] &&
                  state->orientation_84[index] == b[index] &&
                  state->orientation_94[index] == 0,
              "orientation reset sample %zu", index);
    }
}

static void test_normal_placement(size_t index)
{
    CourseFixture course;
    PlayerFixture player;
    NativeArcadePlayerPlacementResult result;
    NativeArcadeProgress old_progress;
    NativeArcadeBody old_body;
    uint8_t layer = 0;
    int16_t x = 0;
    int16_t y = 0;
    int32_t expected_floor = INT32_C(0x76543210);
    uint32_t old_projection;
    uint32_t next_projection;
    int16_t scroll = index == NATIVE_ARCADE_PREVIEW_PRACTICE
                         ? -16144
                         : -16152;

    CHECK(course_fixture(&course, index), "course fixture %zu", index);
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    old_progress = player.progress;
    old_body = player.body;
    old_projection =
        (uint32_t)(uint16_t)player.placement.projection_cross_1e << 16 |
        (uint16_t)player.lifecycle.fatal_selector_20;
    CHECK(commit_mode4(&player, &course, scroll, &result),
          "normal mode-4 placement %zu", index);
    CHECK(result.target_valid &&
              result.target.source == NATIVE_ARCADE_RESPAWN_NEAREST &&
              result.cue == NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY &&
              result.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED,
          "normal selection/cue %zu", index);
    CHECK(native_course_arcade_floor_z(
              course.level->course, &course.overlay,
              result.target.word_x, result.target.word_y, &expected_floor) &&
              player.body.x == result.target.position_x &&
              player.body.y == result.target.position_y &&
              player.body.z == expected_floor,
          "normal exact target/floor %zu", index);
    CHECK(player.body.velocity_x == 0 && player.body.velocity_y == 0 &&
              player.body.velocity_z == 0 && player.body.counter_56 == 0 &&
              player.body.support == NATIVE_ARCADE_SUPPORT_GROUNDED &&
              player.body.surface_tag == 0 &&
              player.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING,
          "normal field reset %zu", index);
    CHECK(player.body.previous_x == old_body.previous_x &&
              player.body.previous_y == old_body.previous_y &&
              player.body.previous_z == old_body.previous_z &&
              player.body.last_ground_z == old_body.last_ground_z &&
              player.body.active == old_body.active,
          "saved/body-start fields preserved %zu", index);
    CHECK(player.progress.live_layer == result.target.layer &&
              player.body.layer == result.target.layer &&
              player.progress.saved_layer == old_progress.saved_layer &&
              player.progress.saved_cell_x == old_progress.saved_cell_x &&
              player.progress.saved_cell_y == old_progress.saved_cell_y &&
              player.progress.saved_z_q16 == old_progress.saved_z_q16,
          "only live layer changes %zu", index);
    CHECK(player.lifecycle.animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_NONE &&
              player.lifecycle.animation_cursor == 0 &&
              player.lifecycle.animation_tick == 17 &&
              player.lifecycle.animation_rate == 9 &&
              !player.lifecycle.recovery_active,
          "animation pointer-only reset %zu", index);
    next_projection = expected_projection(&player.body, scroll);
    CHECK(((uint32_t)(uint16_t)player.placement.projection_cross_1e << 16 |
           (uint16_t)player.lifecycle.fatal_selector_20) == next_projection &&
              player.lifecycle.hold_22 == old_projection &&
              player.lifecycle.hold_26 == 0,
          "projection refresh and history order %zu", index);
    CHECK(player.placement.placement_counter_d2 == 18,
          "placement counter increments %zu", index);
    check_orientation_reset(&player.placement);
}

static void test_verify12_uj_0_20_runtime_witness(void)
{
    CourseFixture course;
    PlayerFixture player;
    NativeArcadePlayerPlacementResult result;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "verify12 uj_0_20 Practice fixture");

    /* native_arcade_respawn_fixture.h records the MAME pre-fall selector
     * state at frame 2534 as (67,57,L3).  verify12's tp2 replay reports the
     * resulting arcade target as (66.5,57.5,-36), while the old live native
     * path reached (62.67,56.33,-25.7). */
    player_fixture(&player, 3, 67, 57);
    CHECK(commit_mode4(&player, &course, -16144, &result),
          "verify12 uj_0_20 runtime-bound placement");
    CHECK(result.target.source == NATIVE_ARCADE_RESPAWN_NEAREST &&
              result.target.word_x == 532 && result.target.word_y == 460 &&
              result.target.layer == 3 &&
              native_arcade_player_placement_target_matches_table(
                  course.level->arcade_runtime->tables->respawn,
                  &result.target),
          "verify12 uj_0_20 selects the exact canonical table record");
    CHECK(player.body.x == position_word(532) &&
              player.body.y == position_word(460) &&
              player.body.z == INT32_C(0x3fdc0000),
          "verify12 uj_0_20 target words/z are %d,%d,%d",
          player.body.x, player.body.y, player.body.z);
}

static void test_fallback_source_and_state6(void)
{
    CourseFixture course;
    PlayerFixture player;
    NativeArcadePlayerPlacementResult result;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "fallback/state-6 course fixture");

    /* Practice has no layer-1 checkpoint, so the canonical reverse walk
     * publishes the last free layer-0 record as an explicit fallback. */
    player_fixture(&player, 1, 0, 0);
    CHECK(commit_mode4(&player, &course, -16144, &result) &&
              result.target_valid &&
              result.target.source == NATIVE_ARCADE_RESPAWN_FALLBACK &&
              result.target.layer == 0 &&
              native_arcade_player_placement_target_matches_table(
                  course.level->arcade_runtime->tables->respawn,
                  &result.target),
          "fallback source remains distinguishable from nearest/failure");

    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    player.body.state = NATIVE_ARCADE_MARBLE_STATE_6;
    player.body.active = NATIVE_ARCADE_BODY_LIVE;
    CHECK(commit_mode4(&player, &course, -16144, &result) &&
              player.body.active == NATIVE_ARCADE_BODY_STATE_3 &&
              player.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING,
          "state 6 performs its exact active-byte transition before state 4");
}

static void test_projection_equality_and_wrap(void)
{
    CourseFixture course;
    PlayerFixture probe;
    PlayerFixture player;
    NativeArcadePlayerPlacementResult result;
    uint8_t layer;
    int16_t x;
    int16_t y;
    uint32_t projection;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "projection course fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&probe, layer, x, y);
    CHECK(commit_mode4(&probe, &course, -16144, &result),
          "projection discovery placement");
    projection = expected_projection(&probe.body, -16144);

    player_fixture(&player, layer, x, y);
    player.placement.projection_cross_1e =
        word_from_bits((uint16_t)(projection >> 16));
    player.lifecycle.fatal_selector_20 =
        word_from_bits((uint16_t)projection);
    player.lifecycle.hold_22 = UINT32_C(0xDEADBEEF);
    player.lifecycle.hold_26 = UINT32_C(0xCAFEBABE);
    player.placement.placement_counter_d2 = UINT16_MAX;
    CHECK(commit_mode4(&player, &course, -16144, &result),
          "equal projection placement");
    CHECK(((uint32_t)(uint16_t)player.placement.projection_cross_1e << 16 |
           (uint16_t)player.lifecycle.fatal_selector_20) == projection &&
              player.lifecycle.hold_22 == 0 &&
              player.lifecycle.hold_26 == 0,
          "equal current projection does not shift cleared history");
    CHECK(player.placement.placement_counter_d2 == 0,
          "$D2 wraps as a word");
}

static NativeArcadeOccupancySlot *other_slot(
    NativeArcadeOccupancySnapshot *snapshot, size_t index)
{
    if (index == 0) return &snapshot->players[1];
    if (index <= 2) return &snapshot->steelies[index - 1];
    return &snapshot->slinkies[index - 3];
}

static bool saturation_witness(
    const NativeArcadeRespawnTable *table,
    size_t expected_count,
    NativeArcadeProgress *progress,
    NativeArcadeOccupancySnapshot *snapshot)
{
    size_t records = table->byte_count / 4 - 1;
    size_t record;

    for (record = 0; record < records; ++record) {
        const uint8_t *bytes = table->bytes + record * 4;
        NativeArcadeRespawnQuery query;
        NativeArcadeRespawnOccupancy view;
        NativeArcadeRespawnTarget target;
        size_t count;

        if (bytes[2] == 0) continue;
        query.saved_cell_x = bytes[0];
        query.saved_cell_y = bytes[1];
        query.saved_layer = bytes[2];
        memset(snapshot, 0, sizeof(*snapshot));
        snapshot->player_count = 2;
        snapshot->players[0].present = true;
        for (count = 0; count <= 7; ++count) {
            if (!native_arcade_occupancy_respawn_view(snapshot, 0, &view) ||
                !native_arcade_respawn_select(
                    table->bytes, table->byte_count, &query, &view,
                    &target)) {
                return false;
            }
            if (target.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE) {
                if (count != expected_count) break;
                progress->saved_cell_x = query.saved_cell_x;
                progress->saved_cell_y = query.saved_cell_y;
                progress->saved_layer = query.saved_layer;
                return true;
            }
            if (count == 7) break;
            other_slot(snapshot, count)->present = true;
            other_slot(snapshot, count)->word_x = target.word_x;
            other_slot(snapshot, count)->word_y = target.word_y;
        }
    }
    return false;
}

static void check_total_failure(size_t index, bool saturated)
{
    CourseFixture course;
    PlayerFixture player;
    NativeArcadePlayerPlacementResult result;
    size_t expected = index == NATIVE_ARCADE_PREVIEW_PRACTICE ? 6 : 7;

    CHECK(course_fixture(&course, index), "total-failure course %zu", index);
    player_fixture(&player, UINT8_C(0xFF), 77, 88);
    if (saturated) {
        CHECK(saturation_witness(course.table, expected, &player.progress,
                                 &player.occupancy),
              "canonical normal-layer saturation witness %zu", index);
        player.progress.live_layer = player.body.layer;
        CHECK(player.progress.saved_layer != UINT8_C(0xFF),
              "saturation uses an ordinary saved layer %zu", index);
    }
    CHECK(commit_mode4(&player, &course, -16000, &result),
          "decoded total failure succeeds %zu/%d", index, saturated);
    CHECK(result.target.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE &&
              result.target.record_index == -1 &&
              result.target.position_x == 0 && result.target.position_y == 0 &&
              result.target.word_x == 0 && result.target.word_y == 0 &&
              result.target.layer == UINT8_C(0xFF) &&
              native_arcade_player_placement_target_matches_table(
                  course.level->arcade_runtime->tables->respawn,
                  &result.target),
          "total-failure target value %zu/%d", index, saturated);
    CHECK(player.body.x == 0 && player.body.y == 0 && player.body.z == 0 &&
              player.body.layer == UINT8_C(0xFF) &&
              player.progress.live_layer == UINT8_C(0xFF) &&
              result.cue == NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY,
          "total-failure placement consequence %zu/%d", index, saturated);
}

static bool poison_dynamic_words(NativeCourseDynamicRuntime *runtime)
{
    size_t word;
    for (word = 0; word < NATIVE_COURSE_DYNAMIC_WORD_COUNT; ++word) {
        uint32_t candidate;
        bool found = false;
        for (candidate = 0; candidate <= UINT16_MAX; ++candidate) {
            size_t binding_index;
            bool used = false;
            for (binding_index = 0;
                 binding_index < runtime->sidecar->binding_count;
                 ++binding_index) {
                const NativeCourseDynamicCornerBinding *binding =
                    &runtime->sidecar->bindings[binding_index];
                size_t variant_index;
                if (binding->word_index != word) continue;
                for (variant_index = 0;
                     variant_index < binding->variant_count;
                     ++variant_index) {
                    if (runtime->sidecar->variants[
                            binding->variant_offset + variant_index]
                            .raw_word == (uint16_t)candidate) {
                        used = true;
                        break;
                    }
                }
                if (used) break;
            }
            if (!used) {
                runtime->words[word] = (uint16_t)candidate;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

static bool dynamic_respawn_query(
    const CourseFixture *course,
    uint8_t *layer, int16_t *x, int16_t *y)
{
    const NativeCoursePatch *patch = &course->level->course->patches[0];
    size_t record_count = course->table->byte_count /
                          NATIVE_ARCADE_RESPAWN_RECORD_BYTES - 1;
    size_t record_index;
    for (record_index = 0; record_index < record_count; ++record_index) {
        const uint8_t *record = course->table->bytes +
            record_index * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
        uint32_t cell_index = (uint32_t)record[1] * patch->columns +
                              record[0];
        size_t binding_index;
        for (binding_index = 0;
             binding_index < course->runtime.sidecar->binding_count;
             ++binding_index) {
            const NativeCourseDynamicCornerBinding *binding =
                &course->runtime.sidecar->bindings[binding_index];
            if (binding->patch_id == patch->id &&
                binding->cell_index == cell_index) {
                *x = record[0];
                *y = record[1];
                *layer = record[2];
                return true;
            }
        }
    }
    return false;
}

static void test_floor_failure_rollback(void)
{
    CourseFixture course;
    PlayerFixture player;
    PlayerFixture before;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult result_before;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan plan_before;
    LayerEffectProbe probe;
    uint8_t layer = 0;
    int16_t x = 0;
    int16_t y = 0;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "rollback course fixture");
    CHECK(dynamic_respawn_query(&course, &layer, &x, &y),
          "a Beginner checkpoint consumes a dynamic corner");
    player_fixture(&player, layer, x, y);
    CHECK(poison_dynamic_words(&course.runtime),
          "construct unresolved runtime-owned dynamic words");
    memset(&result, 0xA5, sizeof(result));
    result_before = result;
    before = player;
    CHECK(bind_plan(&plan, &course, &player, &result, &probe, sizeof(probe)),
          "bind unresolved-floor plan");
    plan_before = plan;
    CHECK(!native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16152, &plan),
          "unresolved normal placement fails");
    CHECK(memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0 &&
              memcmp(&plan, &plan_before, sizeof(plan)) == 0,
          "unresolved floor publishes no value or result prefix");

    player_fixture(&player, UINT8_C(0xFF), 1, 1);
    probe = (LayerEffectProbe){
        .expected_body_state = player.body.state,
        .expected_animation = player.lifecycle.animation,
        .expected_counter = player.placement.placement_counter_d2,
    };
    CHECK(native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16152, &plan) &&
              native_arcade_player_placement_finalize(
                  &plan, &player.body, &player.lifecycle, &player.progress,
                  &player.placement, layer_effect_probe, &probe, &result) &&
              result.target.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE &&
              player.body.z == 0,
          "decoded total failure is distinct from unresolved course corners");

}

static void test_runtime_binding_adversarial(void)
{
    CourseFixture practice;
    CourseFixture beginner;
    PlayerFixture player;
    NativeCourseDynamicRuntime forged_dynamic;
    NativeCourseAsset malformed;
    uint8_t respawn_bytes[240];
    NativeArcadeRespawnTable respawn;
    NativeArcadeRaceTables tables;
    NativeArcadeRuntime runtime;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&practice, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "runtime-binding Practice fixture");
    CHECK(course_fixture(&beginner, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "runtime-binding Beginner fixture");
    CHECK(practice.table == practice.level->arcade_runtime->tables->respawn &&
              beginner.table ==
                  beginner.level->arcade_runtime->tables->respawn,
          "fixtures derive respawn authority from each runtime binding");
    first_query(practice.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);

    expect_prepare_failure(
        &player, practice.level->course, beginner.level->arcade_runtime,
        &practice.runtime, -16144,
        "Practice course/Beginner runtime cross-wire");
    expect_prepare_failure(
        &player, beginner.level->course, practice.level->arcade_runtime,
        &beginner.runtime, -16144,
        "Beginner course/Practice runtime cross-wire");
    expect_prepare_failure(
        &player, practice.level->course, practice.level->arcade_runtime,
        NULL, -16144, "NULL dynamic-runtime owner");

    player_fixture(&player, UINT8_C(0xFF), 1, 1);
    expect_prepare_failure(
        &player, practice.level->course, practice.level->arcade_runtime,
        NULL, -16144, "TOTAL_FAILURE with NULL dynamic-runtime owner");
    expect_prepare_failure(
        &player, practice.level->course, beginner.level->arcade_runtime,
        &practice.runtime, -16144,
        "TOTAL_FAILURE with cross-wired runtime infrastructure");
    player_fixture(&player, layer, x, y);

    forged_dynamic = practice.runtime;
    forged_dynamic.sidecar = beginner.level->arcade_runtime->dynamic;
    forged_dynamic.sidecar_identity =
        beginner.level->arcade_runtime->dynamic_identity;
    expect_prepare_failure(
        &player, practice.level->course, practice.level->arcade_runtime,
        &forged_dynamic, -16144,
        "forged dynamic owner with Beginner sidecar");
    forged_dynamic = practice.runtime;
    forged_dynamic.sidecar_identity ^= UINT64_C(1);
    expect_prepare_failure(
        &player, practice.level->course, practice.level->arcade_runtime,
        &forged_dynamic, -16144,
        "forged dynamic owner identity token");

    malformed = *practice.level->course;
    malformed.version_major = 0;
    expect_prepare_failure(
        &player, &malformed, practice.level->arcade_runtime,
        &practice.runtime, -16144, "malformed course asset");

    memcpy(respawn_bytes,
           practice.level->arcade_runtime->tables->respawn->bytes,
           sizeof(respawn_bytes));
    respawn_bytes[0] ^= UINT8_C(1);
    respawn = *practice.level->arcade_runtime->tables->respawn;
    respawn.bytes = respawn_bytes;
    respawn.identity = native_arcade_respawn_table_identity(
        respawn.bytes, respawn.byte_count);
    CHECK(native_arcade_respawn_descriptor_valid(&respawn),
          "mutated respawn descriptor is internally resealed");
    tables = *practice.level->arcade_runtime->tables;
    tables.respawn = &respawn;
    tables.identity = native_arcade_race_tables_identity(&tables);
    runtime = *practice.level->arcade_runtime;
    runtime.tables = &tables;
    runtime.tables_identity = tables.identity;
    runtime.identity = native_arcade_runtime_identity(&runtime);
    expect_prepare_failure(
        &player, practice.level->course, &runtime, &practice.runtime,
        -16144, "resealed noncanonical respawn/table/runtime");

    tables = *practice.level->arcade_runtime->tables;
    tables.respawn = beginner.level->arcade_runtime->tables->respawn;
    tables.identity = native_arcade_race_tables_identity(&tables);
    runtime = *practice.level->arcade_runtime;
    runtime.tables = &tables;
    runtime.tables_identity = tables.identity;
    runtime.identity = native_arcade_runtime_identity(&runtime);
    expect_prepare_failure(
        &player, practice.level->course, &runtime, &practice.runtime,
        -16144, "resealed Practice/Beginner respawn cross-wire");
}

static void test_target_table_identity(void)
{
    CourseFixture course;
    PlayerFixture player;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult forged_result;
    NativeArcadeRespawnTarget forged;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "target-identity fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    CHECK(commit_mode4(&player, &course, -16152, &result) &&
              native_arcade_player_placement_target_matches_table(
                  course.level->arcade_runtime->tables->respawn,
                  &result.target),
          "selector target has exact canonical record identity");

    forged = result.target;
    forged.record_index =
        (int)(course.table->byte_count /
              NATIVE_ARCADE_RESPAWN_RECORD_BYTES - 1);
    CHECK(!native_arcade_player_placement_target_matches_table(
              course.table, &forged),
          "sentinel/out-of-bounds record index is rejected");
    forged = result.target;
    ++forged.word_x;
    CHECK(!native_arcade_player_placement_target_matches_table(
              course.table, &forged),
          "forged target word is rejected");
    forged = result.target;
    forged.position_y ^= INT32_C(1);
    CHECK(!native_arcade_player_placement_target_matches_table(
              course.table, &forged),
          "forged target fixed-point position is rejected");
    forged = result.target;
    ++forged.layer;
    CHECK(!native_arcade_player_placement_target_matches_table(
              course.table, &forged),
          "forged target layer is rejected");
    forged = result.target;
    forged.record_index =
        (forged.record_index + 1) %
        (int)(course.table->byte_count /
              NATIVE_ARCADE_RESPAWN_RECORD_BYTES - 1);
    CHECK(!native_arcade_player_placement_target_matches_table(
              course.table, &forged),
          "record index cannot be relabelled without exact record fields");
    forged_result = result;
    ++forged_result.target.word_y;
    CHECK(!native_arcade_player_placement_result_valid(
              course.table, &forged_result),
          "placement result validation is bound to exact table identity");
}

static void mutate_dynamic_runtime(
    NativeCourseDynamicRuntime *runtime,
    unsigned mutation,
    const NativeCourseDynamicSidecar *sidecar_clone)
{
    switch (mutation) {
    case 0:
        runtime->words[0] ^= UINT16_C(1);
        break;
    case 1:
        runtime->words[0] ^= UINT16_C(1);
        ++runtime->geometry_epoch;
        break;
    case 2:
        runtime->previous_words[0] ^= UINT16_C(1);
        break;
    case 3:
        ++runtime->generation;
        break;
    case 4:
        ++runtime->previous_generation;
        break;
    case 5:
        ++runtime->geometry_epoch;
        break;
    case 6:
        ++runtime->previous_geometry_epoch;
        break;
    default:
        runtime->sidecar = sidecar_clone;
        break;
    }
}

static void test_runtime_snapshot_sealing(void)
{
    static const char *const labels[] = {
        "current word without epoch",
        "current word with epoch",
        "previous word without epoch",
        "generation",
        "previous generation",
        "geometry epoch",
        "previous geometry epoch",
        "sidecar pointer swap",
    };
    CourseFixture course;
    CourseFixture beginner;
    PlayerFixture player;
    PlayerFixture before;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan plan_before;
    NativeArcadePlayerPlacementPlan forged_plan;
    NativeArcadePlayerPlacementPlan forged_before;
    NativeArcadePlayerPlacementPreparedView view;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult result_before;
    NativeCourseDynamicRuntime runtime_before;
    NativeCourseDynamicSidecar sidecar_clone;
    LayerEffectProbe probe;
    uint8_t layer;
    int16_t x;
    int16_t y;
    size_t mutation;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "snapshot-sealing Practice fixture");
    CHECK(course_fixture(&beginner, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "snapshot-sealing Beginner cross-wire fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    before = player;
    memset(&result, 0x91, sizeof(result));
    result_before = result;
    CHECK(bind_plan(&plan, &course, &player, &result, &probe, sizeof(probe)) &&
              native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan),
          "prepare fully sealed dynamic snapshot");
    sidecar_clone = *course.runtime.sidecar;
    probe = (LayerEffectProbe){
        .expected_body_state = player.body.state,
        .expected_animation = player.lifecycle.animation,
        .expected_counter = player.placement.placement_counter_d2,
    };

    for (mutation = 0; mutation < sizeof(labels) / sizeof(labels[0]);
         ++mutation) {
        runtime_before = course.runtime;
        plan_before = plan;
        probe.calls = 0;
        mutate_dynamic_runtime(
            &course.runtime, (unsigned)mutation, &sidecar_clone);
        CHECK(!native_arcade_player_placement_finalize(
                  &plan, &player.body, &player.lifecycle, &player.progress,
                  &player.placement, layer_effect_probe, &probe, &result) &&
                  probe.calls == 0 &&
                  memcmp(&player, &before, sizeof(player)) == 0 &&
                  memcmp(&result, &result_before, sizeof(result)) == 0 &&
                  memcmp(&plan, &plan_before, sizeof(plan)) == 0,
              "fresh snapshot rejects %s atomically", labels[mutation]);
        course.runtime = runtime_before;
        CHECK(native_arcade_player_placement_plan_view(&plan, &view),
              "plan is reusable after restoring %s", labels[mutation]);
    }

    forged_plan = plan;
    forged_plan._snapshot.words[0] ^= UINT16_C(1);
    forged_before = forged_plan;
    probe.calls = 0;
    CHECK(!native_arcade_player_placement_finalize(
              &forged_plan, &player.body, &player.lifecycle,
              &player.progress, &player.placement, layer_effect_probe,
              &probe, &result) && probe.calls == 0 &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0 &&
              memcmp(&forged_plan, &forged_before,
                     sizeof(forged_plan)) == 0,
          "sealed plan rejects an edited copied current word");
    forged_plan = plan;
    forged_plan._snapshot.previous_words[0] ^= UINT16_C(1);
    forged_before = forged_plan;
    CHECK(!native_arcade_player_placement_finalize(
              &forged_plan, &player.body, &player.lifecycle,
              &player.progress, &player.placement, layer_effect_probe,
              &probe, &result) &&
              memcmp(&forged_plan, &forged_before,
                     sizeof(forged_plan)) == 0,
          "sealed plan rejects an edited copied previous word");

    forged_plan = plan;
    forged_plan._runtime = beginner.level->arcade_runtime;
    forged_before = forged_plan;
    probe.calls = 0;
    CHECK(!native_arcade_player_placement_finalize(
              &forged_plan, &player.body, &player.lifecycle,
              &player.progress, &player.placement, layer_effect_probe,
              &probe, &result) && probe.calls == 0 &&
              memcmp(&forged_plan, &forged_before,
                     sizeof(forged_plan)) == 0,
          "semantic validation rejects a post-prepare arcade-runtime swap");
    forged_plan = plan;
    forged_plan._dynamic_runtime = &beginner.runtime;
    forged_before = forged_plan;
    CHECK(!native_arcade_player_placement_finalize(
              &forged_plan, &player.body, &player.lifecycle,
              &player.progress, &player.placement, layer_effect_probe,
              &probe, &result) &&
              memcmp(&forged_plan, &forged_before,
                     sizeof(forged_plan)) == 0,
          "semantic validation rejects a post-prepare dynamic-runtime swap");

    forged_plan = plan;
    forged_plan._runtime_race ^= UINT8_C(1);
    forged_before = forged_plan;
    CHECK(!native_arcade_player_placement_plan_view(&forged_plan, &view) &&
              memcmp(&forged_plan, &forged_before,
                     sizeof(forged_plan)) == 0,
          "sealed prepared race evidence rejects tampering");
    forged_plan = plan;
    forged_plan._runtime_identity ^= UINT64_C(1);
    forged_before = forged_plan;
    CHECK(!native_arcade_player_placement_plan_view(&forged_plan, &view) &&
              memcmp(&forged_plan, &forged_before,
                     sizeof(forged_plan)) == 0,
          "sealed prepared runtime identity rejects tampering");
    forged_plan = plan;
    forged_plan._tables_identity ^= UINT64_C(1);
    forged_before = forged_plan;
    CHECK(!native_arcade_player_placement_plan_view(&forged_plan, &view) &&
              memcmp(&forged_plan, &forged_before,
                     sizeof(forged_plan)) == 0,
          "sealed prepared table identity rejects tampering");

    probe.calls = 0;
    CHECK(native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, layer_effect_probe, &probe, &result) &&
              probe.calls == 1,
          "unchanged full snapshot finalizes after adversarial probes");
}

static void test_layer_effect_boundary_atomicity(void)
{
    CourseFixture course;
    PlayerFixture player;
    PlayerFixture before;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan before_plan;
    NativeArcadePlayerPlacementPreparedView view;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult before_result;
    MutatingLayerEffectProbe mutating;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "layer-effect seam fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    before = player;
    memset(&result, 0xE1, sizeof(result));
    before_result = result;
    mutating = (MutatingLayerEffectProbe){
        .probe = {
            .expected_body_state = before.body.state,
            .expected_animation = before.lifecycle.animation,
            .expected_counter = before.placement.placement_counter_d2,
        },
        .live_body = &player.body,
    };
    CHECK(bind_plan(
              &plan, &course, &player, &result, &mutating,
              sizeof(mutating)) &&
              native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan) &&
              native_arcade_player_placement_plan_view(&plan, &view),
          "prepare exposes a checked pre-tail scratch view");
    CHECK(memcmp(&player, &before, sizeof(player)) == 0 &&
              view.body->state == before.body.state &&
              view.state->placement_counter_d2 ==
                  before.placement.placement_counter_d2 &&
              view.lifecycle->animation == before.lifecycle.animation &&
              view.body->x == view.target->position_x &&
              view.body->layer == view.target->layer,
          "prepared view has placement/projection but no tail publication");

    before_plan = plan;
    ++course.runtime.geometry_epoch;
    CHECK(!native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, layer_effect_probe, &mutating, &result) &&
              mutating.probe.calls == 0 &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "stale current snapshot prevents callback and tail publication");
    --course.runtime.geometry_epoch;

    before_plan = plan;
    CHECK(!native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, NULL, NULL, &result) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "placement tail cannot skip the layer-side-effect callback");

    mutating.probe.fail = true;
    before_plan = plan;
    CHECK(!native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, layer_effect_probe, &mutating, &result) &&
              mutating.probe.calls == 1 &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "side-effect veto rolls back without a cue/tail/result prefix");

    mutating = (MutatingLayerEffectProbe){
        .probe = {
            .expected_body_state = before.body.state,
            .expected_animation = before.lifecycle.animation,
            .expected_counter = before.placement.placement_counter_d2,
        },
        .live_body = &player.body,
    };
    before_plan = plan;
    CHECK(!native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, mutating_layer_effect_probe, &mutating,
              &result) && mutating.probe.calls == 1 &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "callback mutation of public placement input is restored/rejected");

    mutating.probe.fail = false;
    mutating.probe.calls = 0;
    CHECK(native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, layer_effect_probe, &mutating, &result) &&
              mutating.probe.calls == 1 &&
              result.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED &&
              player.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING &&
              player.placement.placement_counter_d2 ==
                  (uint16_t)(before.placement.placement_counter_d2 + 1),
          "successful side effect unlocks the exact final tail");
}

static void test_callback_output_alias_rollback(void)
{
    static const char *const target_labels[] = {
        "plan", "body", "lifecycle", "progress", "placement state",
        "result",
    };
    size_t target_index;
    unsigned callback_success;

    for (callback_success = 0; callback_success <= 1;
         ++callback_success) {
        for (target_index = 0;
             target_index < sizeof(target_labels) / sizeof(target_labels[0]);
             ++target_index) {
            CourseFixture course;
            PlayerFixture player;
            PlayerFixture before;
            NativeArcadePlayerPlacementPlan plan;
            NativeArcadePlayerPlacementPlan plan_before;
            NativeArcadePlayerPlacementResult result;
            NativeArcadePlayerPlacementResult result_before;
            AliasingLayerEffectProbe aliasing;
            void *target;
            uint8_t layer;
            int16_t x;
            int16_t y;

            CHECK(course_fixture(
                      &course, NATIVE_ARCADE_PREVIEW_PRACTICE),
                  "callback-alias fixture %zu/%u",
                  target_index, callback_success);
            first_query(course.table, &layer, &x, &y);
            player_fixture(&player, layer, x, y);
            before = player;
            memset(&result, 0xA5, sizeof(result));
            result_before = result;
            CHECK(bind_plan(
                      &plan, &course, &player, &result, &aliasing,
                      sizeof(aliasing)) &&
                      native_arcade_player_place_mode4_prepare(
                      &player.body, &player.lifecycle, &player.progress,
                      &player.placement, course.level->course,
                      course.level->arcade_runtime, &course.runtime,
                      &player.occupancy, -16144, &plan),
                  "callback-alias prepare %s/%u",
                  target_labels[target_index], callback_success);
            plan_before = plan;
            switch (target_index) {
            case 0: target = &plan; break;
            case 1: target = &player.body; break;
            case 2: target = &player.lifecycle; break;
            case 3: target = &player.progress; break;
            case 4: target = &player.placement; break;
            default: target = &result; break;
            }
            aliasing = (AliasingLayerEffectProbe){
                .probe = {
                    .expected_body_state = player.body.state,
                    .expected_animation = player.lifecycle.animation,
                    .expected_counter =
                        player.placement.placement_counter_d2,
                },
                .target = target,
                .callback_result = callback_success != 0,
            };
            if (callback_success != 0 && target_index == 5) {
                CHECK(native_arcade_player_placement_finalize(
                          &plan, &player.body, &player.lifecycle,
                          &player.progress, &player.placement,
                          aliasing_layer_effect_probe, &aliasing, &result) &&
                          aliasing.probe.calls == 1 &&
                          result.transition ==
                              NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED &&
                          !native_arcade_player_placement_plan_view(
                              &plan, &(NativeArcadePlayerPlacementPreparedView){0}) &&
                          plan._bound && !plan._pending,
                      "successful callback result alias publishes only final result");
                continue;
            }
            CHECK(!native_arcade_player_placement_finalize(
                      &plan, &player.body, &player.lifecycle,
                      &player.progress, &player.placement,
                      aliasing_layer_effect_probe, &aliasing, &result) &&
                      aliasing.probe.calls == 1 &&
                      memcmp(&player, &before, sizeof(player)) == 0 &&
                      memcmp(&result, &result_before, sizeof(result)) == 0 &&
                      memcmp(&plan, &plan_before, sizeof(plan)) == 0,
                  "%s callback mutation of %s restores every owned output",
                  callback_success != 0 ? "successful" : "vetoed",
                  target_labels[target_index]);
            aliasing.probe = (LayerEffectProbe){
                .expected_body_state = player.body.state,
                .expected_animation = player.lifecycle.animation,
                .expected_counter = player.placement.placement_counter_d2,
            };
            CHECK(native_arcade_player_placement_finalize(
                      &plan, &player.body, &player.lifecycle,
                      &player.progress, &player.placement,
                      layer_effect_probe, &aliasing, &result) &&
                      aliasing.probe.calls == 1,
                  "plan remains reusable after %s callback aliases %s",
                  callback_success != 0 ? "successful" : "vetoed",
                  target_labels[target_index]);
        }
    }
}

typedef union AdversarialStorage {
    max_align_t alignment;
    unsigned char bytes[16384];
} AdversarialStorage;

enum {
    STORAGE_PLAN = 0,
    STORAGE_BODY,
    STORAGE_LIFECYCLE,
    STORAGE_PROGRESS,
    STORAGE_PLACEMENT_STATE,
    STORAGE_RESULT,
    STORAGE_OUTPUT_COUNT,
};

static size_t output_storage_size(size_t storage_class)
{
    switch (storage_class) {
    case STORAGE_PLAN: return sizeof(NativeArcadePlayerPlacementPlan);
    case STORAGE_BODY: return sizeof(NativeArcadeBody);
    case STORAGE_LIFECYCLE: return sizeof(NativeArcadePlayerLifecycle);
    case STORAGE_PROGRESS: return sizeof(NativeArcadeProgress);
    case STORAGE_PLACEMENT_STATE:
        return sizeof(NativeArcadePlayerPlacementState);
    default: return sizeof(NativeArcadePlayerPlacementResult);
    }
}

static size_t output_storage_alignment(size_t storage_class)
{
    switch (storage_class) {
    case STORAGE_PLAN: return _Alignof(NativeArcadePlayerPlacementPlan);
    case STORAGE_BODY: return _Alignof(NativeArcadeBody);
    case STORAGE_LIFECYCLE: return _Alignof(NativeArcadePlayerLifecycle);
    case STORAGE_PROGRESS: return _Alignof(NativeArcadeProgress);
    case STORAGE_PLACEMENT_STATE:
        return _Alignof(NativeArcadePlayerPlacementState);
    default: return _Alignof(NativeArcadePlayerPlacementResult);
    }
}

static void test_finalize_overlap_case(
    size_t left_class, size_t right_class,
    size_t left_offset, size_t right_offset,
    const char *direction)
{
    CourseFixture course;
    PlayerFixture player;
    PlayerFixture before;
    NativeArcadePlayerPlacementPlan source_plan;
    NativeArcadePlayerPlacementPlan source_before;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult result_before;
    LayerEffectProbe probe;
    AdversarialStorage storage;
    AdversarialStorage storage_before;
    void *outputs[STORAGE_OUTPUT_COUNT];
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "finalize-overlap fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    before = player;
    memset(&result, 0xB6, sizeof(result));
    result_before = result;
    CHECK(bind_plan(
              &source_plan, &course, &player, &result, &probe,
              sizeof(probe)) &&
              native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &source_plan),
          "prepare finalize-overlap source plan");
    source_before = source_plan;
    memset(&storage, 0xC7, sizeof(storage));
    outputs[STORAGE_PLAN] = &source_plan;
    outputs[STORAGE_BODY] = &player.body;
    outputs[STORAGE_LIFECYCLE] = &player.lifecycle;
    outputs[STORAGE_PROGRESS] = &player.progress;
    outputs[STORAGE_PLACEMENT_STATE] = &player.placement;
    outputs[STORAGE_RESULT] = &result;
    outputs[left_class] = &storage.bytes[left_offset];
    outputs[right_class] = &storage.bytes[right_offset];
    if (left_class == STORAGE_PLAN) {
        memcpy(outputs[STORAGE_PLAN], &source_plan, sizeof(source_plan));
    } else if (right_class == STORAGE_PLAN) {
        memcpy(outputs[STORAGE_PLAN], &source_plan, sizeof(source_plan));
    }
    storage_before = storage;
    probe = (LayerEffectProbe){
        .expected_body_state = player.body.state,
        .expected_animation = player.lifecycle.animation,
        .expected_counter = player.placement.placement_counter_d2,
    };
    CHECK(!native_arcade_player_placement_finalize(
              outputs[STORAGE_PLAN], outputs[STORAGE_BODY],
              outputs[STORAGE_LIFECYCLE], outputs[STORAGE_PROGRESS],
              outputs[STORAGE_PLACEMENT_STATE], layer_effect_probe,
              &probe, outputs[STORAGE_RESULT]) &&
              probe.calls == 0 &&
              memcmp(&storage, &storage_before, sizeof(storage)) == 0 &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&source_plan, &source_before,
                     sizeof(source_plan)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0,
          "finalize rejects %s overlap classes %zu/%zu without mutation",
          direction, left_class, right_class);
}

static void test_finalize_all_storage_overlaps(void)
{
    size_t left;
    size_t right;
    for (left = 0; left < STORAGE_OUTPUT_COUNT; ++left) {
        for (right = left + 1; right < STORAGE_OUTPUT_COUNT; ++right) {
            size_t left_alignment = output_storage_alignment(left);
            size_t right_alignment = output_storage_alignment(right);
            CHECK(left_alignment < output_storage_size(right) &&
                      right_alignment < output_storage_size(left),
                  "partial overlap offsets fit classes %zu/%zu",
                  left, right);
            test_finalize_overlap_case(left, right, 0, 0, "exact");
            test_finalize_overlap_case(
                left, right, 0, right_alignment, "right-offset partial");
            test_finalize_overlap_case(
                left, right, left_alignment, 0, "left-offset partial");
        }
    }
}

enum {
    PREPARE_BODY = 0,
    PREPARE_LIFECYCLE,
    PREPARE_PROGRESS,
    PREPARE_PLACEMENT_STATE,
    PREPARE_COURSE,
    PREPARE_ARCADE_RUNTIME,
    PREPARE_DYNAMIC_RUNTIME,
    PREPARE_OCCUPANCY,
    PREPARE_INPUT_COUNT,
};

static size_t prepare_input_alignment(size_t input_class)
{
    switch (input_class) {
    case PREPARE_BODY: return _Alignof(NativeArcadeBody);
    case PREPARE_LIFECYCLE:
        return _Alignof(NativeArcadePlayerLifecycle);
    case PREPARE_PROGRESS: return _Alignof(NativeArcadeProgress);
    case PREPARE_PLACEMENT_STATE:
        return _Alignof(NativeArcadePlayerPlacementState);
    case PREPARE_COURSE: return _Alignof(NativeCourseAsset);
    case PREPARE_ARCADE_RUNTIME: return _Alignof(NativeArcadeRuntime);
    case PREPARE_DYNAMIC_RUNTIME:
        return _Alignof(NativeCourseDynamicRuntime);
    default: return _Alignof(NativeArcadeOccupancySnapshot);
    }
}

static size_t prepare_input_size(size_t input_class)
{
    switch (input_class) {
    case PREPARE_BODY: return sizeof(NativeArcadeBody);
    case PREPARE_LIFECYCLE:
        return sizeof(NativeArcadePlayerLifecycle);
    case PREPARE_PROGRESS: return sizeof(NativeArcadeProgress);
    case PREPARE_PLACEMENT_STATE:
        return sizeof(NativeArcadePlayerPlacementState);
    case PREPARE_COURSE: return sizeof(NativeCourseAsset);
    case PREPARE_ARCADE_RUNTIME: return sizeof(NativeArcadeRuntime);
    case PREPARE_DYNAMIC_RUNTIME:
        return sizeof(NativeCourseDynamicRuntime);
    default: return sizeof(NativeArcadeOccupancySnapshot);
    }
}

static void test_prepare_overlap_case(
    size_t input_class, size_t plan_offset, size_t input_offset,
    bool hold, const char *direction)
{
    CourseFixture course;
    CourseFixture course_before;
    PlayerFixture player;
    PlayerFixture before;
    AdversarialStorage storage;
    AdversarialStorage storage_before;
    const void *inputs[PREPARE_INPUT_COUNT];
    NativeArcadePlayerPlacementPlan *plan;
    NativeArcadePlayerPlacementPlan source_plan;
    NativeArcadePlayerPlacementResult result;
    LayerEffectProbe layer_context = {0};
    bool prepared;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "prepare-overlap fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    before = player;
    course_before = course;
    CHECK(bind_plan(
              &source_plan, &course, &player, &result,
              &layer_context, sizeof(layer_context)),
          "bind prepare-overlap source");
    memset(&storage, 0xD8, sizeof(storage));
    plan = (NativeArcadePlayerPlacementPlan *)&storage.bytes[plan_offset];
    memcpy(plan, &source_plan, sizeof(source_plan));
    inputs[PREPARE_BODY] = &player.body;
    inputs[PREPARE_LIFECYCLE] = &player.lifecycle;
    inputs[PREPARE_PROGRESS] = &player.progress;
    inputs[PREPARE_PLACEMENT_STATE] = &player.placement;
    inputs[PREPARE_COURSE] = course.level->course;
    inputs[PREPARE_ARCADE_RUNTIME] = course.level->arcade_runtime;
    inputs[PREPARE_DYNAMIC_RUNTIME] = &course.runtime;
    inputs[PREPARE_OCCUPANCY] = &player.occupancy;
    inputs[input_class] = &storage.bytes[input_offset];
    storage_before = storage;
    if (hold) {
        prepared = native_arcade_player_placement_hold_prepare(
            inputs[PREPARE_BODY], inputs[PREPARE_LIFECYCLE],
            inputs[PREPARE_PROGRESS], inputs[PREPARE_PLACEMENT_STATE],
            inputs[PREPARE_COURSE], inputs[PREPARE_ARCADE_RUNTIME],
            inputs[PREPARE_DYNAMIC_RUNTIME], inputs[PREPARE_OCCUPANCY],
            -16144, plan);
    } else {
        prepared = native_arcade_player_place_mode4_prepare(
            inputs[PREPARE_BODY], inputs[PREPARE_LIFECYCLE],
            inputs[PREPARE_PROGRESS], inputs[PREPARE_PLACEMENT_STATE],
            inputs[PREPARE_COURSE], inputs[PREPARE_ARCADE_RUNTIME],
            inputs[PREPARE_DYNAMIC_RUNTIME], inputs[PREPARE_OCCUPANCY],
            -16144, plan);
    }
    CHECK(!prepared &&
              memcmp(&storage, &storage_before, sizeof(storage)) == 0 &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&course, &course_before, sizeof(course)) == 0,
          "%s prepare rejects %s overlap with input class %zu",
          hold ? "hold" : "mode4", direction, input_class);
}

static void test_prepare_all_storage_overlaps(void)
{
    size_t input_class;
    size_t plan_alignment = _Alignof(NativeArcadePlayerPlacementPlan);
    for (input_class = 0; input_class < PREPARE_INPUT_COUNT;
         ++input_class) {
        size_t input_alignment = prepare_input_alignment(input_class);
        CHECK(plan_alignment < prepare_input_size(input_class) &&
                  input_alignment <
                      sizeof(NativeArcadePlayerPlacementPlan),
              "prepare partial offsets fit input class %zu", input_class);
        test_prepare_overlap_case(
            input_class, 0, 0, false, "exact");
        test_prepare_overlap_case(
            input_class, 0, input_alignment, false,
            "input-offset partial");
        test_prepare_overlap_case(
            input_class, plan_alignment, 0, false,
            "plan-offset partial");
        test_prepare_overlap_case(
            input_class, 0, 0, true, "exact");
        test_prepare_overlap_case(
            input_class, 0, input_alignment, true,
            "input-offset partial");
        test_prepare_overlap_case(
            input_class, plan_alignment, 0, true,
            "plan-offset partial");
    }
}

typedef enum AuthorityTarget {
    AUTHORITY_RACE_TABLES = 0,
    AUTHORITY_REGION_DESCRIPTOR,
    AUTHORITY_REGION_BYTES,
    AUTHORITY_RESPAWN_DESCRIPTOR,
    AUTHORITY_RESPAWN_BYTES,
    AUTHORITY_DISPATCHER_DESCRIPTOR,
    AUTHORITY_DISPATCHER_RECORDS,
    AUTHORITY_DYNAMIC_SIDECAR,
    AUTHORITY_DYNAMIC_PROGRAMS,
    AUTHORITY_DYNAMIC_STATES,
    AUTHORITY_DYNAMIC_SPANS,
    AUTHORITY_DYNAMIC_WORDS,
    AUTHORITY_DYNAMIC_STEPS,
    AUTHORITY_DYNAMIC_BINDINGS,
    AUTHORITY_DYNAMIC_VARIANTS,
    AUTHORITY_COURSE_NAME,
    AUTHORITY_COURSE_TYPES,
    AUTHORITY_COURSE_PATCHES,
    AUTHORITY_COURSE_HEIGHTS,
    AUTHORITY_COURSE_CELLS,
    AUTHORITY_COURSE_WALLS,
    AUTHORITY_COURSE_ROUTE,
    AUTHORITY_COURSE_EXTENSION,
    AUTHORITY_COURSE_CORNERS_I32,
    AUTHORITY_COURSE_RENDER_MASKS,
    AUTHORITY_COURSE_PATCH_EXTENSIONS,
    AUTHORITY_COURSE_WALL_BOXES,
    AUTHORITY_TARGET_COUNT,
} AuthorityTarget;

static const char *const authority_target_labels[AUTHORITY_TARGET_COUNT] = {
    "race tables",
    "region descriptor",
    "region bytes",
    "respawn descriptor",
    "respawn bytes",
    "dispatcher descriptor",
    "dispatcher records",
    "dynamic sidecar",
    "dynamic programs",
    "dynamic states",
    "dynamic spans",
    "dynamic words",
    "dynamic steps",
    "dynamic bindings",
    "dynamic variants",
    "course name",
    "course types",
    "course patches",
    "course heights",
    "course cells",
    "course walls",
    "course route",
    "course extension",
    "course i32 corners",
    "course render masks",
    "course patch extensions",
    "course wall boxes",
};

typedef struct AuthorityFixture {
    CourseFixture base;
    NativeCourseAsset course;
    NativeCourseExtension extension;
    NativeArcadeRuntime runtime;
    NativeArcadeRaceTables tables;
    NativeArcadeRegionTable region;
    NativeArcadeRespawnTable respawn;
    NativeArcadeDispatcherTable dispatcher;
    NativeCourseDynamicSidecar sidecar;
    NativeCourseDynamicProgram programs[NATIVE_COURSE_DYNAMIC_MAX_OWNERS];
    NativeCourseDynamicStatePatch states[256];
    NativeCourseDynamicWordSpan spans[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
    NativeCourseDynamicStep steps[256];
} AuthorityFixture;

static bool authority_fixture(AuthorityFixture *fixture)
{
    memset(fixture, 0, sizeof(*fixture));
    if (!course_fixture(&fixture->base, NATIVE_ARCADE_PREVIEW_PRACTICE)) {
        return false;
    }
    fixture->course = *fixture->base.level->course;
    fixture->extension = *fixture->course.extension;
    fixture->course.extension = &fixture->extension;
    fixture->runtime = *fixture->base.level->arcade_runtime;
    fixture->tables = *fixture->runtime.tables;
    fixture->region = *fixture->tables.region;
    fixture->respawn = *fixture->tables.respawn;
    fixture->dispatcher = *fixture->tables.dispatcher;
    fixture->sidecar = *fixture->runtime.dynamic;
    fixture->tables.region = &fixture->region;
    fixture->tables.respawn = &fixture->respawn;
    fixture->tables.dispatcher = &fixture->dispatcher;
    fixture->runtime.tables = &fixture->tables;
    fixture->runtime.dynamic = &fixture->sidecar;
    fixture->base.runtime.sidecar = &fixture->sidecar;
    return native_arcade_runtime_validate(
               &fixture->runtime, &fixture->course,
               NATIVE_ARCADE_RUNTIME_DYNAMIC |
                   NATIVE_ARCADE_RUNTIME_RESPAWN) &&
           native_course_dynamic_snapshot(
               &fixture->base.runtime, &fixture->base.snapshot);
}

static bool authority_target_spec(
    const AuthorityFixture *fixture, AuthorityTarget target,
    const void **source, size_t *size, size_t *alignment)
{
    const NativeCourseDynamicProgram *program =
        &fixture->sidecar.programs[0];
    const NativeCourseDynamicStatePatch *state = &program->states[0];
    const NativeCourseDynamicWordSpan *span = &state->spans[0];
#define AUTHORITY_SPEC(pointer, count, type)                              \
    do {                                                                  \
        *source = (pointer);                                              \
        *size = (count) * sizeof(type);                                   \
        *alignment = _Alignof(type);                                      \
        return *source != NULL && *size != 0;                             \
    } while (0)
    switch (target) {
    case AUTHORITY_RACE_TABLES:
        AUTHORITY_SPEC(&fixture->tables, 1, NativeArcadeRaceTables);
    case AUTHORITY_REGION_DESCRIPTOR:
        AUTHORITY_SPEC(&fixture->region, 1, NativeArcadeRegionTable);
    case AUTHORITY_REGION_BYTES:
        AUTHORITY_SPEC(fixture->region.bytes, fixture->region.byte_count,
                       uint8_t);
    case AUTHORITY_RESPAWN_DESCRIPTOR:
        AUTHORITY_SPEC(&fixture->respawn, 1, NativeArcadeRespawnTable);
    case AUTHORITY_RESPAWN_BYTES:
        AUTHORITY_SPEC(fixture->respawn.bytes, fixture->respawn.byte_count,
                       uint8_t);
    case AUTHORITY_DISPATCHER_DESCRIPTOR:
        AUTHORITY_SPEC(&fixture->dispatcher, 1,
                       NativeArcadeDispatcherTable);
    case AUTHORITY_DISPATCHER_RECORDS:
        AUTHORITY_SPEC(fixture->dispatcher.records,
                       fixture->dispatcher.record_count,
                       NativeArcadeDispatcherRecord);
    case AUTHORITY_DYNAMIC_SIDECAR:
        AUTHORITY_SPEC(&fixture->sidecar, 1, NativeCourseDynamicSidecar);
    case AUTHORITY_DYNAMIC_PROGRAMS:
        AUTHORITY_SPEC(fixture->sidecar.programs,
                       fixture->sidecar.program_count,
                       NativeCourseDynamicProgram);
    case AUTHORITY_DYNAMIC_STATES:
        AUTHORITY_SPEC(program->states, program->state_count,
                       NativeCourseDynamicStatePatch);
    case AUTHORITY_DYNAMIC_SPANS:
        AUTHORITY_SPEC(state->spans, state->span_count,
                       NativeCourseDynamicWordSpan);
    case AUTHORITY_DYNAMIC_WORDS:
        AUTHORITY_SPEC(span->words, span->word_count, uint16_t);
    case AUTHORITY_DYNAMIC_STEPS:
        AUTHORITY_SPEC(program->steps, program->step_count,
                       NativeCourseDynamicStep);
    case AUTHORITY_DYNAMIC_BINDINGS:
        AUTHORITY_SPEC(fixture->sidecar.bindings,
                       fixture->sidecar.binding_count,
                       NativeCourseDynamicCornerBinding);
    case AUTHORITY_DYNAMIC_VARIANTS:
        AUTHORITY_SPEC(fixture->sidecar.variants,
                       fixture->sidecar.variant_count,
                       NativeCourseDynamicCornerVariant);
    case AUTHORITY_COURSE_NAME:
        AUTHORITY_SPEC(fixture->course.name, fixture->course.name_length,
                       char);
    case AUTHORITY_COURSE_TYPES:
        AUTHORITY_SPEC(fixture->course.types, fixture->course.type_count,
                       NativeCourseType);
    case AUTHORITY_COURSE_PATCHES:
        AUTHORITY_SPEC(fixture->course.patches, fixture->course.patch_count,
                       NativeCoursePatch);
    case AUTHORITY_COURSE_HEIGHTS:
        AUTHORITY_SPEC(fixture->course.height_deltas_q,
                       fixture->course.height_delta_count, int16_t);
    case AUTHORITY_COURSE_CELLS:
        AUTHORITY_SPEC(fixture->course.cells, fixture->course.cell_count,
                       NativeCourseCell);
    case AUTHORITY_COURSE_WALLS:
        AUTHORITY_SPEC(fixture->course.walls, fixture->course.wall_count,
                       NativeCourseWall);
    case AUTHORITY_COURSE_ROUTE:
        AUTHORITY_SPEC(fixture->course.route, fixture->course.route_count,
                       NativeCourseRouteNode);
    case AUTHORITY_COURSE_EXTENSION:
        AUTHORITY_SPEC(&fixture->extension, 1, NativeCourseExtension);
    case AUTHORITY_COURSE_CORNERS_I32:
        AUTHORITY_SPEC(fixture->extension.cell_corner_deltas_q32,
                       fixture->extension.cell_corner_delta_q32_count,
                       int32_t);
    case AUTHORITY_COURSE_RENDER_MASKS:
        AUTHORITY_SPEC(fixture->extension.render_triangle_masks,
                       fixture->extension.render_triangle_mask_count,
                       uint8_t);
    case AUTHORITY_COURSE_PATCH_EXTENSIONS:
        AUTHORITY_SPEC(fixture->extension.patch_extensions,
                       fixture->extension.patch_extension_count,
                       NativeCoursePatchExtension);
    case AUTHORITY_COURSE_WALL_BOXES:
        AUTHORITY_SPEC(fixture->extension.wall_collision_boxes,
                       fixture->extension.wall_collision_box_count,
                       NativeCourseWallCollisionBox);
    default:
        return false;
    }
#undef AUTHORITY_SPEC
}

static bool authority_relocate(
    AuthorityFixture *fixture, AuthorityTarget target, void *storage)
{
    const void *source;
    size_t size;
    size_t alignment;
    NativeCourseDynamicProgram *program;
    NativeCourseDynamicStatePatch *state;
    NativeCourseDynamicWordSpan *span;
    if (!authority_target_spec(
            fixture, target, &source, &size, &alignment)) {
        return false;
    }
    (void)alignment;
    memcpy(storage, source, size);
    switch (target) {
    case AUTHORITY_RACE_TABLES:
        fixture->runtime.tables = storage;
        break;
    case AUTHORITY_REGION_DESCRIPTOR:
        fixture->tables.region = storage;
        break;
    case AUTHORITY_REGION_BYTES:
        fixture->region.bytes = storage;
        break;
    case AUTHORITY_RESPAWN_DESCRIPTOR:
        fixture->tables.respawn = storage;
        break;
    case AUTHORITY_RESPAWN_BYTES:
        fixture->respawn.bytes = storage;
        break;
    case AUTHORITY_DISPATCHER_DESCRIPTOR:
        fixture->tables.dispatcher = storage;
        break;
    case AUTHORITY_DISPATCHER_RECORDS:
        fixture->dispatcher.records = storage;
        break;
    case AUTHORITY_DYNAMIC_SIDECAR:
        fixture->runtime.dynamic = storage;
        fixture->base.runtime.sidecar = storage;
        break;
    case AUTHORITY_DYNAMIC_PROGRAMS:
        fixture->sidecar.programs = storage;
        break;
    case AUTHORITY_DYNAMIC_STATES:
    case AUTHORITY_DYNAMIC_SPANS:
    case AUTHORITY_DYNAMIC_WORDS:
    case AUTHORITY_DYNAMIC_STEPS:
        memcpy(fixture->programs, fixture->sidecar.programs,
               fixture->sidecar.program_count * sizeof(fixture->programs[0]));
        fixture->sidecar.programs = fixture->programs;
        program = &fixture->programs[0];
        if (target == AUTHORITY_DYNAMIC_STATES) {
            program->states = storage;
            break;
        }
        if (target == AUTHORITY_DYNAMIC_STEPS) {
            program->steps = storage;
            break;
        }
        memcpy(fixture->states, program->states,
               program->state_count * sizeof(fixture->states[0]));
        program->states = fixture->states;
        state = &fixture->states[0];
        if (target == AUTHORITY_DYNAMIC_SPANS) {
            state->spans = storage;
            break;
        }
        memcpy(fixture->spans, state->spans,
               state->span_count * sizeof(fixture->spans[0]));
        state->spans = fixture->spans;
        span = &fixture->spans[0];
        span->words = storage;
        break;
    case AUTHORITY_DYNAMIC_BINDINGS:
        fixture->sidecar.bindings = storage;
        break;
    case AUTHORITY_DYNAMIC_VARIANTS:
        fixture->sidecar.variants = storage;
        break;
    case AUTHORITY_COURSE_NAME:
        fixture->course.name = storage;
        break;
    case AUTHORITY_COURSE_TYPES:
        fixture->course.types = storage;
        break;
    case AUTHORITY_COURSE_PATCHES:
        fixture->course.patches = storage;
        break;
    case AUTHORITY_COURSE_HEIGHTS:
        fixture->course.height_deltas_q = storage;
        break;
    case AUTHORITY_COURSE_CELLS:
        fixture->course.cells = storage;
        break;
    case AUTHORITY_COURSE_WALLS:
        fixture->course.walls = storage;
        break;
    case AUTHORITY_COURSE_ROUTE:
        fixture->course.route = storage;
        break;
    case AUTHORITY_COURSE_EXTENSION:
        fixture->course.extension = storage;
        break;
    case AUTHORITY_COURSE_CORNERS_I32:
        fixture->extension.cell_corner_deltas_q32 = storage;
        break;
    case AUTHORITY_COURSE_RENDER_MASKS:
        fixture->extension.render_triangle_masks = storage;
        break;
    case AUTHORITY_COURSE_PATCH_EXTENSIONS:
        fixture->extension.patch_extensions = storage;
        break;
    case AUTHORITY_COURSE_WALL_BOXES:
        fixture->extension.wall_collision_boxes = storage;
        break;
    default:
        return false;
    }
    return true;
}

static void test_authority_overlap_case(
    AuthorityTarget target, bool partial)
{
    AuthorityFixture fixture;
    PlayerFixture player;
    NativeArcadePlayerPlacementPlan *plan;
    NativeArcadePlayerPlacementResult result;
    LayerEffectProbe layer_context = {0};
    NativeCourseDynamicSnapshot snapshot;
    const void *source;
    unsigned char *arena;
    unsigned char *before;
    size_t target_size;
    size_t target_alignment;
    size_t common_alignment;
    size_t target_offset;
    size_t arena_size;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(authority_fixture(&fixture), "authority fixture %s",
          authority_target_labels[target]);
    first_query(&fixture.respawn, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    CHECK(authority_target_spec(
              &fixture, target, &source, &target_size, &target_alignment),
          "authority target spec %s", authority_target_labels[target]);
    common_alignment = target_alignment >
                               _Alignof(NativeArcadePlayerPlacementPlan)
                           ? target_alignment
                           : _Alignof(NativeArcadePlayerPlacementPlan);
    target_offset = partial ? common_alignment : 0;
    arena_size = target_offset + target_size +
                 sizeof(NativeArcadePlayerPlacementPlan) + common_alignment;
    arena = malloc(arena_size);
    before = malloc(arena_size);
    CHECK(arena != NULL && before != NULL, "allocate authority arena %s",
          authority_target_labels[target]);
    if (arena == NULL || before == NULL) {
        free(arena);
        free(before);
        return;
    }
    memset(arena, 0xE7, arena_size);
    CHECK(authority_relocate(&fixture, target, arena + target_offset),
          "relocate authority %s", authority_target_labels[target]);
    plan = (NativeArcadePlayerPlacementPlan *)arena;
    memcpy(before, arena, arena_size);
    CHECK(!native_arcade_player_placement_plan_bind(
              plan, &fixture.course, &fixture.runtime,
              &fixture.base.runtime, &player.body, &player.lifecycle,
              &player.progress, &player.placement, &player.occupancy,
              &result, &layer_context, sizeof(layer_context)) &&
              memcmp(arena, before, arena_size) == 0 &&
              native_arcade_runtime_validate(
                  &fixture.runtime, &fixture.course,
                  NATIVE_ARCADE_RUNTIME_DYNAMIC |
                      NATIVE_ARCADE_RUNTIME_RESPAWN) &&
              native_course_dynamic_snapshot(
                  &fixture.base.runtime, &snapshot),
          "bind rejects %s %s overlap without authority mutation",
          authority_target_labels[target], partial ? "partial" : "exact");
    free(before);
    free(arena);
}

typedef enum CertifiedPublicSlot {
    PUBLIC_BODY_SLOT = 0,
    PUBLIC_LIFECYCLE_SLOT,
    PUBLIC_PROGRESS_SLOT,
    PUBLIC_PLACEMENT_STATE_SLOT,
    PUBLIC_OCCUPANCY_SLOT,
    PUBLIC_RESULT_SLOT,
    PUBLIC_LAYER_CONTEXT_SLOT,
    PUBLIC_SLOT_COUNT,
} CertifiedPublicSlot;

typedef enum AuthoritySlotLayout {
    AUTHORITY_SLOT_EXACT = 0,
    AUTHORITY_INSIDE_PUBLIC,
    PUBLIC_INSIDE_AUTHORITY,
    AUTHORITY_AFTER_PUBLIC,
    PUBLIC_AFTER_AUTHORITY,
    AUTHORITY_SLOT_LAYOUT_COUNT,
} AuthoritySlotLayout;

static const char *const public_slot_labels[PUBLIC_SLOT_COUNT] = {
    "body", "lifecycle", "progress", "placement state",
    "occupancy", "result", "layer context",
};

static const char *const authority_slot_layout_labels[
    AUTHORITY_SLOT_LAYOUT_COUNT] = {
    "exact", "authority +partial", "authority -partial",
    "authority after public", "public after authority",
};

static size_t public_slot_size(CertifiedPublicSlot slot)
{
    switch (slot) {
    case PUBLIC_BODY_SLOT: return sizeof(NativeArcadeBody);
    case PUBLIC_LIFECYCLE_SLOT:
        return sizeof(NativeArcadePlayerLifecycle);
    case PUBLIC_PROGRESS_SLOT: return sizeof(NativeArcadeProgress);
    case PUBLIC_PLACEMENT_STATE_SLOT:
        return sizeof(NativeArcadePlayerPlacementState);
    case PUBLIC_OCCUPANCY_SLOT:
        return sizeof(NativeArcadeOccupancySnapshot);
    case PUBLIC_RESULT_SLOT:
        return sizeof(NativeArcadePlayerPlacementResult);
    default: return sizeof(AliasingLayerEffectProbe);
    }
}

static size_t public_slot_alignment(CertifiedPublicSlot slot)
{
    switch (slot) {
    case PUBLIC_BODY_SLOT: return _Alignof(NativeArcadeBody);
    case PUBLIC_LIFECYCLE_SLOT:
        return _Alignof(NativeArcadePlayerLifecycle);
    case PUBLIC_PROGRESS_SLOT: return _Alignof(NativeArcadeProgress);
    case PUBLIC_PLACEMENT_STATE_SLOT:
        return _Alignof(NativeArcadePlayerPlacementState);
    case PUBLIC_OCCUPANCY_SLOT:
        return _Alignof(NativeArcadeOccupancySnapshot);
    case PUBLIC_RESULT_SLOT:
        return _Alignof(NativeArcadePlayerPlacementResult);
    default: return _Alignof(AliasingLayerEffectProbe);
    }
}

static size_t aligned_size(size_t size, size_t alignment)
{
    size_t remainder = size % alignment;
    return remainder == 0 ? size : size + alignment - remainder;
}

static void test_public_slot_authority_case(
    AuthorityTarget target, CertifiedPublicSlot slot,
    AuthoritySlotLayout layout)
{
    AuthorityFixture fixture;
    PlayerFixture player;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan plan_before;
    NativeArcadePlayerPlacementResult result;
    AliasingLayerEffectProbe layer_context = {0};
    NativeArcadeBody *body = &player.body;
    NativeArcadePlayerLifecycle *lifecycle = &player.lifecycle;
    NativeArcadeProgress *progress = &player.progress;
    NativeArcadePlayerPlacementState *placement = &player.placement;
    const NativeArcadeOccupancySnapshot *occupancy = &player.occupancy;
    NativeArcadePlayerPlacementResult *result_slot = &result;
    void *context = &layer_context;
    size_t context_size = sizeof(layer_context);
    const void *source;
    unsigned char *arena;
    unsigned char *before;
    size_t target_size;
    size_t target_alignment;
    size_t slot_size = public_slot_size(slot);
    size_t slot_alignment = public_slot_alignment(slot);
    size_t target_offset = 0;
    size_t slot_offset = 0;
    size_t arena_size;
    uint8_t layer;
    int16_t x;
    int16_t y;
    bool expect_success = false;
    bool bound;

    CHECK(authority_fixture(&fixture), "public/authority fixture");
    CHECK(authority_target_spec(
              &fixture, target, &source, &target_size, &target_alignment),
          "public/authority target spec");
    first_query(&fixture.respawn, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    switch (layout) {
    case AUTHORITY_SLOT_EXACT:
        break;
    case AUTHORITY_INSIDE_PUBLIC:
        target_offset = target_alignment;
        CHECK(target_offset < slot_size,
              "authority partial offset fits public slot");
        break;
    case PUBLIC_INSIDE_AUTHORITY:
        slot_offset = slot_alignment;
        if (slot_offset >= target_size) return;
        break;
    case AUTHORITY_AFTER_PUBLIC:
        target_offset = aligned_size(slot_size, target_alignment);
        expect_success = true;
        break;
    case PUBLIC_AFTER_AUTHORITY:
        slot_offset = aligned_size(target_size, slot_alignment);
        expect_success = true;
        break;
    default:
        return;
    }
    arena_size = target_offset + target_size;
    if (slot_offset + slot_size > arena_size) {
        arena_size = slot_offset + slot_size;
    }
    arena_size += target_alignment + slot_alignment;
    arena = malloc(arena_size);
    before = malloc(arena_size);
    CHECK(arena != NULL && before != NULL, "allocate public authority arena");
    if (arena == NULL || before == NULL) {
        free(arena);
        free(before);
        return;
    }
    memset(arena, 0x73, arena_size);
    CHECK(authority_relocate(&fixture, target, arena + target_offset),
          "relocate authority beside public slot");
    switch (slot) {
    case PUBLIC_BODY_SLOT:
        body = (NativeArcadeBody *)(arena + slot_offset);
        break;
    case PUBLIC_LIFECYCLE_SLOT:
        lifecycle = (NativeArcadePlayerLifecycle *)(arena + slot_offset);
        break;
    case PUBLIC_PROGRESS_SLOT:
        progress = (NativeArcadeProgress *)(arena + slot_offset);
        break;
    case PUBLIC_PLACEMENT_STATE_SLOT:
        placement = (NativeArcadePlayerPlacementState *)(arena + slot_offset);
        break;
    case PUBLIC_OCCUPANCY_SLOT:
        occupancy = (NativeArcadeOccupancySnapshot *)(arena + slot_offset);
        break;
    case PUBLIC_RESULT_SLOT:
        result_slot = (NativeArcadePlayerPlacementResult *)(arena + slot_offset);
        break;
    case PUBLIC_LAYER_CONTEXT_SLOT:
        context = arena + slot_offset;
        context_size = slot_size;
        break;
    default:
        break;
    }
    native_arcade_player_placement_plan_init(&plan);
    plan_before = plan;
    memcpy(before, arena, arena_size);
    bound = native_arcade_player_placement_plan_bind(
        &plan, &fixture.course, &fixture.runtime, &fixture.base.runtime,
        body, lifecycle, progress, placement, occupancy, result_slot,
        context, context_size);
    CHECK(bound == expect_success &&
              memcmp(arena, before, arena_size) == 0 &&
              (expect_success ||
               memcmp(&plan, &plan_before, sizeof(plan)) == 0) &&
              native_arcade_runtime_validate(
                  &fixture.runtime, &fixture.course,
                  NATIVE_ARCADE_RUNTIME_DYNAMIC |
                      NATIVE_ARCADE_RUNTIME_RESPAWN),
          "%s public slot / %s authority %s is atomic",
          public_slot_labels[slot], authority_target_labels[target],
          authority_slot_layout_labels[layout]);
    free(before);
    free(arena);
}

static void test_transitive_authority_overlaps(void)
{
    AuthorityTarget target;
    CertifiedPublicSlot slot;
    AuthoritySlotLayout layout;
    for (target = 0; target < AUTHORITY_TARGET_COUNT; ++target) {
        test_authority_overlap_case(target, false);
        test_authority_overlap_case(target, true);
        for (slot = 0; slot < PUBLIC_SLOT_COUNT; ++slot) {
            for (layout = 0; layout < AUTHORITY_SLOT_LAYOUT_COUNT;
                 ++layout) {
                test_public_slot_authority_case(target, slot, layout);
            }
        }
    }
}

static void test_authority_adjacency(void)
{
    AuthorityFixture fixture;
    PlayerFixture player;
    NativeArcadePlayerPlacementPlan *plan;
    NativeArcadeRaceTables *tables;
    NativeArcadePlayerPlacementResult result;
    LayerEffectProbe layer_context = {0};
    unsigned char *arena;
    size_t arena_size = sizeof(*plan) + sizeof(*tables);
    uint8_t layer;
    int16_t x;
    int16_t y;
    CHECK(authority_fixture(&fixture), "authority adjacency fixture");
    first_query(&fixture.respawn, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    arena = malloc(arena_size);
    CHECK(arena != NULL, "allocate authority adjacency arena");
    if (arena == NULL) return;
    memset(arena, 0, arena_size);
    plan = (NativeArcadePlayerPlacementPlan *)arena;
    tables = (NativeArcadeRaceTables *)(arena + sizeof(*plan));
    *tables = fixture.tables;
    fixture.runtime.tables = tables;
    CHECK(native_arcade_player_placement_plan_bind(
              plan, &fixture.course, &fixture.runtime,
              &fixture.base.runtime, &player.body, &player.lifecycle,
              &player.progress, &player.placement, &player.occupancy,
              &result, &layer_context, sizeof(layer_context)) &&
              native_arcade_runtime_validate(
                  &fixture.runtime, &fixture.course,
                  NATIVE_ARCADE_RUNTIME_DYNAMIC |
                      NATIVE_ARCADE_RUNTIME_RESPAWN),
          "plan ending at authority start is disjoint");
    free(arena);

    CHECK(authority_fixture(&fixture), "reverse authority adjacency fixture");
    first_query(&fixture.respawn, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    arena = malloc(arena_size);
    CHECK(arena != NULL, "allocate reverse authority adjacency arena");
    if (arena == NULL) return;
    memset(arena, 0, arena_size);
    tables = (NativeArcadeRaceTables *)arena;
    plan = (NativeArcadePlayerPlacementPlan *)(arena + sizeof(*tables));
    *tables = fixture.tables;
    fixture.runtime.tables = tables;
    CHECK(native_arcade_player_placement_plan_bind(
              plan, &fixture.course, &fixture.runtime,
              &fixture.base.runtime, &player.body, &player.lifecycle,
              &player.progress, &player.placement, &player.occupancy,
              &result, &layer_context, sizeof(layer_context)) &&
              native_arcade_runtime_validate(
                  &fixture.runtime, &fixture.course,
                  NATIVE_ARCADE_RUNTIME_DYNAMIC |
                      NATIVE_ARCADE_RUNTIME_RESPAWN),
          "authority ending at plan start is disjoint");
    free(arena);
}

static uint64_t wall_time_ns(void)
{
    struct timespec value;
    if (timespec_get(&value, TIME_UTC) != TIME_UTC) return 0;
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) +
           (uint64_t)value.tv_nsec;
}

typedef struct BenchmarkLayerContext {
    const NativeArcadeRuntime *runtime;
} BenchmarkLayerContext;

static bool benchmark_pb_noop(
    void *context, const NativeArcadePlayerPlacementPreparedView *prepared)
{
    const BenchmarkLayerContext *binding = context;
    const NativeArcadeRuntime *runtime =
        binding == NULL ? NULL : binding->runtime;
    return runtime != NULL && prepared != NULL &&
           prepared->requires_layer_side_effect &&
           prepared->runtime_race == runtime->race &&
           prepared->runtime_race <= NATIVE_ARCADE_RACE_BEGINNER &&
           prepared->runtime_identity == runtime->identity &&
           prepared->tables_identity == runtime->tables_identity;
}

static uint64_t benchmark_prepare(bool hold, int8_t raw_hold,
                                  uint8_t player_count)
{
    CourseFixture course;
    PlayerFixture player;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementResult result;
    BenchmarkLayerContext layer_context;
    PlayerFixture body_input;
    uint8_t layer;
    int16_t x;
    int16_t y;
    uint64_t start;
    uint64_t end;
    unsigned iteration;
    bool ok = true;

    if (!course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE)) {
        return UINT64_MAX;
    }
    layer_context.runtime = course.level->arcade_runtime;
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    if (hold) {
        if (!commit_mode4(&player, &course, -16144, &result)) {
            return UINT64_MAX;
        }
        player.body.counter_57 = raw_hold;
    }
    player.occupancy.player_count = player_count;
    if (player_count == 2) {
        player.occupancy.players[1].present = true;
        player.occupancy.players[1].word_x = INT16_MAX;
        player.occupancy.players[1].word_y = INT16_MIN;
    }
    if (!bind_plan(
            &plan, &course, &player, &result,
            &layer_context, sizeof(layer_context))) {
        return UINT64_MAX;
    }
    body_input = player;
    for (iteration = 0; iteration < 8; ++iteration) {
        player = body_input;
        if (hold) {
            ok = ok && native_arcade_player_placement_hold_prepare(
                &player.body, &player.lifecycle, &player.progress,
                &player.placement, course.level->course,
                course.level->arcade_runtime, &course.runtime,
                &player.occupancy, -16144, &plan) &&
                 native_arcade_player_placement_finalize(
                     &plan, &player.body, &player.lifecycle,
                     &player.progress, &player.placement, NULL, NULL,
                     &result);
        } else {
            ok = ok && native_arcade_player_place_mode4_prepare(
                &player.body, &player.lifecycle, &player.progress,
                &player.placement, course.level->course,
                course.level->arcade_runtime, &course.runtime,
                &player.occupancy, -16144, &plan) &&
                 native_arcade_player_placement_finalize(
                     &plan, &player.body, &player.lifecycle,
                     &player.progress, &player.placement,
                     benchmark_pb_noop,
                     &layer_context, &result);
        }
    }
    start = wall_time_ns();
    for (iteration = 0; iteration < RELEASE_BENCHMARK_ITERATIONS;
         ++iteration) {
        player = body_input;
        if (hold) {
            ok = ok && native_arcade_player_placement_hold_prepare(
                &player.body, &player.lifecycle, &player.progress,
                &player.placement, course.level->course,
                course.level->arcade_runtime, &course.runtime,
                &player.occupancy, -16144, &plan) &&
                 native_arcade_player_placement_finalize(
                     &plan, &player.body, &player.lifecycle,
                     &player.progress, &player.placement, NULL, NULL,
                     &result);
        } else {
            ok = ok && native_arcade_player_place_mode4_prepare(
                &player.body, &player.lifecycle, &player.progress,
                &player.placement, course.level->course,
                course.level->arcade_runtime, &course.runtime,
                &player.occupancy, -16144, &plan) &&
                 native_arcade_player_placement_finalize(
                     &plan, &player.body, &player.lifecycle,
                     &player.progress, &player.placement,
                     benchmark_pb_noop,
                     &layer_context, &result);
        }
    }
    end = wall_time_ns();
    if (!ok || start == 0 || end < start) return UINT64_MAX;
    return (end - start) / RELEASE_BENCHMARK_ITERATIONS;
}

static void test_release_hot_path_bound(void)
{
    uint64_t mode4_one = benchmark_prepare(false, 0, 1);
    uint64_t mode4_two = benchmark_prepare(false, 0, 2);
    uint64_t hold48_one = benchmark_prepare(true, 0x64, 1);
    uint64_t hold48_two = benchmark_prepare(true, 0x64, 2);
    uint64_t hold24_one = benchmark_prepare(true, 0x65, 1);
    uint64_t hold24_two = benchmark_prepare(true, 0x65, 2);
    uint64_t samples[] = {
        mode4_one, mode4_two, hold48_one,
        hold48_two, hold24_one, hold24_two,
    };
    size_t sample;
    printf("release placement body ns/player: mode4=%llu/%llu "
           "hold48=%llu/%llu hold24=%llu/%llu (one/two players)\n",
           (unsigned long long)mode4_one,
           (unsigned long long)mode4_two,
           (unsigned long long)hold48_one,
           (unsigned long long)hold48_two,
           (unsigned long long)hold24_one,
           (unsigned long long)hold24_two);
    for (sample = 0; sample < sizeof(samples) / sizeof(samples[0]); ++sample) {
#if defined(PLACEMENT_TEST_SANITIZED)
        CHECK(samples[sample] != UINT64_MAX,
              "instrumented placement hot path sample %zu completes",
              sample);
#else
        CHECK(samples[sample] < RELEASE_PLAYER_BODY_BUDGET_NS,
              "release placement hot path sample %zu is %llu ns, bound %llu",
              sample, (unsigned long long)samples[sample],
              (unsigned long long)RELEASE_PLAYER_BODY_BUDGET_NS);
#endif
    }
}

static void run_hold(PlayerFixture *player,
                     const CourseFixture *course,
                     unsigned bodies,
                     NativeArcadePlayerPlacementResult *result)
{
    unsigned body;
    for (body = 0; body < bodies; ++body) {
        CHECK(commit_hold_body(player, course, -16144, result),
              "hold body %u/%u", body + 1, bodies);
    }
}

static void test_hold_release_and_retry(void)
{
    CourseFixture course;
    PlayerFixture ordinary;
    PlayerFixture special;
    PlayerFixture before_retry;
    NativeArcadePlayerPlacementPlan retry_plan;
    NativeArcadePlayerPlacementPreparedView retry_view;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult before_result;
    LayerEffectProbe retry_probe;
    uint8_t layer;
    int16_t x;
    int16_t y;
    uint16_t count;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "hold course fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&ordinary, layer, x, y);
    CHECK(commit_mode4(&ordinary, &course, -16144, &result),
          "ordinary placement before hold");
    run_hold(&ordinary, &course, 47, &result);
    CHECK(ordinary.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING &&
              ordinary.body.counter_57 == 1 &&
              result.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING,
          "ordinary hold lasts through body 47");
    run_hold(&ordinary, &course, 1, &result);
    CHECK(ordinary.body.state == NATIVE_ARCADE_MARBLE_NORMAL &&
              ordinary.body.counter_57 == 0 &&
              result.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED,
          "ordinary hold releases on body 48");

    player_fixture(&special, UINT8_C(0xFF), 1, 1);
    special.body.counter_57 = 0x65;
    CHECK(commit_mode4(&special, &course, -16144, &result),
          "special total-failure placement");
    CHECK(result.cue == NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL,
          "special cue selected");
    special.occupancy.player_count = 2;
    special.occupancy.players[1].present = true;
    special.occupancy.players[1].word_x = 0;
    special.occupancy.players[1].word_y = 0;
    count = special.placement.placement_counter_d2;
    run_hold(&special, &course, 23, &result);
    CHECK(special.body.counter_57 == 1 &&
              result.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING,
          "special hold lasts through body 23");
    before_retry = special;
    before_result = result;
    CHECK(bind_plan(
              &retry_plan, &course, &special, &result, &retry_probe,
              sizeof(retry_probe)) &&
              native_arcade_player_placement_hold_prepare(
              &special.body, &special.lifecycle, &special.progress,
              &special.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &special.occupancy, -16144, &retry_plan) &&
              native_arcade_player_placement_plan_view(
                  &retry_plan, &retry_view) &&
              retry_view.transition ==
                  NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED &&
              retry_view.requires_layer_side_effect &&
              memcmp(&special, &before_retry, sizeof(special)) == 0,
          "occupied zero-body hold returns a pending placement retry");
    CHECK(!native_arcade_player_placement_finalize(
              &retry_plan, &special.body, &special.lifecycle,
              &special.progress, &special.placement, NULL, NULL, &result) &&
              memcmp(&special, &before_retry, sizeof(special)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "occupied retry cannot skip its layer-side-effect boundary");
    retry_probe = (LayerEffectProbe){
        .expected_body_state = special.body.state,
        .expected_animation = special.lifecycle.animation,
        .expected_counter = special.placement.placement_counter_d2,
    };
    CHECK(native_arcade_player_placement_finalize(
              &retry_plan, &special.body, &special.lifecycle,
              &special.progress, &special.placement, layer_effect_probe,
              &retry_probe, &result) && retry_probe.calls == 1,
          "occupied retry finalizes only across the exact seam");
    CHECK(result.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED &&
              result.target.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE &&
              result.cue == NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL &&
              special.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING &&
              special.body.counter_57 == 0x65 &&
              special.placement.placement_counter_d2 ==
                  (uint16_t)(count + 1),
          "occupied origin synchronously retries mode 4");
    special.occupancy.players[1].present = false;
    special.occupancy.players[1].word_x = 0;
    special.occupancy.players[1].word_y = 0;
    run_hold(&special, &course, 24, &result);
    CHECK(result.transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED &&
              special.body.state == NATIVE_ARCADE_MARBLE_NORMAL,
          "fresh free-origin snapshot releases the retried hold");
}

static void test_swallowed_entry_and_malformed_rollback(void)
{
    CourseFixture course;
    PlayerFixture player;
    PlayerFixture before;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult before_result;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan before_plan;
    LayerEffectProbe layer_context = {0};
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "swallowed course fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    player.body.state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    player.body.counter_57 = 0x65;
    CHECK(commit_mode4(&player, &course, -16152, &result) &&
              player.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING,
          "mode 4 accepts an enclosing-transaction-validated state 7");

    player_fixture(&player, layer, x, y);
    player.body.layer ^= 1;
    before = player;
    memset(&result, 0xC3, sizeof(result));
    before_result = result;
    CHECK(bind_plan(
              &plan, &course, &player, &result,
              &layer_context, sizeof(layer_context)),
          "bind incoherent-layer plan");
    before_plan = plan;
    CHECK(!native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16152, &plan) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "incoherent live layer fails without a prefix");

    player_fixture(&player, layer, x, y);
    CHECK(commit_mode4(&player, &course, -16152, &result),
          "placement before malformed hold");
    player.body.counter_57 = 99;
    before = player;
    memset(&result, 0x3C, sizeof(result));
    before_result = result;
    CHECK(bind_plan(
              &plan, &course, &player, &result,
              &layer_context, sizeof(layer_context)),
          "bind malformed-hold plan");
    before_plan = plan;
    CHECK(!native_arcade_player_placement_hold_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16152, &plan) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "malformed raw hold counter fails atomically");

    player_fixture(&player, layer, x, y);
    player.occupancy.player_count = 3;
    before = player;
    memset(&result, 0x4D, sizeof(result));
    before_result = result;
    CHECK(bind_plan(
              &plan, &course, &player, &result,
              &layer_context, sizeof(layer_context)),
          "bind malformed-occupancy plan");
    before_plan = plan;
    CHECK(!native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16152, &plan) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "malformed occupancy publishes no placement or result prefix");
}

static void test_capability_slot_and_pending_exclusivity(void)
{
    CourseFixture course;
    PlayerFixture player;
    PlayerFixture substitute;
    PlayerFixture public_before;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan before_plan;
    NativeArcadePlayerPlacementPlan copied_plan;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult substitute_result;
    NativeArcadePlayerPlacementResult before_result;
    LayerEffectProbe probe;
    LayerEffectProbe wrong_context = {0};
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "capability exclusivity fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    substitute = player;
    probe = (LayerEffectProbe){
        .expected_body_state = player.body.state,
        .expected_animation = player.lifecycle.animation,
        .expected_counter = player.placement.placement_counter_d2,
    };
    memset(&result, 0xB6, sizeof(result));
    CHECK(bind_plan(
              &plan, &course, &player, &result, &probe, sizeof(probe)),
          "bind fixed public slots");
    before_plan = plan;
    public_before = player;
#define CHECK_PREPARE_SUBSTITUTION(body_, lifecycle_, progress_, state_, occ_, label_) \
    CHECK(!native_arcade_player_place_mode4_prepare(                         \
              (body_), (lifecycle_), (progress_), (state_),                  \
              course.level->course, course.level->arcade_runtime,            \
              &course.runtime, (occ_), -16144, &plan) &&                     \
              memcmp(&plan, &before_plan, sizeof(plan)) == 0 &&              \
              memcmp(&player, &public_before, sizeof(player)) == 0,          \
          "substituted %s slot is rejected before prepare", (label_))
    CHECK_PREPARE_SUBSTITUTION(
        &substitute.body, &player.lifecycle, &player.progress,
        &player.placement, &player.occupancy, "body");
    CHECK_PREPARE_SUBSTITUTION(
        &player.body, &substitute.lifecycle, &player.progress,
        &player.placement, &player.occupancy, "lifecycle");
    CHECK_PREPARE_SUBSTITUTION(
        &player.body, &player.lifecycle, &substitute.progress,
        &player.placement, &player.occupancy, "progress");
    CHECK_PREPARE_SUBSTITUTION(
        &player.body, &player.lifecycle, &player.progress,
        &substitute.placement, &player.occupancy, "placement state");
    CHECK_PREPARE_SUBSTITUTION(
        &player.body, &player.lifecycle, &player.progress,
        &player.placement, &substitute.occupancy, "occupancy");
#undef CHECK_PREPARE_SUBSTITUTION

    CHECK(native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan),
          "prepare first pending mode4 operation");
    before_plan = plan;
    public_before = player;
    before_result = result;
    CHECK(!native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "pending mode4 cannot be replaced by mode4");
    CHECK(!native_arcade_player_placement_hold_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "pending mode4 cannot be replaced by hold");
    CHECK(!native_arcade_player_placement_plan_bind(
              &plan, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, &player.occupancy, &result,
              &probe, sizeof(probe)) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0 &&
              memcmp(&player, &public_before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "pending mode4 rejects rebind without discarding work");

    substitute_result = result;
    CHECK(!native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, layer_effect_probe, &probe,
              &substitute_result) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "finalize rejects a substituted result slot");
    CHECK(!native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, layer_effect_probe, &wrong_context,
              &result) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "finalize rejects a substituted callback context");
    CHECK(native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, layer_effect_probe, &probe, &result),
          "original pending mode4 remains reusable");

    player.body.counter_57 = 0x64;
    CHECK(native_arcade_player_placement_hold_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan),
          "prepare first pending hold operation");
    before_plan = plan;
    public_before = player;
    before_result = result;
    CHECK(!native_arcade_player_placement_hold_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "pending hold cannot be replaced by hold");
    CHECK(!native_arcade_player_place_mode4_prepare(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.occupancy, -16144, &plan) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0,
          "pending hold cannot be replaced by mode4");
    CHECK(!native_arcade_player_placement_plan_bind(
              &plan, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, &player.occupancy, &result,
              &probe, sizeof(probe)) &&
              memcmp(&plan, &before_plan, sizeof(plan)) == 0 &&
              memcmp(&player, &public_before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "pending hold rejects rebind without discarding work");
    CHECK(native_arcade_player_placement_finalize(
              &plan, &player.body, &player.lifecycle, &player.progress,
              &player.placement, NULL, NULL, &result),
          "original pending hold remains reusable");

    copied_plan = plan;
    before_plan = copied_plan;
    CHECK(!native_arcade_player_placement_plan_bind(
              &copied_plan, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, &player.occupancy, &result,
              &probe, sizeof(probe)) &&
              memcmp(&copied_plan, &before_plan, sizeof(copied_plan)) == 0,
          "copied stale capability cannot be rebound");
    copied_plan = plan;
    copied_plan._body_slot = &substitute.body;
    before_plan = copied_plan;
    CHECK(!native_arcade_player_placement_plan_bind(
              &copied_plan, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &substitute.body, &player.lifecycle, &player.progress,
              &player.placement, &player.occupancy, &result,
              &probe, sizeof(probe)) &&
              memcmp(&copied_plan, &before_plan, sizeof(copied_plan)) == 0,
          "forged public-slot capability cannot be rebound");
    CHECK(native_arcade_player_placement_plan_bind(
              &plan, course.level->course,
              course.level->arcade_runtime, &course.runtime,
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, &player.occupancy, &result,
              &probe, sizeof(probe)),
          "consumed authentic capability may be rebound");
}

static void test_invalid_plan_bool_representations(void)
{
    CourseFixture course;
    unsigned operation;
    unsigned field;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "invalid plan-bool fixture");
    first_query(course.table, &layer, &x, &y);
    for (operation = 0; operation < 2; ++operation) {
        for (field = 0; field < 2; ++field) {
            PlayerFixture player;
            PlayerFixture before;
            NativeArcadePlayerPlacementPlan plan;
            NativeArcadePlayerPlacementPlan before_plan;
            NativeArcadePlayerPlacementResult result;
            NativeArcadePlayerPlacementResult before_result;
            LayerEffectProbe probe;
            LayerEffectProbe before_probe;
            unsigned char invalid = UINT8_C(0x96);
            bool prepared;

            player_fixture(&player, layer, x, y);
            if (operation != 0) {
                CHECK(commit_mode4(&player, &course, -16144, &result),
                      "prepare valid hold input for invalid bool probe");
                player.body.counter_57 = 0x64;
            }
            probe = (LayerEffectProbe){
                .expected_body_state = player.body.state,
                .expected_animation = player.lifecycle.animation,
                .expected_counter = player.placement.placement_counter_d2,
            };
            memset(&result, 0x7A, sizeof(result));
            CHECK(bind_plan(
                      &plan, &course, &player, &result,
                      &probe, sizeof(probe)),
                  "bind plan before invalid bool probe");
            if (field == 0) {
                memcpy(&plan._busy, &invalid, sizeof(invalid));
            } else {
                memcpy(&plan._pending, &invalid, sizeof(invalid));
            }
            before = player;
            before_result = result;
            before_probe = probe;
            memcpy(&before_plan, &plan, sizeof(before_plan));
            if (operation == 0) {
                prepared = native_arcade_player_place_mode4_prepare(
                    &player.body, &player.lifecycle, &player.progress,
                    &player.placement, course.level->course,
                    course.level->arcade_runtime, &course.runtime,
                    &player.occupancy, -16144, &plan);
            } else {
                prepared = native_arcade_player_placement_hold_prepare(
                    &player.body, &player.lifecycle, &player.progress,
                    &player.placement, course.level->course,
                    course.level->arcade_runtime, &course.runtime,
                    &player.occupancy, -16144, &plan);
            }
            CHECK(!prepared &&
                      memcmp(&plan, &before_plan, sizeof(plan)) == 0 &&
                      memcmp(&player, &before, sizeof(player)) == 0 &&
                      memcmp(&result, &before_result, sizeof(result)) == 0 &&
                      memcmp(&probe, &before_probe, sizeof(probe)) == 0,
                  "%s prepare rejects raw invalid _%s without mutation",
                  operation == 0 ? "mode4" : "hold",
                  field == 0 ? "busy" : "pending");
        }
    }
}

int main(void)
{
    puts("exact mode-4 normal placement fields");
    test_normal_placement(NATIVE_ARCADE_PREVIEW_PRACTICE);
    test_normal_placement(NATIVE_ARCADE_PREVIEW_BEGINNER);
    test_verify12_uj_0_20_runtime_witness();
    test_fallback_source_and_state6();
    puts("projection equality and wrapping counter");
    test_projection_equality_and_wrap();
    puts("decoded selector total failure");
    check_total_failure(NATIVE_ARCADE_PREVIEW_PRACTICE, false);
    check_total_failure(NATIVE_ARCADE_PREVIEW_BEGINNER, false);
    check_total_failure(NATIVE_ARCADE_PREVIEW_PRACTICE, true);
    check_total_failure(NATIVE_ARCADE_PREVIEW_BEGINNER, true);
    puts("floor failure and copy-on-write rollback");
    test_floor_failure_rollback();
    puts("runtime binding and exact target identity");
    test_runtime_binding_adversarial();
    test_target_table_identity();
    test_runtime_snapshot_sealing();
    puts("checked layer-side-effect prepare/finalize seam");
    test_layer_effect_boundary_atomicity();
    test_callback_output_alias_rollback();
    puts("prepare/finalize storage disjointness");
    test_prepare_all_storage_overlaps();
    test_finalize_all_storage_overlaps();
    test_transitive_authority_overlaps();
    test_authority_adjacency();
    test_capability_slot_and_pending_exclusivity();
    test_invalid_plan_bool_representations();
    puts("48/24-body hold, release and occupied retry");
    test_hold_release_and_retry();
    puts("state-7 entry and malformed rollback");
    test_swallowed_entry_and_malformed_rollback();
    puts("release placement hot-path bound");
    test_release_hot_path_bound();
    if (failures != 0) {
        fprintf(stderr, "%d native arcade player placement test(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade player placement tests passed");
    return 0;
}
