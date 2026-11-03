#include "levels_arcade_preview.h"
#include "native_arcade_player_layer_noop.h"
#include "native_arcade_player_placement.h"
#include "native_course_dynamic.h"

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int failures;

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
    NativeCourseDynamicRuntime dynamic;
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
    if (fixture->level == NULL || fixture->level->course == NULL ||
        fixture->level->arcade_runtime == NULL ||
        fixture->level->arcade_runtime->dynamic == NULL) {
        return false;
    }
    input.stream_position_valid = true;
    native_course_dynamic_power_on(&fixture->dynamic);
    return native_course_dynamic_setup(
        &fixture->dynamic, fixture->level->course,
        fixture->level->arcade_runtime->dynamic, input);
}

static int32_t position_word(int16_t word)
{
    uint32_t bits = (uint32_t)(uint16_t)word << 16;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static void first_query(const NativeArcadeRespawnTable *table,
                        uint8_t *layer, int16_t *x, int16_t *y)
{
    *x = table->bytes[0];
    *y = table->bytes[1];
    *layer = table->bytes[2];
}

static void player_fixture(PlayerFixture *player, uint8_t player_index,
                           uint8_t saved_layer, int16_t saved_x,
                           int16_t saved_y)
{
    size_t index;
    memset(player, 0, sizeof(*player));
    player->body.active = NATIVE_ARCADE_BODY_LIVE;
    player->body.index = player_index;
    player->body.state = NATIVE_ARCADE_MARBLE_NORMAL;
    player->body.layer = 3;
    player->body.support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    player->body.counter_57 = 0x64;
    player->body.x = position_word(3);
    player->body.y = position_word(5);
    player->body.z = INT32_C(0x11223344);
    player->body.velocity_x = INT32_C(0x12345678);
    player->body.velocity_y = -INT32_C(0x1234567);
    player->body.velocity_z = INT32_C(0x07654321);
    player->body.previous_x = INT32_C(0x01020304);
    player->body.previous_y = INT32_C(0x05060708);
    player->body.previous_z = INT32_C(0x11121314);
    player->body.last_ground_z = INT32_C(0x21222324);
    player->body.counter_56 = 7;
    player->body.surface_tag = 0x2f;
    native_arcade_player_lifecycle_init(&player->lifecycle);
    player->lifecycle.fatal_selector_20 = -321;
    player->lifecycle.hold_22 = UINT32_C(0x77777777);
    player->lifecycle.hold_26 = UINT32_C(0x88888888);
    player->lifecycle.animation =
        NATIVE_ARCADE_PLAYER_ANIMATION_RECOVERY_LOOP;
    player->lifecycle.animation_cursor = 4;
    player->lifecycle.animation_tick = 17;
    player->lifecycle.animation_rate = 9;
    player->progress.live_layer = player->body.layer;
    player->progress.saved_layer = saved_layer;
    player->progress.saved_cell_x = saved_x;
    player->progress.saved_cell_y = saved_y;
    player->progress.saved_z_q16 = INT32_C(0x31415926);
    player->placement.projection_cross_1e = 1234;
    player->placement.orientation_ca = 0x55;
    player->placement.placement_counter_d2 = 17;
    for (index = 0; index < NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES;
         ++index) {
        player->placement.orientation_74[index] = (int16_t)(100 + index);
        player->placement.orientation_84[index] = (int16_t)(200 + index);
        player->placement.orientation_94[index] = (int16_t)(300 + index);
    }
    player->occupancy.player_count = 2;
    player->occupancy.players[player_index].present = true;
    player->occupancy.players[player_index].word_x = 3;
    player->occupancy.players[player_index].word_y = 5;
}

static int16_t scroll_axis(size_t race)
{
    return race == NATIVE_ARCADE_PREVIEW_PRACTICE ? -16144 : -16152;
}

static void source_query(const CourseFixture *course,
                         NativeArcadeRespawnSource source,
                         uint8_t *layer, int16_t *x, int16_t *y)
{
    const NativeArcadeRespawnTable *table =
        course->level->arcade_runtime->tables->respawn;
    if (source == NATIVE_ARCADE_RESPAWN_NEAREST) {
        first_query(table, layer, x, y);
    } else if (source == NATIVE_ARCADE_RESPAWN_FALLBACK) {
        *layer = course->level->arcade_runtime->race ==
                         NATIVE_ARCADE_RACE_PRACTICE
                     ? 1
                     : 5;
        *x = 0;
        *y = 0;
    } else {
        *layer = UINT8_C(0xFF);
        *x = 77;
        *y = 88;
    }
}

static bool bind_plan(
    NativeArcadePlayerPlacementPlan *plan,
    const CourseFixture *course,
    PlayerFixture *player,
    NativeArcadePlayerPlacementResult *result,
    NativeArcadePlayerLayerNoopBinding *layer_binding)
{
    native_arcade_player_placement_plan_init(plan);
    return native_arcade_player_placement_plan_bind(
        plan, course->level->course, course->level->arcade_runtime,
        &course->dynamic, &player->body, &player->lifecycle,
        &player->progress, &player->placement, &player->occupancy,
        result, layer_binding, sizeof(*layer_binding));
}

static bool prepare_mode4(
    const CourseFixture *course,
    PlayerFixture *player,
    NativeArcadePlayerPlacementResult *result,
    NativeArcadePlayerLayerNoopBinding *layer_binding,
    NativeArcadePlayerPlacementPlan *plan)
{
    return bind_plan(plan, course, player, result, layer_binding) &&
           native_arcade_player_place_mode4_prepare(
               &player->body, &player->lifecycle, &player->progress,
               &player->placement, course->level->course,
               course->level->arcade_runtime, &course->dynamic,
               &player->occupancy, scroll_axis(
                   course->level->arcade_runtime->race), plan);
}

static bool callback_is_exact_noop(
    NativeArcadePlayerLayerNoopBinding *binding,
    NativeArcadePlayerPlacementPreparedView *view,
    bool expected);

static void test_composed_source_matrix(void)
{
    size_t race;
    uint8_t player_index;
    unsigned source;
    for (race = 0; race < NATIVE_ARCADE_PREVIEW_COUNT; ++race) {
        CourseFixture course;
        NativeArcadePlayerLayerNoopBinding layer_binding = {0};
        CHECK(course_fixture(&course, race),
              "composed source course %zu", race);
        CHECK(native_arcade_player_layer_noop_bind(
                  &layer_binding, course.level->course,
                  course.level->arcade_runtime),
              "bind composed source race %zu", race);
        for (player_index = 0; player_index < 2; ++player_index) {
            for (source = NATIVE_ARCADE_RESPAWN_NEAREST;
                 source <= NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE; ++source) {
                PlayerFixture player;
                PlayerFixture before;
                NativeArcadePlayerPlacementPlan plan;
                NativeArcadePlayerPlacementPlan plan_before;
                NativeArcadePlayerPlacementPreparedView view;
                NativeArcadePlayerPlacementResult result;
                NativeArcadePlayerPlacementResult result_before;
                NativeArcadePlayerLayerNoopBinding binding_before;
                uint8_t layer;
                int16_t x;
                int16_t y;
                uint16_t counter;
                uint8_t expected_cue;
                source_query(&course, (NativeArcadeRespawnSource)source,
                             &layer, &x, &y);
                player_fixture(&player, player_index, layer, x, y);
                before = player;
                memset(&result, 0xA5, sizeof(result));
                result_before = result;
                binding_before = layer_binding;
                counter = player.placement.placement_counter_d2;
                CHECK(prepare_mode4(
                          &course, &player, &result, &layer_binding, &plan) &&
                          memcmp(&player, &before, sizeof(player)) == 0 &&
                          memcmp(&result, &result_before, sizeof(result)) == 0 &&
                          native_arcade_player_placement_plan_view(
                              &plan, &view),
                      "prepare race/player/source %zu/%u/%u",
                      race, player_index, source);
                CHECK(view.target != NULL &&
                          view.target->source ==
                              (NativeArcadeRespawnSource)source &&
                          view.transition ==
                              NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED &&
                          view.body->state == before.body.state &&
                          view.lifecycle->animation ==
                              before.lifecycle.animation &&
                          view.lifecycle->animation_cursor ==
                              before.lifecycle.animation_cursor &&
                          view.state->placement_counter_d2 == counter,
                      "prepared prefix race/player/source %zu/%u/%u",
                      race, player_index, source);
                expected_cue = view.body->counter_57 == UINT8_C(0x65)
                                   ? NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL
                                   : NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY;
                plan_before = plan;
                CHECK(callback_is_exact_noop(
                          &layer_binding, &view, true) &&
                          memcmp(&plan, &plan_before, sizeof(plan)) == 0 &&
                          memcmp(&player, &before, sizeof(player)) == 0 &&
                          memcmp(&result, &result_before,
                                 sizeof(result)) == 0 &&
                          memcmp(&layer_binding, &binding_before,
                                 sizeof(layer_binding)) == 0,
                      "exact no-op prefix race/player/source %zu/%u/%u",
                      race, player_index, source);
                CHECK(native_arcade_player_placement_finalize(
                          &plan, &player.body, &player.lifecycle,
                          &player.progress, &player.placement,
                          native_arcade_player_layer_noop,
                          &layer_binding, &result) &&
                          result.transition ==
                              NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED &&
                          result.cue == expected_cue &&
                          result.target.source ==
                              (NativeArcadeRespawnSource)source &&
                          player.lifecycle.animation ==
                              NATIVE_ARCADE_PLAYER_ANIMATION_NONE &&
                          player.lifecycle.animation_cursor == 0 &&
                          !player.lifecycle.recovery_active &&
                          player.body.state ==
                              NATIVE_ARCADE_MARBLE_RESPAWNING &&
                          player.placement.placement_counter_d2 ==
                              (uint16_t)(counter + 1) &&
                          memcmp(&layer_binding, &binding_before,
                                 sizeof(layer_binding)) == 0,
                      "finalize race/player/source %zu/%u/%u",
                      race, player_index, source);
            }
        }
    }
}

static NativeArcadePlayerPlacementPreparedView direct_view(
    const NativeArcadeRuntime *runtime,
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state,
    NativeArcadeRespawnTarget *target)
{
    NativeArcadePlayerPlacementPreparedView view;
    memset(&view, 0, sizeof(view));
    view.body = body;
    view.lifecycle = lifecycle;
    view.progress = progress;
    view.state = state;
    view.target = target;
    view.transition = NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED;
    view.target_valid = true;
    view.requires_layer_side_effect = true;
    view.runtime_race = runtime->race;
    view.runtime_identity = runtime->identity;
    view.tables_identity = runtime->tables_identity;
    return view;
}

static bool callback_is_exact_noop(
    NativeArcadePlayerLayerNoopBinding *binding,
    NativeArcadePlayerPlacementPreparedView *view,
    bool expected)
{
    NativeArcadePlayerLayerNoopBinding binding_before;
    NativeArcadePlayerPlacementPreparedView view_before;
    NativeArcadeBody body_before;
    NativeArcadePlayerLifecycle lifecycle_before;
    NativeArcadeProgress progress_before;
    NativeArcadePlayerPlacementState state_before;
    NativeArcadeRespawnTarget target_before;
    bool accepted;
    if (binding != NULL) {
        memcpy(&binding_before, binding, sizeof(binding_before));
    }
    if (view != NULL) {
        memcpy(&view_before, view, sizeof(view_before));
        if (view->body != NULL) {
            memcpy(&body_before, view->body, sizeof(body_before));
        }
        if (view->lifecycle != NULL) {
            memcpy(&lifecycle_before, view->lifecycle,
                   sizeof(lifecycle_before));
        }
        if (view->progress != NULL) {
            memcpy(&progress_before, view->progress,
                   sizeof(progress_before));
        }
        if (view->state != NULL) {
            memcpy(&state_before, view->state, sizeof(state_before));
        }
        if (view->target != NULL) {
            memcpy(&target_before, view->target, sizeof(target_before));
        }
    }
    accepted = native_arcade_player_layer_noop(binding, view);
    return accepted == expected &&
           (binding == NULL ||
            memcmp(binding, &binding_before, sizeof(binding_before)) == 0) &&
           (view == NULL ||
            (memcmp(view, &view_before, sizeof(view_before)) == 0 &&
             (view->body == NULL ||
              memcmp(view->body, &body_before, sizeof(body_before)) == 0) &&
             (view->lifecycle == NULL ||
              memcmp(view->lifecycle, &lifecycle_before,
                     sizeof(lifecycle_before)) == 0) &&
             (view->progress == NULL ||
              memcmp(view->progress, &progress_before,
                     sizeof(progress_before)) == 0) &&
             (view->state == NULL ||
              memcmp(view->state, &state_before, sizeof(state_before)) == 0) &&
             (view->target == NULL ||
              memcmp(view->target, &target_before,
                     sizeof(target_before)) == 0)));
}

static void test_all_layers_states_and_view_rejection(void)
{
    size_t race;
    for (race = 0; race < NATIVE_ARCADE_PREVIEW_COUNT; ++race) {
        CourseFixture course;
        NativeArcadePlayerLayerNoopBinding binding = {0};
        NativeArcadePlayerLayerNoopBinding before;
        NativeArcadeBody body = {0};
        NativeArcadePlayerLifecycle lifecycle = {0};
        NativeArcadeProgress progress = {0};
        NativeArcadePlayerPlacementState state = {0};
        NativeArcadeRespawnTarget target = {0};
        NativeArcadePlayerPlacementPreparedView view;
        unsigned layer;
        static const uint8_t states[] = {
            NATIVE_ARCADE_MARBLE_NORMAL,
            NATIVE_ARCADE_MARBLE_RESPAWNING,
            NATIVE_ARCADE_MARBLE_SWALLOWED,
        };
        size_t state_index;
        CHECK(course_fixture(&course, race) &&
                  native_arcade_player_layer_noop_bind(
                      &binding, course.level->course,
                      course.level->arcade_runtime),
              "direct-view binding race %zu", race);
        before = binding;
        view = direct_view(course.level->arcade_runtime, &body, &lifecycle,
                           &progress, &state, &target);
        for (state_index = 0;
             state_index < sizeof(states) / sizeof(states[0]);
             ++state_index) {
            body.state = states[state_index];
            for (layer = 0; layer <= UINT8_MAX; ++layer) {
                target.layer = (uint8_t)layer;
                CHECK(callback_is_exact_noop(&binding, &view, true),
                      "race/state/layer %zu/%u/%u is exact no-op",
                      race, body.state, layer);
            }
        }
        CHECK(memcmp(&binding, &before, sizeof(binding)) == 0,
              "direct no-op keeps binding byte-exact race %zu", race);

        view.runtime_identity ^= UINT64_C(1);
        CHECK(callback_is_exact_noop(&binding, &view, false),
              "runtime identity mismatch rejects");
        view = direct_view(course.level->arcade_runtime, &body, &lifecycle,
                           &progress, &state, &target);
        view.tables_identity ^= UINT64_C(1);
        CHECK(callback_is_exact_noop(&binding, &view, false),
              "tables identity mismatch rejects");
        view = direct_view(course.level->arcade_runtime, &body, &lifecycle,
                           &progress, &state, &target);
        view.runtime_race = UINT8_C(2);
        CHECK(callback_is_exact_noop(&binding, &view, false),
              "non-P/B race mismatch rejects");
        view = direct_view(course.level->arcade_runtime, &body, &lifecycle,
                           &progress, &state, &target);
        view.transition = NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING;
        CHECK(callback_is_exact_noop(&binding, &view, false),
              "non-callback transition rejects");
        view = direct_view(course.level->arcade_runtime, &body, &lifecycle,
                           &progress, &state, &target);
        view.target = NULL;
        CHECK(callback_is_exact_noop(&binding, &view, false),
              "missing prepared target rejects");
        CHECK(callback_is_exact_noop(NULL, &view, false) &&
                  callback_is_exact_noop(&binding, NULL, false),
              "null binding/view rejects");
    }
}

static void test_binding_and_bool_adversaries(void)
{
    CourseFixture practice;
    CourseFixture beginner;
    NativeArcadePlayerLayerNoopBinding practice_binding = {0};
    NativeArcadePlayerLayerNoopBinding beginner_binding = {0};
    NativeArcadePlayerLayerNoopBinding copied;
    NativeArcadePlayerLayerNoopBinding tampered;
    NativeArcadeBody body = {0};
    NativeArcadePlayerLifecycle lifecycle = {0};
    NativeArcadeProgress progress = {0};
    NativeArcadePlayerPlacementState state = {0};
    NativeArcadeRespawnTarget target = {0};
    NativeArcadePlayerPlacementPreparedView view;
    NativeArcadePlayerLayerNoopBinding failed_binding;
    NativeArcadePlayerLayerNoopBinding failed_before;
    NativeArcadeRuntime malformed_runtime;
    unsigned char invalid = UINT8_C(0x96);
    size_t byte_index;
    CHECK(course_fixture(&practice, NATIVE_ARCADE_PREVIEW_PRACTICE) &&
              course_fixture(&beginner, NATIVE_ARCADE_PREVIEW_BEGINNER) &&
              native_arcade_player_layer_noop_bind(
                  &practice_binding, practice.level->course,
                  practice.level->arcade_runtime) &&
              native_arcade_player_layer_noop_bind(
                  &beginner_binding, beginner.level->course,
                  beginner.level->arcade_runtime),
          "adversarial bindings");
    view = direct_view(practice.level->arcade_runtime, &body, &lifecycle,
                       &progress, &state, &target);
    CHECK(callback_is_exact_noop(&beginner_binding, &view, false),
          "cross-race binding rejects");
    copied = practice_binding;
    CHECK(callback_is_exact_noop(&copied, &view, false),
          "byte-copied address-bound binding rejects");
    for (byte_index = 0; byte_index < sizeof(tampered.opaque);
         ++byte_index) {
        tampered = practice_binding;
        tampered.opaque[byte_index] ^= UINT8_C(1);
        CHECK(callback_is_exact_noop(&tampered, &view, false),
              "tampered opaque binding byte %zu rejects", byte_index);
    }
    memset(&failed_binding, 0xA5, sizeof(failed_binding));
    failed_before = failed_binding;
    malformed_runtime = *practice.level->arcade_runtime;
    malformed_runtime.race = NATIVE_ARCADE_RACE_BEGINNER;
    CHECK(!native_arcade_player_layer_noop_bind(
              &failed_binding, practice.level->course,
              &malformed_runtime) &&
              memcmp(&failed_binding, &failed_before,
                     sizeof(failed_binding)) == 0,
          "cross-race runtime bind fails without touching output");
    memcpy(&view.target_valid, &invalid, sizeof(invalid));
    CHECK(callback_is_exact_noop(&practice_binding, &view, false),
          "invalid target-valid representation rejects before conversion");
    view = direct_view(practice.level->arcade_runtime, &body, &lifecycle,
                       &progress, &state, &target);
    memcpy(&view.requires_layer_side_effect, &invalid, sizeof(invalid));
    CHECK(callback_is_exact_noop(&practice_binding, &view, false),
          "invalid requires-side-effect representation rejects safely");
}

typedef union AliasArena {
    max_align_t alignment;
    unsigned char bytes[512];
} AliasArena;

static void test_binding_authority_aliases(void)
{
    CourseFixture course;
    unsigned layout;
    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "binding alias course");
    for (layout = 0; layout < 4; ++layout) {
        AliasArena arena;
        NativeArcadeRuntime runtime = *course.level->arcade_runtime;
        NativeArcadeRaceTables *tables;
        NativeArcadePlayerLayerNoopBinding *binding;
        AliasArena before;
        size_t table_offset = 256;
        size_t binding_offset;
        bool expected;
        memset(&arena, 0, sizeof(arena));
        if (layout == 0) {
            binding_offset = table_offset;
            expected = false;
        } else if (layout == 1) {
            binding_offset = table_offset +
                             sizeof(NativeArcadeRaceTables) - 8;
            expected = false;
        } else if (layout == 2) {
            binding_offset = table_offset -
                             sizeof(NativeArcadePlayerLayerNoopBinding) + 16;
            expected = false;
        } else {
            binding_offset = table_offset -
                             sizeof(NativeArcadePlayerLayerNoopBinding);
            expected = true;
        }
        tables = (NativeArcadeRaceTables *)(void *)&arena.bytes[table_offset];
        binding = (NativeArcadePlayerLayerNoopBinding *)(void *)
            &arena.bytes[binding_offset];
        *tables = *course.level->arcade_runtime->tables;
        runtime.tables = tables;
        before = arena;
        CHECK(native_arcade_player_layer_noop_bind(
                  binding, course.level->course, &runtime) == expected,
              "binding/table alias layout %u", layout);
        if (!expected) {
            CHECK(memcmp(&arena, &before, sizeof(arena)) == 0 &&
                      native_arcade_runtime_validate(
                          &runtime, course.level->course,
                          NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS),
                  "rejected alias layout %u preserves authority", layout);
        }
    }
}

