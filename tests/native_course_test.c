#include "native_course.h"
#include "native_course_fixture.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned failures;

#define CHECK(condition, ...)                                             \
    do {                                                                  \
        if (condition) {                                                   \
            printf("  ok    ");                                           \
        } else {                                                           \
            printf("  FAIL  ");                                           \
            ++failures;                                                    \
        }                                                                  \
        printf(__VA_ARGS__);                                               \
        putchar('\n');                                                      \
    } while (0)

static bool near(double actual, double expected, double tolerance)
{
    return fabs(actual - expected) <= tolerance;
}

static NativeCourseVec3 face_normal(const NativeCourseFace *face)
{
    double ax = native_course_q_to_double(face->vertices_q[1].x -
                                           face->vertices_q[0].x);
    double ay = native_course_q_to_double(face->vertices_q[1].y -
                                           face->vertices_q[0].y);
    double az = native_course_q_to_double(face->vertices_q[1].z -
                                           face->vertices_q[0].z);
    double bx = native_course_q_to_double(face->vertices_q[2].x -
                                           face->vertices_q[0].x);
    double by = native_course_q_to_double(face->vertices_q[2].y -
                                           face->vertices_q[0].y);
    double bz = native_course_q_to_double(face->vertices_q[2].z -
                                           face->vertices_q[0].z);
    double nx = ay * bz - az * by;
    double ny = az * bx - ax * bz;
    double nz = ax * by - ay * bx;
    double length = sqrt(nx * nx + ny * ny + nz * nz);
    if (!(length > 0)) return (NativeCourseVec3){0, 0, 0};
    return (NativeCourseVec3){
        (float)(nx / length),
        (float)(ny / length),
        (float)(nz / length),
    };
}

static void test_identity_and_validation(void)
{
    NativeCourseValidationResult result;
    uint64_t hash = native_course_content_hash(&native_course_fixture);

    puts("course identity and validation");
    CHECK(hash == UINT64_C(0x2d43dbe69243d3be),
          "Python and C share the golden semantic hash (%016llx)",
          (unsigned long long)hash);
    CHECK(hash == native_course_fixture.content_hash,
          "generated content_hash matches the runtime recomputation");
    CHECK(native_course_validate(&native_course_fixture, &result) &&
              result.code == NATIVE_COURSE_VALID,
          "the complete generated fixture validates");
    CHECK(native_course_fixture.patch_count == 2 &&
              native_course_fixture.wall_count == 1 &&
              native_course_fixture.anchor_count == 4 &&
              native_course_fixture.route_count == 4,
          "fixture publishes layers, wall, anchors and authored route");
}

static void test_fixed_point(void)
{
    int32_t value_q = 0;

    puts("fixed-point conversion");
    CHECK(near(native_course_q_to_double(64), 0.25, 0),
          "64 Q converts exactly to the 0.25-unit cell pitch");
    CHECK(native_course_double_to_q(0.5, &value_q) && value_q == 128,
          "positive world coordinates round to Q24.8");
    CHECK(native_course_double_to_q(-0.5, &value_q) && value_q == -128,
          "negative world coordinates round symmetrically");
    CHECK(native_course_double_to_q(0.5 / 256.0, &value_q) && value_q == 1,
          "positive half quanta round away from zero");
    CHECK(native_course_double_to_q(-0.5 / 256.0, &value_q) && value_q == -1,
          "negative half quanta round away from zero");
    CHECK(!native_course_double_to_q(NAN, &value_q),
          "non-finite world coordinates are rejected");
}

