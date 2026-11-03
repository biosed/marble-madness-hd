#include "native_arcade_barrier.h"
#include "native_course_arcade_dynamic_sidecars.h"
#include "native_course_arcade_preview_beginner.h"
#include "native_course_arcade_preview_practice.h"
#include "native_course_dynamic.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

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

typedef struct DynamicFixture {
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicSnapshot snapshot;
    NativeCourseCornerOverlay overlay;
} DynamicFixture;

typedef struct TestOverlay {
    const NativeCourseAsset *course;
    bool current;
    bool unresolved;
} TestOverlay;

typedef struct OrderedOverlay {
    const NativeCourseAsset *course;
    uint16_t columns;
    int32_t low_delta_q;
    int32_t high_delta_q;
    int32_t high_column;
    int32_t high_row;
} OrderedOverlay;

static int32_t fixed_from_word(int16_t word, uint16_t fraction)
{
    uint32_t bits = ((uint32_t)(uint16_t)word << 16) | fraction;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static NativeCourseCornerOverlayResult test_overlay_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner, int32_t *delta_q)
{
    const TestOverlay *test = context;
    (void)patch_id;
    (void)cell_index;
    (void)corner;
    if (test->unresolved) return NATIVE_COURSE_CORNER_UNRESOLVED;
    (void)delta_q;
    return NATIVE_COURSE_CORNER_UNBOUND;
}

static bool test_overlay_current(const NativeCourseCornerOverlay *overlay,
                                 const NativeCourseAsset *course)
{
    const TestOverlay *test = overlay->context;
    return test != NULL && test->current && test->course == course;
}

static NativeCourseCornerOverlay make_test_overlay(TestOverlay *test)
{
    NativeCourseCornerOverlay overlay = {
        test,
        test_overlay_lookup,
        UINT64_C(0x4152434144454252),
        1,
        test_overlay_current,
    };
    return overlay;
}

static NativeCourseCornerOverlayResult ordered_overlay_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner, int32_t *delta_q)
{
    const OrderedOverlay *ordered = context;
    int32_t column;
    int32_t row;
    (void)corner;
    if (patch_id != 0 || ordered->columns == 0) {
        return NATIVE_COURSE_CORNER_UNRESOLVED;
    }
    column = (int32_t)(cell_index % ordered->columns);
    row = (int32_t)(cell_index / ordered->columns);
    *delta_q = column == ordered->high_column && row == ordered->high_row
                   ? ordered->high_delta_q
                   : ordered->low_delta_q;
    return NATIVE_COURSE_CORNER_VALUE;
}

static bool ordered_overlay_current(const NativeCourseCornerOverlay *overlay,
                                    const NativeCourseAsset *course)
{
    const OrderedOverlay *ordered = overlay->context;
    return ordered != NULL && ordered->course == course;
}

static bool dynamic_fixture_setup(
    DynamicFixture *fixture, const NativeCourseAsset *course,
    const NativeCourseDynamicSidecar *sidecar, int16_t stream_position)
{
    NativeCourseDynamicInput input = {0};
    input.stream_position_valid = true;
    input.stream_position = stream_position;
    native_course_dynamic_power_on(&fixture->runtime);
    if (!native_course_dynamic_setup(&fixture->runtime, course, sidecar,
                                     input) ||
        !native_course_dynamic_snapshot(&fixture->runtime,
                                        &fixture->snapshot)) {
        return false;
    }
    fixture->overlay = native_course_dynamic_snapshot_overlay_current(
        &fixture->snapshot);
    return true;
}

static NativeArcadeBarrierBody body_from_words(
    int16_t x, int16_t y, int16_t z,
    int16_t start_x, int16_t start_y, int16_t start_z,
    int32_t velocity_x, int32_t velocity_y, int32_t velocity_z)
{
    NativeArcadeBarrierBody body = {
        fixed_from_word(x, UINT16_C(0xa55a)),
        fixed_from_word(y, UINT16_C(0x5aa5)),
        fixed_from_word(z, UINT16_C(0xc33c)),
        velocity_x,
        velocity_y,
        velocity_z,
        fixed_from_word(start_x, UINT16_C(0x1357)),
        fixed_from_word(start_y, UINT16_C(0x2468)),
        fixed_from_word(start_z, UINT16_C(0x369c)),
    };
    return body;
}