static void test_cross_binding_finalize_veto(void)
{
    CourseFixture practice;
    CourseFixture beginner;
    PlayerFixture player;
    PlayerFixture before;
    NativeArcadePlayerLayerNoopBinding beginner_binding = {0};
    NativeArcadePlayerLayerNoopBinding binding_before;
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementPlan plan_before;
    NativeArcadePlayerPlacementPreparedView view;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult result_before;
    uint8_t layer;
    int16_t x;
    int16_t y;
    CHECK(course_fixture(&practice, NATIVE_ARCADE_PREVIEW_PRACTICE) &&
              course_fixture(&beginner, NATIVE_ARCADE_PREVIEW_BEGINNER) &&
              native_arcade_player_layer_noop_bind(
                  &beginner_binding, beginner.level->course,
                  beginner.level->arcade_runtime),
          "cross-binding veto fixtures");
    first_query(practice.level->arcade_runtime->tables->respawn,
                &layer, &x, &y);
    player_fixture(&player, 0, layer, x, y);
    memset(&result, 0x5A, sizeof(result));
    before = player;
    result_before = result;
    binding_before = beginner_binding;
    CHECK(prepare_mode4(
              &practice, &player, &result, &beginner_binding, &plan),
          "cross-binding veto prepare");
    plan_before = plan;
    CHECK(!native_arcade_player_placement_finalize(
                  &plan, &player.body, &player.lifecycle,
                  &player.progress, &player.placement,
                  native_arcade_player_layer_noop,
                  &beginner_binding, &result) &&
              memcmp(&plan, &plan_before, sizeof(plan)) == 0 &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0 &&
              memcmp(&beginner_binding, &binding_before,
                     sizeof(beginner_binding)) == 0 &&
              native_arcade_player_placement_plan_view(&plan, &view),
          "cross-race callback veto preserves pending transaction");
}