static void test_face_iteration(void)
{
    NativeCourseFaceIterator iterator;
    NativeCourseFace face;
    unsigned tops = 0;
    unsigned undersides = 0;
    unsigned walls = 0;
    bool round_trip = true;

    puts("canonical face iteration");
    native_course_face_iterator_init(&iterator);
    while (native_course_face_next(&native_course_fixture, &iterator, &face)) {
        NativeCourseFace recovered;
        if (!native_course_face_from_ref(&native_course_fixture, face.ref,
                                         &recovered) ||
            memcmp(&face, &recovered, sizeof(face)) != 0) {
            round_trip = false;
        }
        if (face.ref.face_kind == NATIVE_COURSE_FACE_TOP) ++tops;
        if (face.ref.face_kind == NATIVE_COURSE_FACE_UNDERSIDE) ++undersides;
        if (face.ref.face_kind == NATIVE_COURSE_FACE_EXPLICIT_WALL) ++walls;
    }
    CHECK(tops == 26, "enabled cells emit exactly 26 top triangles");
    CHECK(undersides == 6,
          "the solid bridge emits exactly six underside triangles");
    CHECK(walls == 2, "one explicit wall emits exactly two triangles");
    CHECK(round_trip, "every iterated face round-trips through its stable ref");

    {
        NativeFaceRef ref = {10, 3001, NATIVE_COURSE_FACE_EXPLICIT_WALL, 0};
        NativeCourseVec3 normal;
        CHECK(native_course_face_from_ref(&native_course_fixture, ref, &face),
              "explicit wall lookup uses stable wall ID 3001");
        normal = face_normal(&face);
        CHECK(fabsf(normal.z) < 0.000001f &&
                  (face.flags & NATIVE_COURSE_FACE_COLLIDABLE) != 0 &&
                  (face.flags & NATIVE_COURSE_FACE_TWO_SIDED) != 0,
              "explicit wall is vertical, collidable and two-sided");
    }
    {
        NativeFaceRef reserved = {10, 0, NATIVE_COURSE_FACE_FASCIA, 0};
        NativeFaceRef bad_subindex = {10, 0, NATIVE_COURSE_FACE_TOP, 2};
        CHECK(!native_course_face_ref_valid(reserved) &&
                  !native_course_face_ref_valid(bad_subindex),
              "reserved kinds and illegal subindices are not valid refs");
    }
}

static void test_triangle_sampling(void)
{
    NativeCourseTopSample sample;
    NativeCourseTopSample unchanged;
    NativeFaceRef diagonal0 = {10, 0, NATIVE_COURSE_FACE_TOP, 0};
    NativeFaceRef diagonal1 = {10, 1, NATIVE_COURSE_FACE_TOP, 0};
    NativeFaceRef half_disabled = {10, 2, NATIVE_COURSE_FACE_TOP, 1};

    puts("triangle sampling");
    CHECK(native_course_sample_top(&native_course_fixture, diagonal0,
                                   48.0 / 256.0, 16.0 / 256.0, &sample) &&
              near(sample.height, 4.0 / 256.0, 1e-12) &&
              sample.normal.z > 0,
          "diagonal 0 barycentric height and normal are exact");
    CHECK(native_course_sample_top(&native_course_fixture, diagonal1,
                                   80.0 / 256.0, 16.0 / 256.0, &sample) &&
              near(sample.height, 8.0 / 256.0, 1e-12) &&
              sample.normal.z > 0,
          "diagonal 1 barycentric height and normal are exact");
    memset(&unchanged, 0x5a, sizeof(unchanged));
    sample = unchanged;
    CHECK(!native_course_sample_top(&native_course_fixture, half_disabled,
                                    160.0 / 256.0, 48.0 / 256.0, &sample) &&
              memcmp(&sample, &unchanged, sizeof(sample)) == 0,
          "a disabled half-cell triangle never samples or mutates output");
    {
        NativeFaceRef void_face = {10, 3, NATIVE_COURSE_FACE_TOP, 0};
        CHECK(!native_course_sample_top(&native_course_fixture, void_face,
                                        224.0 / 256.0, 32.0 / 256.0,
                                        &sample),
              "VOID cells never produce a top sample");
    }
    {
        NativeFaceRef acid = {10, 4, NATIVE_COURSE_FACE_TOP, 0};
        NativeFaceRef goal = {10, 11, NATIVE_COURSE_FACE_TOP, 0};
        bool acid_ok = native_course_sample_top(
            &native_course_fixture, acid, 32.0 / 256.0, 96.0 / 256.0,
            &sample);
        bool acid_lethal = acid_ok &&
            (sample.type_flags & NATIVE_COURSE_TYPE_LETHAL_ACID) != 0;
        bool goal_ok = native_course_sample_top(
            &native_course_fixture, goal, 224.0 / 256.0, 160.0 / 256.0,
            &sample);
        CHECK(acid_lethal, "acid is an independent lethal top effect");
        CHECK(goal_ok &&
                  (sample.type_flags & NATIVE_COURSE_TYPE_GOAL) != 0,
              "goal is an independent top effect");
    }
}

static NativeCourseSupportQuery support_query(double probe_z)
{
    NativeCourseSupportQuery query;
    memset(&query, 0, sizeof(query));
    query.x = 96.0 / 256.0;
    query.y = 32.0 / 256.0;
    query.probe_z = probe_z;
    query.max_above = 0.10;
    query.max_below = 0.10;
    query.preferred_skin = 0.02;
    query.preferred = native_course_invalid_face_ref();
    return query;
}