static void test_provider_contract(
    const NativeCourseAsset *practice, const NativeCourseAsset *beginner)
{
    NativeArcadeBarrierProvider practice_provider;
    NativeArcadeBarrierProvider beginner_provider;
    NativeArcadeBarrierProvider sentinel = {
        (const NativeCourseAsset *)(uintptr_t)1,
        UINT64_MAX,
        SIZE_MAX,
        UINT32_MAX,
        UINT32_MAX,
        true,
    };
    NativeArcadeBarrierProvider unchanged = sentinel;
    NativeCourseAsset unsupported = *beginner;

    puts("provider validation and typed unsupported geometry");
    CHECK(native_arcade_barrier_provider_init(practice, &practice_provider) ==
              NATIVE_ARCADE_BARRIER_OK &&
              practice_provider.proxy_walls,
          "Practice initializes with proxy walls");
    CHECK(native_arcade_barrier_provider_init(beginner, &beginner_provider) ==
              NATIVE_ARCADE_BARRIER_OK &&
              !beginner_provider.proxy_walls,
          "Beginner initializes terrain-only");

    unsupported.course_id = NATIVE_COURSE_ID_INTERMEDIATE;
    unsupported.content_hash = native_course_content_hash(&unsupported);
    CHECK(native_arcade_barrier_provider_init(&unsupported, &sentinel) ==
              NATIVE_ARCADE_BARRIER_UNSUPPORTED_COURSE &&
              memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0,
          "unsupported race leaves the provider untouched");

    unsupported = *beginner;
    unsupported.required_features |= NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE;
    unsupported.content_hash = native_course_content_hash(&unsupported);
    CHECK(native_arcade_barrier_provider_init(&unsupported, &sentinel) ==
              NATIVE_ARCADE_BARRIER_UNSUPPORTED_GEOMETRY &&
              memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0,
          "an unproved geometry family is unsupported, atomically");

    unsupported = *practice;
    unsupported.required_features &=
        ~(uint32_t)NATIVE_COURSE_FEATURE_TERRAIN_RISERS;
    unsupported.content_hash = native_course_content_hash(&unsupported);
    CHECK(native_arcade_barrier_provider_init(&unsupported, &sentinel) ==
              NATIVE_ARCADE_BARRIER_UNSUPPORTED_GEOMETRY &&
              memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0,
          "Practice without retained raw-zero authority is unsupported");
}