static void test_occupied_retry(void)
{
    size_t race;
    uint8_t player_index;
    for (race = 0; race < NATIVE_ARCADE_PREVIEW_COUNT; ++race) {
        CourseFixture course;
        NativeArcadePlayerLayerNoopBinding binding = {0};
        CHECK(course_fixture(&course, race) &&
                  native_arcade_player_layer_noop_bind(
                      &binding, course.level->course,
                      course.level->arcade_runtime),
              "retry fixture race %zu", race);
        for (player_index = 0; player_index < 2; ++player_index) {
            PlayerFixture player;
            NativeArcadePlayerPlacementPlan plan;
            NativeArcadePlayerPlacementPreparedView view;
            NativeArcadePlayerPlacementResult result;
            uint8_t other = player_index == 0 ? 1 : 0;
            uint16_t counter;
            player_fixture(&player, player_index, UINT8_C(0xFF), 1, 1);
            player.body.counter_57 = 0x65;
            CHECK(prepare_mode4(&course, &player, &result,
                                &binding, &plan) &&
                      native_arcade_player_placement_finalize(
                          &plan, &player.body, &player.lifecycle,
                          &player.progress, &player.placement,
                          native_arcade_player_layer_noop,
                          &binding, &result),
                  "initial special placement race/player %zu/%u",
                  race, player_index);
            player.body.counter_57 = 1;
            player.occupancy.players[other].present = true;
            player.occupancy.players[other].word_x = 0;
            player.occupancy.players[other].word_y = 0;
            counter = player.placement.placement_counter_d2;
            CHECK(bind_plan(&plan, &course, &player, &result, &binding) &&
                      native_arcade_player_placement_hold_prepare(
                          &player.body, &player.lifecycle,
                          &player.progress, &player.placement,
                          course.level->course,
                          course.level->arcade_runtime, &course.dynamic,
                          &player.occupancy, scroll_axis(race), &plan) &&
                      native_arcade_player_placement_plan_view(
                          &plan, &view) &&
                      view.transition ==
                          NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED &&
                      view.state->placement_counter_d2 == counter &&
                      native_arcade_player_layer_noop(&binding, &view) &&
                      native_arcade_player_placement_finalize(
                          &plan, &player.body, &player.lifecycle,
                          &player.progress, &player.placement,
                          native_arcade_player_layer_noop,
                          &binding, &result) &&
                      result.transition ==
                          NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED &&
                      result.target.source ==
                          NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE &&
                      player.placement.placement_counter_d2 ==
                          (uint16_t)(counter + 1),
                  "occupied retry race/player %zu/%u", race, player_index);
        }
    }
}