static void test_layered_support(void)
{
    NativeCourseTopSample sample;
    NativeCourseSupportQuery lower = support_query(16.0 / 256.0);
    NativeCourseSupportQuery upper = support_query(512.0 / 256.0);

    puts("layered Z-aware support");
    CHECK(native_course_find_support(&native_course_fixture, &lower, &sample) &&
              sample.ref.patch_id == 10 &&
              near(sample.height, 16.0 / 256.0, 1e-12),
          "a marble below the bridge selects the lower patch");
    CHECK(native_course_find_support(&native_course_fixture, &upper, &sample) &&
              sample.ref.patch_id == 20 && near(sample.height, 2.0, 1e-12),
          "a marble on the bridge selects the upper patch");

    lower.max_above = 4.0;
    lower.max_below = 4.0;
    lower.preferred = (NativeFaceRef){
        10, 1, NATIVE_COURSE_FACE_TOP, 0,
    };
    CHECK(native_course_find_support(&native_course_fixture, &lower, &sample) &&
              sample.ref.patch_id == 10,
          "preferred lower support cannot snap to the higher bridge");

    {
        NativeCourseSupportQuery tie = support_query(16.0 / 256.0);
        CHECK(native_course_find_support(&native_course_fixture, &tie,
                                         &sample) &&
                  sample.ref.patch_id == 10 && sample.ref.cell_index == 1 &&
                  sample.ref.subindex == 0,
              "exact diagonal ties resolve to lexicographically first face");
    }

    {
        NativeCourseFace underside;
        NativeFaceRef ref = {20, 0, NATIVE_COURSE_FACE_UNDERSIDE, 0};
        NativeCourseVec3 normal;
        CHECK(native_course_face_from_ref(&native_course_fixture, ref,
                                          &underside),
              "solid bridge publishes an exact underside face");
        normal = face_normal(&underside);
        CHECK(normal.z < 0 && underside.vertices_q[0].z == 448,
              "bridge underside is reversed and offset by deck thickness");
    }
}

static void test_independent_cell_corners(void)
{
    NativeCourseAsset exact = native_course_fixture;
    NativeCoursePatch patches[2];
    int16_t corners[48];
    NativeCourseTopSample shared_sample;
    NativeCourseTopSample exact_sample;
    NativeCourseValidationResult result;
    const NativeCoursePatch *source = &native_course_fixture.patches[0];
    size_t cursor = 0;

    puts("independent per-cell corner heights");
    memcpy(patches, native_course_fixture.patches, sizeof(patches));
    for (uint32_t row = 0; row < source->rows; ++row) {
        for (uint32_t column = 0; column < source->columns; ++column) {
            uint32_t first = row * (source->columns + 1u) + column;
            uint32_t indices[4] = {
                first, first + 1u,
                first + source->columns + 1u,
                first + source->columns + 2u,
            };
            for (int corner = 0; corner < 4; ++corner) {
                corners[cursor++] = native_course_fixture.height_deltas_q[
                    source->height_offset + indices[corner]];
            }
        }
    }
    for (int corner = 0; corner < 4; ++corner) corners[4 + corner] += 8;
    corners[8] = 0;
    corners[9] = 512;
    corners[10] = 0;
    corners[11] = 512;
    patches[0].flags |= NATIVE_COURSE_PATCH_CELL_CORNERS;
    patches[0].corner_height_offset = 0;
    patches[0].corner_height_count = 48;
    exact.required_features |= NATIVE_COURSE_FEATURE_CELL_CORNERS;
    exact.patches = patches;
    exact.cell_corner_deltas_q = corners;
    exact.cell_corner_delta_count = 48;
    exact.content_hash = native_course_content_hash(&exact);

    CHECK(native_course_validate(&exact, &result),
          "an exact-corner asset keeps arcade-steep planes (code %u)",
          result.code);
    CHECK(native_course_sample_top(
              &native_course_fixture,
              (NativeFaceRef){10, 1, NATIVE_COURSE_FACE_TOP, 0},
              0.375, 0.125, &shared_sample) &&
          native_course_sample_top(
              &exact,
              (NativeFaceRef){10, 1, NATIVE_COURSE_FACE_TOP, 0},
              0.375, 0.125, &exact_sample),
          "shared and exact representations both sample the same cell");
    CHECK(near(exact_sample.height - shared_sample.height,
               8.0 / 256.0, 0.000001),
          "the runtime uses the cell's authoritative corners, not the shared grid");
}