static void test_beginner_terrain(
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *overlay)
{
    NativeArcadeBarrierResult result;
    NativeArcadeBarrierBody body;
    NativeArcadeBarrierBody original;

    puts("Beginner live axes, corner and arbitrary fixed-point bits");
    /* Live MAME word vector: {523,496} <- {524,496}, z=16220. */
    body = body_from_words(523, 496, 16220, 524, 496, 16220,
                           -INT32_C(0x12345), INT32_C(0x23456),
                           -INT32_C(0x34567));
    original = body;
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK,
          "Beginner live X vector resolves");
    CHECK(result.terrain_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.proxy_restore_axes == 0 &&
              result.restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.grid_dirty,
          "Beginner live X vector reports only X and dirty grid");
    CHECK(result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_C(0x12345) &&
              result.body.y == original.y &&
              result.body.z == original.z &&
              result.body.velocity_y == original.velocity_y &&
              result.body.velocity_z == original.velocity_z &&
              result.body.body_start_x == original.body_start_x &&
              result.body.body_start_y == original.body_start_y &&
              result.body.body_start_z == original.body_start_z &&
              memcmp(&body, &original, sizeof(body)) == 0,
          "X restore preserves fractional, Z, tangent and input bits");

    /* Live MAME word vector with both decoded reflections. */
    body = body_from_words(499, 573, 16248, 500, 572, 16248,
                           -INT32_C(0x34567), INT32_C(0x45678),
                           INT32_C(0x56789));
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes ==
                  (NATIVE_COURSE_BARRIER_AXIS_X |
                   NATIVE_COURSE_BARRIER_AXIS_Y) &&
              result.body.x == body.body_start_x &&
              result.body.y == body.body_start_y &&
              result.body.velocity_x == INT32_C(0x34567) &&
              result.body.velocity_y == -INT32_C(0x45678),
          "live two-axis vector restores both full Q19 values");

    /* Authored corner at (14,17): no cardinal edge supplies these axes. */
    body = body_from_words(13 * 8 + 6, 16 * 8 + 5, 0x4000 - 7,
                           13 * 8 + 6, 16 * 8 + 4, 0x4000 - 7,
                           INT32_C(0x11111), INT32_C(0x22222),
                           INT32_MIN);
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes ==
                  (NATIVE_COURSE_BARRIER_AXIS_X |
                   NATIVE_COURSE_BARRIER_AXIS_Y) &&
              result.body.velocity_x == -INT32_C(0x11111) &&
              result.body.velocity_y == -INT32_C(0x22222) &&
              result.body.velocity_z == INT32_MIN,
          "decoded corner restores X/Y and never touches Q16 velocity Z");

    /* Same live state, velocities reversed away from the decoded normals. */
    body = body_from_words(499, 573, 16248, 500, 572, 16248,
                           INT32_C(0x34567), -INT32_C(0x45678),
                           INT32_MIN);
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.restore_axes == 0 && !result.grid_dirty &&
              memcmp(&result.body, &body, sizeof(body)) == 0,
          "reversed live velocities do not reflect");
}