static void test_state7_and_uj_witness(void)
{
    CourseFixture course;
    PlayerFixture player;
    NativeArcadePlayerLayerNoopBinding binding = {0};
    NativeArcadePlayerPlacementPlan plan;
    NativeArcadePlayerPlacementResult result;
    uint8_t layer;
    int16_t x;
    int16_t y;
    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_BEGINNER) &&
              native_arcade_player_layer_noop_bind(
                  &binding, course.level->course,
                  course.level->arcade_runtime),
          "state7 fixture");
    first_query(course.level->arcade_runtime->tables->respawn,
                &layer, &x, &y);
    player_fixture(&player, 1, layer, x, y);
    player.body.state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    player.body.counter_57 = 0x65;
    CHECK(prepare_mode4(&course, &player, &result, &binding, &plan) &&
              native_arcade_player_placement_finalize(
                  &plan, &player.body, &player.lifecycle,
                  &player.progress, &player.placement,
                  native_arcade_player_layer_noop, &binding, &result) &&
              player.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING,
          "state7 crosses exact P/B no-op boundary");

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE) &&
              native_arcade_player_layer_noop_bind(
                  &binding, course.level->course,
                  course.level->arcade_runtime),
          "uj_0_20 fixture");
    player_fixture(&player, 0, 3, 67, 57);
    CHECK(prepare_mode4(&course, &player, &result, &binding, &plan) &&
              native_arcade_player_placement_finalize(
                  &plan, &player.body, &player.lifecycle,
                  &player.progress, &player.placement,
                  native_arcade_player_layer_noop, &binding, &result) &&
              result.target.source == NATIVE_ARCADE_RESPAWN_NEAREST &&
              result.target.word_x == 532 &&
              result.target.word_y == 460 &&
              result.target.layer == 3 &&
              player.body.x == position_word(532) &&
              player.body.y == position_word(460) &&
              player.body.z == INT32_C(0x3fdc0000),
          "uj_0_20 remains exact through P/B no-op owner");
}

int main(void)
{
    puts("Practice/Beginner composed source/player matrix");
    test_composed_source_matrix();
    puts("every target layer and pre-tail player state");
    test_all_layers_states_and_view_rejection();
    puts("binding, bool and authority adversaries");
    test_binding_and_bool_adversaries();
    test_binding_authority_aliases();
    puts("cross-race veto, occupied retry, state7 and uj_0_20");
    test_cross_binding_finalize_veto();
    test_occupied_retry();
    test_state7_and_uj_witness();
    if (failures != 0) {
        fprintf(stderr, "%d native arcade player layer-noop test(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade player layer-noop tests passed");
    return 0;
}