static void test_explicit_wall_collision(void)
{
    NativeCourseVec3 position = {0.625f, 0.15f, 0.65f};
    NativeCourseVec3 velocity = {0, 1, 0};

    puts("explicit wall sphere collision");
    CHECK(native_course_resolve_sphere_walls(&native_course_fixture,
                                              &position, &velocity, 0.20f),
          "a sphere overlapping the authored wall is resolved");
    CHECK(position.y < 0.051f && fabsf(velocity.y) < 0.0001f,
          "wall contact separates the sphere and removes inward speed");
    {
        NativeCourseWall wall = native_course_fixture.walls[0];
        NativeCourseAsset no_collision = native_course_fixture;
        NativeCourseVec3 untouched_position = {0.625f, 0.15f, 0.65f};
        NativeCourseVec3 untouched_velocity = {0, 1, 0};
        wall.flags &= (uint16_t)~NATIVE_COURSE_WALL_COLLIDABLE;
        no_collision.walls = &wall;
        CHECK(!native_course_resolve_sphere_walls(
                  &no_collision, &untouched_position, &untouched_velocity,
                  0.20f) && near(untouched_position.y, 0.15, 0.0001),
              "non-collidable wall records never affect gameplay");
    }
    {
        NativeCourseWall wall = native_course_fixture.walls[0];
        NativeCourseAsset one_sided = native_course_fixture;
        NativeCourseVec3 front_position = {0.625f, 0.15f, 0.65f};
        NativeCourseVec3 front_velocity = {0, 1, 0};
        NativeCourseVec3 back_position = {0.625f, 0.35f, 0.65f};
        NativeCourseVec3 back_velocity = {0, -1, 0};
        wall.flags &= (uint16_t)~NATIVE_COURSE_WALL_TWO_SIDED;
        one_sided.walls = &wall;
        CHECK(native_course_resolve_sphere_walls(
                  &one_sided, &front_position, &front_velocity, 0.20f) &&
              front_position.y < 0.051f && fabsf(front_velocity.y) < 0.0001f,
              "one-sided collision follows the emitted winding front face");
        CHECK(!native_course_resolve_sphere_walls(
                  &one_sided, &back_position, &back_velocity, 0.20f) &&
              near(back_position.y, 0.35, 0.0001),
              "one-sided collision ignores the back face");
    }
}

static void test_malformed_data(void)
{
    NativeCourseAsset malformed;
    NativeCourseValidationResult result;

    puts("malformed course rejection");
    malformed = native_course_fixture;
    malformed.content_hash ^= UINT64_C(1);
    CHECK(!native_course_validate(&malformed, &result) &&
              result.code == NATIVE_COURSE_INVALID_HASH,
          "stored semantic hash mismatch is rejected");

    malformed = native_course_fixture;
    malformed.version_major = 2;
    malformed.content_hash = native_course_content_hash(&malformed);
    CHECK(!native_course_validate(&malformed, &result) &&
              result.code == NATIVE_COURSE_INVALID_VERSION,
          "unknown major version is rejected before hashing");

    {
        NativeCoursePatch patches[2];
        memcpy(patches, native_course_fixture.patches, sizeof(patches));
        patches[1].height_offset = patches[0].height_offset;
        malformed = native_course_fixture;
        malformed.patches = patches;
        malformed.content_hash = native_course_content_hash(&malformed);
        CHECK(!native_course_validate(&malformed, &result) &&
                  result.code == NATIVE_COURSE_INVALID_PATCH,
              "aliased flat-array ranges are rejected");
    }

    {
        NativeCourseCell cells[15];
        memcpy(cells, native_course_fixture.cells, sizeof(cells));
        cells[4].flags |= NATIVE_COURSE_CELL_CHECKPOINT_SAFE;
        malformed = native_course_fixture;
        malformed.cells = cells;
        malformed.content_hash = native_course_content_hash(&malformed);
        CHECK(!native_course_validate(&malformed, &result) &&
                  result.code == NATIVE_COURSE_INVALID_CELL,
              "lethal acid cannot become checkpoint-safe");
    }

    {
        NativeCourseWall wall = native_course_fixture.walls[0];
        wall.id = NATIVE_COURSE_INVALID_ID;
        malformed = native_course_fixture;
        malformed.walls = &wall;
        malformed.content_hash = native_course_content_hash(&malformed);
        CHECK(!native_course_validate(&malformed, &result) &&
                  result.code == NATIVE_COURSE_INVALID_WALL,
              "invalid stable wall identity is rejected");
    }
}

int main(void)
{
    test_identity_and_validation();
    test_fixed_point();
    test_face_iteration();
    test_triangle_sampling();
    test_layered_support();
    test_independent_cell_corners();
    test_explicit_wall_collision();
    test_malformed_data();
    if (failures != 0) {
        printf("native course tests failed: %u\n", failures);
        return 1;
    }
    puts("native course tests passed");
    return 0;
}