static void test_practice_capture_and_proxies(
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *overlay)
{
    NativeArcadeBarrierResult result;
    NativeArcadeBarrierBody body;
    NativeArcadeBarrierBody original;

    puts("Practice captured terrain and decoded proxy boxes");
    /* Captured P3 body f2438, including all Q19 fractional bits. */
    body = (NativeArcadeBarrierBody){
        INT32_C(25569402), INT32_C(29091279), INT32_C(1071923200),
        INT32_C(25569402) - INT32_C(25808511),
        INT32_C(29091279) - INT32_C(29153623),
        -INT32_C(24576),
        INT32_C(25808511), INT32_C(29153623), INT32_C(1071923200),
    };
    original = body;
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.restore_axes == 0 && !result.grid_dirty &&
              memcmp(&result.body, &original, sizeof(original)) == 0 &&
              memcmp(&body, &original, sizeof(original)) == 0,
          "captured P3 departure remains bit-identical");

    /* Live Practice word vector: the decoded terrain rule restores X. */
    body = body_from_words(243, 248, 16348, 244, 248, 16348,
                           -INT32_C(0x28765), 0, INT32_C(0x54321));
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.raw_zero_restore_axes == 0 &&
              result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_C(0x28765),
          "live Practice terrain vector restores exact X");

    /* Box zero is vertical: primary X is unconditional inside its bounds. */
    body = body_from_words(193, 110, 0x4000, 191, 110, 0x4000,
                           INT32_MIN, INT32_C(0x2222), INT32_MIN);
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.proxy_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_MIN &&
              result.body.y == body.y &&
              result.body.z == body.z &&
              result.body.velocity_z == body.velocity_z,
          "vertical proxy restores X and wraps INT32_MIN negation exactly");

    /* Box one is horizontal, so the authored primary axis is Y. */
    body = body_from_words(110, 193, 0x4000, 110, 191, 0x4000,
                           INT32_C(0x1234), INT32_C(0x5678),
                           INT32_C(0x9abc));
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.proxy_restore_axes == NATIVE_COURSE_BARRIER_AXIS_Y &&
              result.body.x == body.x &&
              result.body.y == body.body_start_y &&
              result.body.velocity_x == body.velocity_x &&
              result.body.velocity_y == -INT32_C(0x5678),
          "horizontal authored proxy restores only Y");

    /* Its low endpoint cap adds Y only for positive tangent velocity. */
    body = body_from_words(193, 97, 0x4000, 191, 95, 0x4000,
                           INT32_C(0x1111), INT32_C(0x2222),
                           INT32_C(0x3333));
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.proxy_restore_axes ==
                  (NATIVE_COURSE_BARRIER_AXIS_X |
                   NATIVE_COURSE_BARRIER_AXIS_Y) &&
              result.body.x == body.body_start_x &&
              result.body.y == body.body_start_y &&
              result.body.velocity_x == -INT32_C(0x1111) &&
              result.body.velocity_y == -INT32_C(0x2222),
          "proxy endpoint cap restores both axes once");

    body = body_from_words(420, 380, 0x3fee, 415, 382, 0x3fee,
                           INT32_C(0x1111), -INT32_C(0x2222), 0);
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.proxy_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X,
          "high endpoint-cap boundary is strict");
    body = body_from_words(420, 381, 0x3fee, 415, 383, 0x3fee,
                           INT32_C(0x1111), -INT32_C(0x2222), 0);
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.proxy_restore_axes ==
                  (NATIVE_COURSE_BARRIER_AXIS_X |
                   NATIVE_COURSE_BARRIER_AXIS_Y),
          "first word inside the high endpoint cap restores tangent Y");

    /* All four collision-box bounds are exclusive. */
    {
        static const int16_t boundary[4][2] = {
            {192, 110}, {204, 110}, {198, 96}, {198, 136},
        };
        bool exact = true;
        for (size_t i = 0; i < sizeof(boundary) / sizeof(boundary[0]); ++i) {
            body = body_from_words(boundary[i][0], boundary[i][1],
                                   0x4000, boundary[i][0], boundary[i][1],
                                   0x4000, 0, 0, INT32_C(0x7777));
            if (native_arcade_barrier_resolve(provider, overlay, &body,
                                               &result) !=
                    NATIVE_ARCADE_BARRIER_OK ||
                result.proxy_restore_axes != 0 ||
                memcmp(&result.body, &body, sizeof(body)) != 0) {
                exact = false;
            }
        }
        CHECK(exact, "all four proxy boundaries remain outside");
    }
}

