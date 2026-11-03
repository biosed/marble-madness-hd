#include "levels_arcade_preview.h"
#include "native_arcade_player_placement.h"
#include "native_arcade_runtime.h"
#include "native_course_dynamic.h"

#include <limits.h>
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
    uint8_t layer;
    int16_t x;
    int16_t y;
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
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, scroll, &result),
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
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16144, &result) &&
              result.target_valid &&
              result.target.source == NATIVE_ARCADE_RESPAWN_FALLBACK &&
              result.target.layer == 0,
          "fallback source remains distinguishable from nearest/failure");

    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    player.body.state = NATIVE_ARCADE_MARBLE_STATE_6;
    player.body.active = NATIVE_ARCADE_BODY_LIVE;
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16144, &result) &&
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
    CHECK(native_arcade_player_place_mode4(
              &probe.body, &probe.lifecycle, &probe.progress,
              &probe.placement, course.level->course, &course.overlay,
              course.table, &probe.occupancy, -16144, &result),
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
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16144, &result),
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
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16000, &result),
          "decoded total failure succeeds %zu/%d", index, saturated);
    CHECK(result.target.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE &&
              result.target.record_index == -1 &&
              result.target.position_x == 0 && result.target.position_y == 0 &&
              result.target.word_x == 0 && result.target.word_y == 0 &&
              result.target.layer == UINT8_C(0xFF),
          "total-failure target value %zu/%d", index, saturated);
    CHECK(player.body.x == 0 && player.body.y == 0 && player.body.z == 0 &&
              player.body.layer == UINT8_C(0xFF) &&
              player.progress.live_layer == UINT8_C(0xFF) &&
              result.cue == NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY,
          "total-failure placement consequence %zu/%d", index, saturated);
}

static NativeCourseCornerOverlayResult unresolved_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    (void)context;
    (void)patch_id;
    (void)cell_index;
    (void)corner_index;
    (void)delta_q;
    return NATIVE_COURSE_CORNER_UNRESOLVED;
}

static bool synthetic_current(
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseAsset *asset)
{
    return overlay != NULL && overlay->context == asset &&
           overlay->lookup == unresolved_lookup;
}

static void test_floor_failure_rollback(void)
{
    CourseFixture course;
    PlayerFixture player;
    PlayerFixture before;
    NativeArcadePlayerPlacementResult result;
    NativeArcadePlayerPlacementResult result_before;
    NativeCourseCornerOverlay unresolved;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "rollback course fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    unresolved.context = course.level->course;
    unresolved.lookup = unresolved_lookup;
    unresolved.identity = 1;
    unresolved.generation = 1;
    unresolved.validate_current = synthetic_current;
    memset(&result, 0xA5, sizeof(result));
    result_before = result;
    before = player;
    CHECK(!native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &unresolved,
              course.table, &player.occupancy, -16152, &result),
          "unresolved normal placement fails");
    CHECK(memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0,
          "unresolved floor publishes no value or result prefix");

    player_fixture(&player, UINT8_C(0xFF), 1, 1);
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &unresolved,
              course.table, &player.occupancy, -16152, &result) &&
              result.target.source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE &&
              player.body.z == 0,
          "decoded total failure is distinct from unresolved course corners");

    player_fixture(&player, layer, x, y);
    before = player;
    memset(&result, 0x5A, sizeof(result));
    result_before = result;
    unresolved.context = NULL;
    CHECK(!native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &unresolved,
              course.table, &player.occupancy, -16152, &result) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &result_before, sizeof(result)) == 0,
          "non-current overlay fails atomically");
}

static void run_hold(PlayerFixture *player,
                     const CourseFixture *course,
                     unsigned bodies,
                     NativeArcadePlayerPlacementResult *result)
{
    unsigned body;
    for (body = 0; body < bodies; ++body) {
        CHECK(native_arcade_player_placement_hold_body(
                  &player->body, &player->lifecycle, &player->progress,
                  &player->placement, course->level->course,
                  &course->overlay, course->table, &player->occupancy,
                  -16144, result),
              "hold body %u/%u", body + 1, bodies);
    }
}

static void test_hold_release_and_retry(void)
{
    CourseFixture course;
    PlayerFixture ordinary;
    PlayerFixture special;
    NativeArcadePlayerPlacementResult result;
    uint8_t layer;
    int16_t x;
    int16_t y;
    uint16_t count;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_PRACTICE),
          "hold course fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&ordinary, layer, x, y);
    CHECK(native_arcade_player_place_mode4(
              &ordinary.body, &ordinary.lifecycle, &ordinary.progress,
              &ordinary.placement, course.level->course, &course.overlay,
              course.table, &ordinary.occupancy, -16144, &result),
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
    CHECK(native_arcade_player_place_mode4(
              &special.body, &special.lifecycle, &special.progress,
              &special.placement, course.level->course, &course.overlay,
              course.table, &special.occupancy, -16144, &result),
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
    run_hold(&special, &course, 1, &result);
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
    NativeArcadeRespawnTable bad_table;
    uint8_t layer;
    int16_t x;
    int16_t y;

    CHECK(course_fixture(&course, NATIVE_ARCADE_PREVIEW_BEGINNER),
          "swallowed course fixture");
    first_query(course.table, &layer, &x, &y);
    player_fixture(&player, layer, x, y);
    player.body.state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    player.body.counter_57 = 0x65;
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16152, &result) &&
              player.body.state == NATIVE_ARCADE_MARBLE_RESPAWNING,
          "mode 4 accepts an enclosing-transaction-validated state 7");

    player_fixture(&player, layer, x, y);
    player.body.layer ^= 1;
    before = player;
    memset(&result, 0xC3, sizeof(result));
    before_result = result;
    CHECK(!native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16152, &result) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "incoherent live layer fails without a prefix");

    player_fixture(&player, layer, x, y);
    CHECK(native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16152, &result),
          "placement before malformed hold");
    player.body.counter_57 = 99;
    before = player;
    memset(&result, 0x3C, sizeof(result));
    before_result = result;
    CHECK(!native_arcade_player_placement_hold_body(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16152, &result) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "malformed raw hold counter fails atomically");

    player_fixture(&player, layer, x, y);
    player.occupancy.player_count = 3;
    before = player;
    memset(&result, 0x4D, sizeof(result));
    before_result = result;
    CHECK(!native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              course.table, &player.occupancy, -16152, &result) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "malformed occupancy publishes no placement or result prefix");

    player_fixture(&player, layer, x, y);
    bad_table = *course.table;
    bad_table.identity ^= UINT64_C(1);
    before = player;
    memset(&result, 0xB2, sizeof(result));
    before_result = result;
    CHECK(!native_arcade_player_place_mode4(
              &player.body, &player.lifecycle, &player.progress,
              &player.placement, course.level->course, &course.overlay,
              &bad_table, &player.occupancy, -16152, &result) &&
              memcmp(&player, &before, sizeof(player)) == 0 &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "bad respawn binding publishes no placement or result prefix");
}

int main(void)
{
    puts("exact mode-4 normal placement fields");
    test_normal_placement(NATIVE_ARCADE_PREVIEW_PRACTICE);
    test_normal_placement(NATIVE_ARCADE_PREVIEW_BEGINNER);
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
    puts("48/24-body hold, release and occupied retry");
    test_hold_release_and_retry();
    puts("state-7 entry and malformed rollback");
    test_swallowed_entry_and_malformed_rollback();
    if (failures != 0) {
        fprintf(stderr, "%d native arcade player placement test(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade player placement tests passed");
    return 0;
}