static void test_practice_raw_zero_sides(
    const NativeCourseAsset *practice,
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *current_overlay)
{
    enum {
        CELL_Q19 = INT32_C(1) << 19,
        WORD_Q19 = INT32_C(1) << 16,
        RAW_Q16 = INT32_C(1) << 16,
    };
    const int32_t east_plane = INT32_C(51) * CELL_Q19;
    const int32_t endpoint_y = INT32_C(32) * CELL_Q19;
    const int32_t high_edge_z = INT32_C(0x40000000) -
                                INT32_C(288) * INT32_C(8192);
    NativeArcadeBarrierBody body;
    NativeArcadeBarrierResult result;
    TestOverlay unbound_test = {practice, true, false};
    NativeCourseCornerOverlay unbound_overlay = make_test_overlay(
        &unbound_test);
    const NativeCourseCornerOverlay *overlay = &unbound_overlay;

    puts("Practice physical raw-zero sides and fixed-point thresholds");

    /* Captured low-side contact retained by the independent arcade path. */
    body = (NativeArcadeBarrierBody){
        INT32_C(33135271), INT32_C(31342310), INT32_C(1069187072),
        -INT32_C(0x34567), INT32_C(0x12345), -INT32_C(0x22222),
        INT32_C(33313855), INT32_C(31240685), INT32_C(1069187072),
    };
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.raw_zero_restore_axes == 0 &&
              result.proxy_restore_axes == 0 &&
              result.restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.grid_dirty && result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_C(0x34567) &&
              result.body.y == body.y && result.body.z == body.z &&
              result.body.velocity_y == body.velocity_y &&
              result.body.velocity_z == body.velocity_z,
          "captured direct raw-zero contact is owned by terrain first "
          "(terrain=%u raw=%u proxy=%u)",
          result.terrain_restore_axes, result.raw_zero_restore_axes,
          result.proxy_restore_axes);

    /* The remaining cells are outside the owner and use a live snapshot. */
    overlay = current_overlay;

    /*
     * Flat cell (50,31) is isolated from physical raw-zero cells on its
     * East and North.  The previous X cell makes the decoded terrain corner
     * arrival ineligible; the retained endpoint side must still respond.
     */
    body = (NativeArcadeBarrierBody){
        east_plane + INT32_C(2) * WORD_Q19 + INT32_C(0x4321),
        endpoint_y + INT32_C(2) * WORD_Q19,
        high_edge_z - INT32_C(4) * RAW_Q16,
        INT32_MIN, INT32_C(0x2468), INT32_MIN,
        INT32_C(50) * CELL_Q19 + INT32_C(6) * WORD_Q19 +
            INT32_C(0x1357),
        endpoint_y + WORD_Q19 + INT32_C(0x3579),
        high_edge_z - INT32_C(4) * RAW_Q16 + INT32_C(0x7777),
    };
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == 0 &&
              result.raw_zero_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.proxy_restore_axes == 0 &&
              result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_MIN &&
              result.body.y == body.y && result.body.z == body.z &&
              result.body.velocity_y == body.velocity_y &&
              result.body.velocity_z == INT32_MIN &&
              result.body.body_start_y == body.body_start_y &&
              result.body.body_start_z == body.body_start_z,
          "endpoint-clamped edge at inclusive clearance preserves all bits");

    /*
     * Cell (79,67)'s East edge rises from -336q to -288q.  This contact is
     * beyond its North endpoint, so exact interpolation must clamp to -288q;
     * choosing the opposite endpoint would miss the four-raw clearance.
     */
    body = (NativeArcadeBarrierBody){
        INT32_C(80) * CELL_Q19 + INT32_C(2) * WORD_Q19,
        INT32_C(68) * CELL_Q19 + INT32_C(2) * WORD_Q19,
        high_edge_z - INT32_C(4) * RAW_Q16,
        -INT32_C(0x16789), INT32_C(0x1789a), INT32_C(0x189ab),
        INT32_C(79) * CELL_Q19 + INT32_C(6) * WORD_Q19 +
            INT32_C(0x7654),
        INT32_C(68) * CELL_Q19 + WORD_Q19 + INT32_C(0x6543),
        high_edge_z - INT32_C(4) * RAW_Q16,
    };
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == 0 &&
              result.raw_zero_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.proxy_restore_axes == 0 &&
              result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_C(0x16789),
          "sloped high edge interpolates and clamps to its tangent endpoint");

    body = (NativeArcadeBarrierBody){
        east_plane + INT32_C(2) * WORD_Q19 + INT32_C(0x4321),
        endpoint_y + INT32_C(2) * WORD_Q19,
        high_edge_z - INT32_C(3) * RAW_Q16,
        -INT32_C(0x11111), INT32_C(0x2468), INT32_MIN,
        INT32_C(50) * CELL_Q19 + INT32_C(6) * WORD_Q19 +
            INT32_C(0x1357),
        endpoint_y + WORD_Q19 + INT32_C(0x3579),
        high_edge_z - INT32_C(3) * RAW_Q16,
    };
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.raw_zero_restore_axes == 0,
          "a high edge only three raw words above contact does not restore");

    body.z = high_edge_z - INT32_C(4) * RAW_Q16;
    body.body_start_z = body.z;
    body.x = east_plane + INT32_C(4) * WORD_Q19;
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.raw_zero_restore_axes == 0,
          "normal distance exactly four words is outside");
    body.x -= 1;
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.raw_zero_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X,
          "normal distance one Q19 bit inside four words restores");

    body.x = east_plane + INT32_C(2) * WORD_Q19;
    body.y = endpoint_y + INT32_C(4) * WORD_Q19;
    body.z = high_edge_z - INT32_C(4) * RAW_Q16;
    body.body_start_z = body.z;
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.raw_zero_restore_axes == 0,
          "tangent overrun exactly four words is outside");
    body.y -= 1;
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.raw_zero_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X,
          "tangent overrun one Q19 bit inside four words restores");

    body.velocity_x = INT32_C(0x11111);
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.raw_zero_restore_axes == 0,
          "high-to-low velocity remains a one-sided fall");

    /* The East and North retained faces meet beyond the isolated high cell. */
    body = (NativeArcadeBarrierBody){
        east_plane + WORD_Q19 + INT32_C(0x1234),
        endpoint_y + WORD_Q19 + INT32_C(0x2345),
        INT32_C(0x40000000) - INT32_C(1000) * INT32_C(8192),
        -INT32_C(0x23456), -INT32_C(0x34567), INT32_C(0x45678),
        INT32_C(50) * CELL_Q19 + INT32_C(6) * WORD_Q19 +
            INT32_C(0x4321),
        endpoint_y + INT32_C(0x5432),
        INT32_C(0x40000000) - INT32_C(1000) * INT32_C(8192),
    };
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == 0 &&
              result.raw_zero_restore_axes ==
                  (NATIVE_COURSE_BARRIER_AXIS_X |
                   NATIVE_COURSE_BARRIER_AXIS_Y) &&
              result.proxy_restore_axes == 0 &&
              result.body.x == body.body_start_x &&
              result.body.y == body.body_start_y &&
              result.body.velocity_x == INT32_C(0x23456) &&
              result.body.velocity_y == INT32_C(0x34567),
          "raw-zero corner restores both complete body-start axes once "
          "(terrain=%u raw=%u proxy=%u)",
          result.terrain_restore_axes, result.raw_zero_restore_axes,
          result.proxy_restore_axes);

    /*
     * East is scanned before North.  Its X restore moves the North tangent
     * outside the strict four-word footprint, so sequential authority is X
     * only; deferred axis accumulation would incorrectly report X|Y.
     */
    body = (NativeArcadeBarrierBody){
        east_plane + WORD_Q19 + INT32_C(0x1234),
        endpoint_y + WORD_Q19 + INT32_C(0x2345),
        INT32_C(0x40000000) - INT32_C(1000) * INT32_C(8192),
        -INT32_C(0x23456), -INT32_C(0x34567), INT32_C(0x45678),
        INT32_C(48) * CELL_Q19 + INT32_C(2) * WORD_Q19 +
            INT32_C(0x4321),
        INT32_C(31) * CELL_Q19 + INT32_C(6) * WORD_Q19 +
            INT32_C(0x5432),
        INT32_C(0x40000000) - INT32_C(1000) * INT32_C(8192),
    };
    CHECK(native_arcade_barrier_resolve(provider, overlay, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == 0 &&
              result.raw_zero_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.proxy_restore_axes == 0 &&
              result.body.x == body.body_start_x &&
              result.body.y == body.y &&
              result.body.velocity_x == INT32_C(0x23456) &&
              result.body.velocity_y == body.velocity_y,
          "sequential East restore moves outside the later North footprint");
}

static void test_body_order_and_reversed_wall(
    const NativeCourseAsset *practice,
    const NativeArcadeBarrierProvider *provider)
{
    const NativeCoursePatch *patch = &practice->patches[0];
    OrderedOverlay ordered = {
        practice,
        patch->columns,
        (INT32_C(0x3f00) - INT32_C(0x4000)) * 8 - patch->origin_z_q,
        (INT32_C(0x3f08) - INT32_C(0x4000)) * 8 - patch->origin_z_q,
        23,
        13,
    };
    NativeCourseCornerOverlay ordered_view = {
        &ordered,
        ordered_overlay_lookup,
        UINT64_C(0x4f52444552454431),
        1,
        ordered_overlay_current,
    };
    OrderedOverlay raw_zero_ordered = ordered;
    NativeCourseCornerOverlay raw_zero_ordered_view = {
        &raw_zero_ordered,
        ordered_overlay_lookup,
        UINT64_C(0x4f524445525a4552),
        1,
        ordered_overlay_current,
    };
    NativeArcadeBarrierBody body = body_from_words(
        193, 110, 0x3f00, 191, 110, 0x3f00,
        -INT32_C(0x1234), 0, 0);
    NativeArcadeBarrierResult result;
    NativeCourseWall walls[10];
    NativeCourseAsset reversed = *practice;
    NativeArcadeBarrierProvider reversed_provider;
    TestOverlay test = {&reversed, true, false};
    NativeCourseCornerOverlay test_view;

    puts("terrain-before-proxy order and reversed authored endpoints");
    CHECK(native_arcade_barrier_resolve(provider, &ordered_view, &body,
                                         &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.raw_zero_restore_axes == 0 &&
              result.proxy_restore_axes == 0 &&
              result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_C(0x1234),
          "terrain restore moves outside the proxy before proxy evaluation");

    raw_zero_ordered.low_delta_q =
        practice->extension->patch_extensions[0].zero_sentinel_delta_q;
    body = body_from_words(193, 113, 0x3f00, 191, 113, 0x3f00,
                           -INT32_C(0x1234), INT32_C(0x1111), 0);
    CHECK(native_arcade_barrier_resolve(
              provider, &raw_zero_ordered_view, &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.terrain_restore_axes == 0 &&
              result.raw_zero_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X &&
              result.proxy_restore_axes == 0 &&
              result.body.x == body.body_start_x &&
              result.body.velocity_x == INT32_C(0x1234),
          "raw-zero restore moves outside proxy before proxy evaluation "
          "(terrain=%u raw=%u proxy=%u)",
          result.terrain_restore_axes, result.raw_zero_restore_axes,
          result.proxy_restore_axes);

    memcpy(walls, practice->walls, sizeof(walls));
    {
        NativeCourseWall *wall = &walls[0];
        int32_t x = wall->x0_q;
        int32_t y = wall->y0_q;
        int32_t bottom = wall->bottom0_q;
        int32_t top = wall->top0_q;
        wall->x0_q = wall->x1_q;
        wall->y0_q = wall->y1_q;
        wall->bottom0_q = wall->bottom1_q;
        wall->top0_q = wall->top1_q;
        wall->x1_q = x;
        wall->y1_q = y;
        wall->bottom1_q = bottom;
        wall->top1_q = top;
    }
    reversed.walls = walls;
    reversed.content_hash = native_course_content_hash(&reversed);
    CHECK(native_arcade_barrier_provider_init(&reversed, &reversed_provider) ==
              NATIVE_ARCADE_BARRIER_OK,
          "valid reversed authored endpoints initialize");
    test_view = make_test_overlay(&test);
    body = body_from_words(193, 110, 0x4000, 191, 110, 0x4000,
                           INT32_C(0x1234), 0, 0);
    CHECK(native_arcade_barrier_resolve(&reversed_provider, &test_view,
                                         &body, &result) ==
              NATIVE_ARCADE_BARRIER_OK &&
              result.proxy_restore_axes == NATIVE_COURSE_BARRIER_AXIS_X,
          "wall reversal does not change its authored normal axis");
}

static void test_overlay_and_atomic_failure(
    const NativeArcadeBarrierProvider *practice_provider,
    const NativeArcadeBarrierProvider *beginner_provider,
    const NativeCourseCornerOverlay *practice_overlay,
    const NativeCourseCornerOverlay *beginner_overlay)
{
    NativeArcadeBarrierBody body = body_from_words(
        243, 248, 16348, 244, 248, 16348, -1, 2, 3);
    NativeArcadeBarrierBody before_body = body;
    NativeArcadeBarrierResult result;
    NativeArcadeBarrierResult before_result;
    NativeArcadeBarrierProvider poisoned = *practice_provider;
    TestOverlay unresolved_test = {
        practice_provider->course,
        true,
        true,
    };
    NativeCourseCornerOverlay unresolved = make_test_overlay(&unresolved_test);

    puts("current-overlay gate and copy-on-write failures");
    memset(&result, 0xa5, sizeof(result));
    before_result = result;
    CHECK(native_arcade_barrier_resolve(practice_provider, beginner_overlay,
                                         &body, &result) ==
              NATIVE_ARCADE_BARRIER_OVERLAY_NOT_CURRENT &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&body, &before_body, sizeof(body)) == 0,
          "cross-course current overlay rejects without a written prefix");

    CHECK(native_arcade_barrier_resolve(practice_provider, &unresolved,
                                         &body, &result) ==
              NATIVE_ARCADE_BARRIER_UNRESOLVED_TERRAIN &&
              memcmp(&result, &before_result, sizeof(result)) == 0 &&
              memcmp(&body, &before_body, sizeof(body)) == 0,
          "unresolved bound corners reject atomically");

    poisoned.wall_count += 1;
    CHECK(native_arcade_barrier_resolve(&poisoned, practice_overlay,
                                         &body, &result) ==
              NATIVE_ARCADE_BARRIER_INVALID_PROVIDER &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "manufactured provider metadata rejects atomically");

    CHECK(native_arcade_barrier_resolve(beginner_provider, NULL,
                                         &body, &result) ==
              NATIVE_ARCADE_BARRIER_OVERLAY_NOT_CURRENT &&
              memcmp(&result, &before_result, sizeof(result)) == 0,
          "a missing dynamic snapshot is never treated as static geometry");
}

int main(void)
{
    const NativeCourseAsset *practice =
        &native_course_arcade_preview_practice;
    const NativeCourseAsset *beginner =
        &native_course_arcade_preview_beginner;
    NativeArcadeBarrierProvider practice_provider;
    NativeArcadeBarrierProvider beginner_provider;
    DynamicFixture practice_dynamic;
    DynamicFixture beginner_dynamic;

    CHECK(dynamic_fixture_setup(
              &practice_dynamic, practice,
              &native_course_arcade_preview_practice_dynamic, 0),
          "Practice current dynamic snapshot initializes");
    CHECK(dynamic_fixture_setup(
              &beginner_dynamic, beginner,
              &native_course_arcade_preview_beginner_dynamic, 13),
          "Beginner current dynamic snapshot initializes");
    CHECK(native_arcade_barrier_provider_init(practice,
                                               &practice_provider) ==
              NATIVE_ARCADE_BARRIER_OK,
          "Practice provider initializes for focused tests");
    CHECK(native_arcade_barrier_provider_init(beginner,
                                               &beginner_provider) ==
              NATIVE_ARCADE_BARRIER_OK,
          "Beginner provider initializes for focused tests");

    test_provider_contract(practice, beginner);
    test_beginner_terrain(&beginner_provider, &beginner_dynamic.overlay);
    test_practice_capture_and_proxies(&practice_provider,
                                      &practice_dynamic.overlay);
    test_practice_raw_zero_sides(practice, &practice_provider,
                                 &practice_dynamic.overlay);
    test_body_order_and_reversed_wall(practice, &practice_provider);
    test_overlay_and_atomic_failure(
        &practice_provider, &beginner_provider,
        &practice_dynamic.overlay, &beginner_dynamic.overlay);

    if (failures != 0) {
        fprintf(stderr, "%d native arcade barrier check(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade fixed-point barrier tests passed");
    return 0;
}
