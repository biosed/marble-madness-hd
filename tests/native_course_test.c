#include "native_course.h"
#include "native_course_fixture.h"

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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

/* Retained pre-broadphase implementation for exact behavior comparison. */
static bool reference_resolve_sphere_walls(
    const NativeCourseAsset *asset, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius)
{
    bool collided = false;
    if (asset == NULL || position == NULL || velocity == NULL ||
        !isfinite(position->x) || !isfinite(position->y) ||
        !isfinite(position->z) || !isfinite(velocity->x) ||
        !isfinite(velocity->y) || !isfinite(velocity->z) ||
        !isfinite(radius) || radius <= 0.0f) {
        return false;
    }
    for (size_t i = 0; i < asset->wall_count; ++i) {
        const NativeCourseWall *wall = &asset->walls[i];
        float x0, y0, x1, y1, dx, dy, length_sq, t;
        float closest_x, closest_y, bottom, top, closest_z;
        float nx, ny, nz, distance_sq, distance, penetration;
        float plane_nx, plane_ny, plane_length, side, inward_speed;
        bool two_sided;
        if ((wall->flags & NATIVE_COURSE_WALL_COLLIDABLE) == 0) continue;
        x0 = native_course_q_to_float(wall->x0_q);
        y0 = native_course_q_to_float(wall->y0_q);
        x1 = native_course_q_to_float(wall->x1_q);
        y1 = native_course_q_to_float(wall->y1_q);
        dx = x1 - x0;
        dy = y1 - y0;
        length_sq = dx * dx + dy * dy;
        if (length_sq <= 0.0000001f) continue;
        t = ((position->x - x0) * dx + (position->y - y0) * dy) /
            length_sq;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        closest_x = x0 + dx * t;
        closest_y = y0 + dy * t;
        bottom = native_course_q_to_float(wall->bottom0_q) +
                 (native_course_q_to_float(wall->bottom1_q) -
                  native_course_q_to_float(wall->bottom0_q)) * t;
        top = native_course_q_to_float(wall->top0_q) +
              (native_course_q_to_float(wall->top1_q) -
               native_course_q_to_float(wall->top0_q)) * t;
        if (top < bottom) {
            float swap = top;
            top = bottom;
            bottom = swap;
        }
        closest_z = fminf(fmaxf(position->z, bottom), top);
        nx = position->x - closest_x;
        ny = position->y - closest_y;
        nz = position->z - closest_z;

        plane_length = sqrtf(length_sq);
        plane_nx = dy / plane_length;
        plane_ny = -dx / plane_length;
        if (wall->winding != 0) {
            plane_nx = -plane_nx;
            plane_ny = -plane_ny;
        }
        side = nx * plane_nx + ny * plane_ny;
        two_sided = (wall->flags & NATIVE_COURSE_WALL_TWO_SIDED) != 0;
        if (!two_sided && side < 0.0f) continue;

        distance_sq = nx * nx + ny * ny + nz * nz;
        if (distance_sq >= radius * radius) continue;
        distance = sqrtf(fmaxf(distance_sq, 0.0f));
        if (distance > 0.00001f) {
            nx /= distance;
            ny /= distance;
            nz /= distance;
        } else {
            float sign = (!two_sided || side >= 0.0f) ? 1.0f : -1.0f;
            nx = plane_nx * sign;
            ny = plane_ny * sign;
            nz = 0.0f;
        }
        penetration = radius - distance;
        position->x += nx * penetration;
        position->y += ny * penetration;
        position->z += nz * penetration;
        inward_speed = velocity->x * nx + velocity->y * ny +
                       velocity->z * nz;
        if (inward_speed < 0.0f) {
            velocity->x -= nx * inward_speed;
            velocity->y -= ny * inward_speed;
            velocity->z -= nz * inward_speed;
        }
        collided = true;
    }
    return collided;
}

static bool reference_find_support(const NativeCourseAsset *asset,
                                   const NativeCourseSupportQuery *query,
                                   NativeCourseTopSample *sample,
                                   size_t *tested_top_faces)
{
    const double epsilon = 1.0e-9;
    NativeCourseTopSample preferred;
    NativeCourseTopSample best;
    NativeCourseFaceIterator iterator;
    NativeCourseFace face;
    bool found = false;
    double best_height = -DBL_MAX;
    if (tested_top_faces != NULL) *tested_top_faces = 0;
    if (asset == NULL || query == NULL || sample == NULL ||
        !isfinite(query->x) || !isfinite(query->y) ||
        !isfinite(query->probe_z) || !isfinite(query->max_above) ||
        !isfinite(query->max_below) || !isfinite(query->preferred_skin) ||
        query->max_above < 0 || query->max_below < 0 ||
        query->preferred_skin < 0) {
        return false;
    }
    if (native_course_face_ref_valid(query->preferred) &&
        native_course_sample_top(asset, query->preferred,
                                 query->x, query->y, &preferred) &&
        (preferred.type_flags & NATIVE_COURSE_TYPE_TOP_COLLISION) != 0 &&
        (preferred.type_flags & query->forbidden_type_flags) == 0 &&
        fabs(query->probe_z - preferred.height) <= query->preferred_skin) {
        *sample = preferred;
        return true;
    }
    native_course_face_iterator_init(&iterator);
    while (native_course_face_next(asset, &iterator, &face)) {
        NativeCourseTopSample candidate;
        double height;
        if (face.ref.face_kind != NATIVE_COURSE_FACE_TOP) continue;
        if (tested_top_faces != NULL) ++*tested_top_faces;
        if (!native_course_sample_top(asset, face.ref,
                                      query->x, query->y, &candidate) ||
            (candidate.type_flags & NATIVE_COURSE_TYPE_TOP_COLLISION) == 0 ||
            (candidate.type_flags & query->forbidden_type_flags) != 0) {
            continue;
        }
        height = candidate.height;
        if (height > query->probe_z + query->max_above + epsilon ||
            height < query->probe_z - query->max_below - epsilon) {
            continue;
        }
        if (!found || height > best_height + epsilon ||
            (fabs(height - best_height) <= epsilon &&
             native_course_face_ref_compare(candidate.ref, best.ref) < 0)) {
            best = candidate;
            best_height = height;
            found = true;
        }
    }
    if (!found) return false;
    *sample = best;
    return true;
}

/* Compare semantic fields only: NativeCourseTopSample has padding before Z. */
static bool top_samples_equal(const NativeCourseTopSample *a,
                              const NativeCourseTopSample *b)
{
    return a->ref.patch_id == b->ref.patch_id &&
           a->ref.cell_index == b->ref.cell_index &&
           a->ref.face_kind == b->ref.face_kind &&
           a->ref.subindex == b->ref.subindex &&
           a->position.x == b->position.x &&
           a->position.y == b->position.y &&
           a->position.z == b->position.z &&
           a->normal.x == b->normal.x &&
           a->normal.y == b->normal.y &&
           a->normal.z == b->normal.z &&
           a->height == b->height &&
           a->region_id == b->region_id &&
           a->type_id == b->type_id &&
           a->cell_flags == b->cell_flags &&
           a->reserved == b->reserved &&
           a->type_flags == b->type_flags;
}

static bool support_query_matches_reference(
    const NativeCourseAsset *asset, const NativeCourseSupportQuery *query,
    size_t *tested_top_faces)
{
    NativeCourseTopSample direct;
    NativeCourseTopSample reference;
    bool direct_found;
    bool reference_found;
    memset(&direct, 0x35, sizeof(direct));
    memset(&reference, 0x53, sizeof(reference));
    direct_found = native_course_find_support(asset, query, &direct);
    reference_found = reference_find_support(asset, query, &reference,
                                             tested_top_faces);
    if (direct_found != reference_found) return false;
    return !direct_found || top_samples_equal(&direct, &reference);
}

static bool support_lookup_suite(const NativeCourseAsset *asset,
                                 unsigned *query_count,
                                 size_t *reference_face_tests)
{
    uint32_t random = UINT32_C(0x91e10da5);
    const double boundary_nudge = 0.25 * 0.5e-9;
    bool matches = true;
    *query_count = 0;
    *reference_face_tests = 0;
    for (int grid_y = 0; grid_y <= 3; ++grid_y) {
        for (int grid_x = 0; grid_x <= 4; ++grid_x) {
            for (int offset_y = -1; offset_y <= 1; ++offset_y) {
                for (int offset_x = -1; offset_x <= 1; ++offset_x) {
                    NativeCourseSupportQuery query = {
                        .x = grid_x * 0.25 + offset_x * boundary_nudge,
                        .y = grid_y * 0.25 + offset_y * boundary_nudge,
                        .probe_z = (grid_x + grid_y) % 2 ? 0.0625 : 2.0,
                        .max_above = 4.0,
                        .max_below = 4.0,
                        .preferred_skin = 0.05,
                        .preferred = native_course_invalid_face_ref(),
                        .forbidden_type_flags = 0,
                    };
                    size_t tested = 0;
                    matches = matches && support_query_matches_reference(
                        asset, &query, &tested);
                    *reference_face_tests += tested;
                    ++*query_count;
                }
            }
        }
    }
    for (unsigned iteration = 0; iteration < 3000; ++iteration) {
        NativeCourseSupportQuery query;
        size_t tested = 0;
        random = random * UINT32_C(1664525) + UINT32_C(1013904223);
        query.x = -0.25 + 1.5 * (double)(random & UINT32_C(0xffff)) /
                                      65535.0;
        random = random * UINT32_C(1664525) + UINT32_C(1013904223);
        query.y = -0.25 + 1.25 * (double)(random & UINT32_C(0xffff)) /
                                       65535.0;
        random = random * UINT32_C(1664525) + UINT32_C(1013904223);
        query.probe_z = -1.0 + 4.0 *
            (double)(random & UINT32_C(0xffff)) / 65535.0;
        random = random * UINT32_C(1664525) + UINT32_C(1013904223);
        query.max_above = 4.0 * (double)(random & UINT32_C(0xff)) / 255.0;
        random = random * UINT32_C(1664525) + UINT32_C(1013904223);
        query.max_below = 4.0 * (double)(random & UINT32_C(0xff)) / 255.0;
        query.preferred_skin = 0.15;
        query.preferred = native_course_invalid_face_ref();
        if (iteration % 7 == 0) {
            query.preferred = (NativeFaceRef){
                10,
                (random >> 8) % 12,
                NATIVE_COURSE_FACE_TOP,
                (uint16_t)((random >> 20) & 1),
            };
        }
        query.forbidden_type_flags = iteration % 11 == 0
            ? NATIVE_COURSE_TYPE_LETHAL_ACID : 0;
        matches = matches && support_query_matches_reference(
            asset, &query, &tested);
        *reference_face_tests += tested;
        ++*query_count;
    }
    return matches;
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
    {
        NativeCourseAsset subcell = native_course_fixture;
        NativeCourseWall wall = native_course_fixture.walls[0];
        wall.y0_q += 32;
        wall.y1_q += 32;
        subcell.walls = &wall;
        subcell.content_hash = native_course_content_hash(&subcell);
        CHECK(native_course_validate(&subcell, &result) &&
                  result.code == NATIVE_COURSE_VALID,
              "explicit walls retain valid half-cell Q24.8 endpoints");
    }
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
    unsigned wall_columns = 0;
    unsigned expected_wall_column_subindex = 0;
    bool round_trip = true;
    bool wall_column_order = true;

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
        if (face.ref.face_kind == NATIVE_COURSE_FACE_WALL_COLUMN) {
            if (face.ref.patch_id != 10 || face.ref.cell_index != 6 ||
                face.ref.subindex != expected_wall_column_subindex) {
                wall_column_order = false;
            }
            ++expected_wall_column_subindex;
            ++wall_columns;
        }
    }
    CHECK(tops == 26, "enabled cells emit exactly 26 top triangles");
    CHECK(undersides == 6,
          "the solid bridge emits exactly six underside triangles");
    CHECK(walls == 2, "one explicit wall emits exactly two triangles");
    CHECK(wall_columns == 8,
          "one exposed wall column emits four ordered side quads");
    CHECK(wall_column_order && expected_wall_column_subindex == 8,
          "wall-column faces iterate stably south/east/north/west then triangle");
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
        NativeFaceRef bad_column_subindex = {
            10, 6, NATIVE_COURSE_FACE_WALL_COLUMN, 8};
        NativeFaceRef first_column = {
            10, 6, NATIVE_COURSE_FACE_WALL_COLUMN, 0};
        NativeFaceRef last_column = {
            10, 6, NATIVE_COURSE_FACE_WALL_COLUMN, 7};
        CHECK(!native_course_face_ref_valid(reserved) &&
                  !native_course_face_ref_valid(bad_subindex) &&
                  native_course_face_ref_valid(first_column) &&
                  native_course_face_ref_valid(last_column) &&
                  !native_course_face_ref_valid(bad_column_subindex),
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
              top_samples_equal(&sample, &unchanged),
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

static void test_direct_support_lookup(void)
{
    NativeCourseAsset exact_i16 = native_course_fixture;
    NativeCourseAsset exact_i32 = native_course_fixture;
    NativeCoursePatch patches_i16[2];
    NativeCoursePatch patches_i32[2];
    NativeCoursePatchExtension patch_extensions[2] = {
        {
            .zero_sentinel_delta_q = INT32_MIN,
            .flags = NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL,
            .reserved = 0,
        },
        {0, 0, 0},
    };
    NativeCourseExtension extension;
    int16_t corners_i16[48];
    int32_t corners_i32[48];
    uint8_t render_masks[15];
    NativeCourseValidationResult result;
    const NativeCoursePatch *source = &native_course_fixture.patches[0];
    size_t cursor = 0;
    unsigned query_count = 0;
    size_t reference_face_tests = 0;
    unsigned total_queries = 0;
    size_t total_reference_face_tests = 0;
    bool shared_matches;
    bool i16_matches;
    bool i32_matches;

    puts("direct regular-grid support lookup");
    memcpy(patches_i16, native_course_fixture.patches, sizeof(patches_i16));
    memcpy(patches_i32, native_course_fixture.patches, sizeof(patches_i32));
    for (uint32_t row = 0; row < source->rows; ++row) {
        for (uint32_t column = 0; column < source->columns; ++column) {
            uint32_t first = row * (source->columns + 1u) + column;
            const uint32_t indices[4] = {
                first, first + 1u,
                first + source->columns + 1u,
                first + source->columns + 2u,
            };
            for (int corner = 0; corner < 4; ++corner) {
                int16_t value = native_course_fixture.height_deltas_q[
                    source->height_offset + indices[corner]];
                corners_i16[cursor] = value;
                corners_i32[cursor] = value;
                ++cursor;
            }
        }
    }
    for (size_t i = 0; i < native_course_fixture.cell_count; ++i) {
        render_masks[i] = native_course_fixture.cells[i].triangle_mask;
    }

    patches_i16[0].flags |= NATIVE_COURSE_PATCH_CELL_CORNERS;
    patches_i16[0].corner_height_offset = 0;
    patches_i16[0].corner_height_count = 48;
    exact_i16.required_features |= NATIVE_COURSE_FEATURE_CELL_CORNERS;
    exact_i16.patches = patches_i16;
    exact_i16.cell_corner_deltas_q = corners_i16;
    exact_i16.cell_corner_delta_count = 48;
    exact_i16.content_hash = native_course_content_hash(&exact_i16);

    patches_i32[0].flags |= NATIVE_COURSE_PATCH_CELL_CORNERS_I32;
    patches_i32[0].corner_height_offset = 0;
    patches_i32[0].corner_height_count = 48;
    extension = (NativeCourseExtension){
        .byte_size = sizeof(extension),
        .reserved = 0,
        .cell_corner_deltas_q32 = corners_i32,
        .cell_corner_delta_q32_count = 48,
        .render_triangle_masks = render_masks,
        .render_triangle_mask_count = 15,
        .patch_extensions = patch_extensions,
        .patch_extension_count = 2,
    };
    exact_i32.version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED;
    exact_i32.required_features |=
        NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
        NATIVE_COURSE_FEATURE_RENDER_MASKS |
        NATIVE_COURSE_FEATURE_ZERO_SENTINEL;
    exact_i32.patches = patches_i32;
    exact_i32.extension = &extension;
    exact_i32.content_hash = native_course_content_hash(&exact_i32);

    CHECK(native_course_validate(&exact_i16, &result) &&
              native_course_validate(&exact_i32, &result),
          "equivalence fixtures cover shared, int16-exact and int32-exact cells");
    CHECK(!native_course_patch_requires_authored_fascia(
              &native_course_fixture, &native_course_fixture.patches[0]) &&
              native_course_patch_requires_authored_fascia(
                  &exact_i32, &patches_i32[0]),
          "only sentinel patches require separately authored fascia");
    CHECK(native_course_face_is_visible(
              &native_course_fixture,
              (NativeFaceRef){20, 0, NATIVE_COURSE_FACE_UNDERSIDE, 0}),
          "legacy solid undersides retain collision-mask visibility");

    {
        int32_t saved[4];
        uint8_t saved_mask = render_masks[5];
        int32_t saved_sentinel = patch_extensions[0].zero_sentinel_delta_q;
        size_t base = 5u * 4u;
        memcpy(saved, &corners_i32[base], sizeof(saved));
        corners_i32[base + 0] = 8;
        corners_i32[base + 1] = 8;
        corners_i32[base + 2] = 100;
        corners_i32[base + 3] = 8;
        patch_extensions[0].zero_sentinel_delta_q = 100;
        render_masks[5] = 3;
        CHECK(native_course_effective_render_mask(
                  &exact_i32, &patches_i32[0], 5) == 1 &&
                  native_course_face_is_visible(
                      &exact_i32,
                      (NativeFaceRef){10, 5, NATIVE_COURSE_FACE_TOP, 0}) &&
                  !native_course_face_is_visible(
                      &exact_i32,
                      (NativeFaceRef){10, 5, NATIVE_COURSE_FACE_TOP, 1}),
              "sentinel filtering exposes only the proved visible top half");
        patches_i32[0].flags |= NATIVE_COURSE_PATCH_SOLID_UNDERSIDE;
        exact_i32.required_features |= NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE;
        CHECK(native_course_face_is_visible(
                  &exact_i32,
                  (NativeFaceRef){10, 5,
                                  NATIVE_COURSE_FACE_UNDERSIDE, 0}) &&
                  !native_course_face_is_visible(
                      &exact_i32,
                      (NativeFaceRef){10, 5,
                                      NATIVE_COURSE_FACE_UNDERSIDE, 1}),
              "solid undersides follow the same per-triangle visible mask");
        patches_i32[0].flags &=
            (uint16_t)~NATIVE_COURSE_PATCH_SOLID_UNDERSIDE;
        exact_i32.required_features &=
            ~(uint32_t)NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE;
        corners_i32[base + 0] = 100;
        CHECK(native_course_effective_render_mask(
                  &exact_i32, &patches_i32[0], 5) == 0 &&
                  !native_course_face_is_visible(
                      &exact_i32,
                      (NativeFaceRef){10, 5, NATIVE_COURSE_FACE_TOP, 0}) &&
                  !native_course_face_is_visible(
                      &exact_i32,
                      (NativeFaceRef){10, 5, NATIVE_COURSE_FACE_TOP, 1}),
              "a fully hidden mixed cell keeps both physics faces out of rendering");
        memcpy(&corners_i32[base], saved, sizeof(saved));
        render_masks[5] = saved_mask;
        patch_extensions[0].zero_sentinel_delta_q = saved_sentinel;
    }

    {
        int32_t saved_corner = corners_i32[2u * 4u + 2u];
        uint8_t saved_mask = render_masks[2];
        int32_t saved_sentinel = patch_extensions[0].zero_sentinel_delta_q;
        corners_i32[2u * 4u + 2u] = 100;
        render_masks[2] = 3;
        patch_extensions[0].zero_sentinel_delta_q = 100;
        exact_i32.content_hash = native_course_content_hash(&exact_i32);
        CHECK(!native_course_validate(&exact_i32, &result) &&
                  result.code == NATIVE_COURSE_INVALID_CELL,
              "raw render bits outside the physics mask cannot hide behind sentinel filtering");
        corners_i32[2u * 4u + 2u] = saved_corner;
        render_masks[2] = saved_mask;
        patch_extensions[0].zero_sentinel_delta_q = saved_sentinel;
        exact_i32.content_hash = native_course_content_hash(&exact_i32);
    }
    shared_matches = support_lookup_suite(
        &native_course_fixture, &query_count, &reference_face_tests);
    total_queries += query_count;
    total_reference_face_tests += reference_face_tests;
    i16_matches = support_lookup_suite(
        &exact_i16, &query_count, &reference_face_tests);
    total_queries += query_count;
    total_reference_face_tests += reference_face_tests;
    i32_matches = support_lookup_suite(
        &exact_i32, &query_count, &reference_face_tests);
    total_queries += query_count;
    total_reference_face_tests += reference_face_tests;
    CHECK(shared_matches && i16_matches && i32_matches,
          "%u boundary/random/preferred/layered queries exactly match the scan",
          total_queries);
    CHECK(total_reference_face_tests > 200000,
          "equivalence comparison exercised %zu reference top-face tests",
          total_reference_face_tests);

    {
        enum { columns = 128, rows = 128 };
        NativeCourseType types[2] = {
            {.id = 0},
            {
                .id = 1,
                .flags = NATIVE_COURSE_TYPE_RENDER_TOP |
                         NATIVE_COURSE_TYPE_TOP_COLLISION,
            },
        };
        NativeCoursePatch patch = {
            .id = 1,
            .columns = columns,
            .rows = rows,
            .cell_size_q = NATIVE_COURSE_V1_CELL_SIZE_Q,
            .height_offset = 0,
            .height_count = (columns + 1) * (rows + 1),
            .cell_offset = 0,
            .cell_count = columns * rows,
        };
        size_t height_count = (columns + 1u) * (rows + 1u);
        size_t cell_count = columns * rows;
        int16_t *heights = calloc(height_count, sizeof(*heights));
        NativeCourseCell *cells = calloc(cell_count, sizeof(*cells));
        NativeCourseAsset large = {0};
        NativeCourseSupportQuery query = {
            .x = 16.123,
            .y = 15.987,
            .probe_z = 0,
            .max_above = 0.1,
            .max_below = 0.1,
            .preferred_skin = 0,
            .preferred = native_course_invalid_face_ref(),
            .forbidden_type_flags = 0,
        };
        size_t scanned = 0;
        bool allocated = heights != NULL && cells != NULL;
        if (allocated) {
            for (size_t i = 0; i < cell_count; ++i) {
                cells[i] = (NativeCourseCell){
                    .region_id = 1,
                    .type_id = 1,
                    .triangle_mask = 3,
                    .diagonal = (uint8_t)(i & 1),
                };
            }
            large.types = types;
            large.type_count = 2;
            large.patches = &patch;
            large.patch_count = 1;
            large.height_deltas_q = heights;
            large.height_delta_count = height_count;
            large.cells = cells;
            large.cell_count = cell_count;
        }
        CHECK(allocated && support_query_matches_reference(
                  &large, &query, &scanned) && scanned == cell_count * 2,
              "16,384-cell proof bounds direct lookup to <=8 candidates "
              "instead of scanning %zu top faces", scanned);
        free(cells);
        free(heights);
    }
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
        NativeCourseVec3 arcade_position = {0.625f, 0.15f, 5.0f};
        NativeCourseVec3 arcade_velocity = {0.25f, 1.0f, 0.5f};
        NativeCourseBarrierResult result;
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay_result(
                  &native_course_fixture, NULL, &arcade_position,
                  &arcade_position,
                  &arcade_velocity, 0.20f, &result) &&
                  arcade_position.y < 0.051f &&
                  near(arcade_velocity.x, 0.25, 0.0001) &&
                  near(arcade_velocity.y, -1.0, 0.0001) &&
                  near(arcade_velocity.z, 0.5, 0.0001) &&
                  result.terrain_step_axes == 0,
              "arcade proxy walls reflect normal speed, preserve tangent, "
              "ignore Z, and report no terrain-step axis");
    }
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

static bool wall_envelope_overlaps_sphere(const NativeCourseWall *wall,
                                          NativeCourseVec3 position,
                                          float radius)
{
    float x0 = native_course_q_to_float(wall->x0_q);
    float y0 = native_course_q_to_float(wall->y0_q);
    float x1 = native_course_q_to_float(wall->x1_q);
    float y1 = native_course_q_to_float(wall->y1_q);
    float bottom0 = native_course_q_to_float(wall->bottom0_q);
    float bottom1 = native_course_q_to_float(wall->bottom1_q);
    float top0 = native_course_q_to_float(wall->top0_q);
    float top1 = native_course_q_to_float(wall->top1_q);
    float min_z = fminf(fminf(bottom0, bottom1), fminf(top0, top1));
    float max_z = fmaxf(fmaxf(bottom0, bottom1), fmaxf(top0, top1));
    return (wall->flags & NATIVE_COURSE_WALL_COLLIDABLE) != 0 &&
           position.x + radius >= fminf(x0, x1) &&
           position.x - radius <= fmaxf(x0, x1) &&
           position.y + radius >= fminf(y0, y1) &&
           position.y - radius <= fmaxf(y0, y1) &&
           position.z + radius >= min_z &&
           position.z - radius <= max_z;
}

static void test_wall_broadphase_equivalence(void)
{
    enum { wall_count = 1024, query_count = 4096 };
    NativeCourseWall *walls = calloc(wall_count, sizeof(*walls));
    NativeCourseAsset asset = {0};
    uint32_t random = UINT32_C(0xd1b54a35);
    size_t collidable_pairs = 0;
    size_t admitted_pairs = 0;
    bool matches = walls != NULL;

    puts("explicit wall broadphase equivalence");
    if (walls == NULL) {
        CHECK(false, "wall broadphase stress fixture allocates");
        return;
    }
    for (size_t i = 0; i < wall_count; ++i) {
        int32_t base_x = (int32_t)(i % 64u) * 512;
        int32_t base_y = (int32_t)(i / 64u) * 512;
        int32_t bottom = ((int32_t)(i % 7u) - 3) * 32;
        int shape = (int)(i % 3u);
        walls[i] = (NativeCourseWall){
            .id = (uint32_t)(1000u + i),
            .patch_id = 1,
            .flags = (uint16_t)(NATIVE_COURSE_WALL_COLLIDABLE |
                                ((i & 1u) != 0
                                     ? NATIVE_COURSE_WALL_TWO_SIDED : 0)),
            .winding = (uint8_t)((i >> 1u) & 1u),
            .x0_q = base_x,
            .y0_q = base_y,
            .x1_q = base_x + (shape != 1 ? 384 : 0),
            .y1_q = base_y + (shape != 0 ? 384 : 0),
            .bottom0_q = bottom,
            .bottom1_q = bottom + (int32_t)(i % 5u) * 8,
            .top0_q = bottom + 640,
            .top1_q = bottom + 640 - (int32_t)(i % 11u) * 6,
        };
        if (i % 19u == 0) {
            walls[i].flags &=
                (uint16_t)~NATIVE_COURSE_WALL_COLLIDABLE;
        }
    }
    asset.walls = walls;
    asset.wall_count = wall_count;

    for (size_t q = 0; q < query_count && matches; ++q) {
        NativeCourseVec3 position;
        NativeCourseVec3 velocity;
        float radius;
        if ((q & 3u) == 0) {
            size_t wall_index = (q * 37u) % wall_count;
            const NativeCourseWall *wall;
            float x0, y0, x1, y1, dx, dy, length;
            float nx, ny;
            while ((walls[wall_index].flags &
                    NATIVE_COURSE_WALL_COLLIDABLE) == 0) {
                wall_index = (wall_index + 1u) % wall_count;
            }
            wall = &walls[wall_index];
            x0 = native_course_q_to_float(wall->x0_q);
            y0 = native_course_q_to_float(wall->y0_q);
            x1 = native_course_q_to_float(wall->x1_q);
            y1 = native_course_q_to_float(wall->y1_q);
            dx = x1 - x0;
            dy = y1 - y0;
            length = hypotf(dx, dy);
            nx = dy / length;
            ny = -dx / length;
            if (wall->winding != 0) {
                nx = -nx;
                ny = -ny;
            }
            position = (NativeCourseVec3){
                (x0 + x1) * 0.5f + nx * 0.08f,
                (y0 + y1) * 0.5f + ny * 0.08f,
                native_course_q_to_float(wall->bottom0_q + 256),
            };
            velocity = (NativeCourseVec3){-nx * 2.0f, -ny * 2.0f, 0.1f};
            radius = 0.30f;
        } else {
            int32_t rx;
            int32_t ry;
            int32_t rz;
            int32_t rvx;
            int32_t rvy;
            int32_t rvz;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            rx = (int32_t)(random % 34816u) - 768;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            ry = (int32_t)(random % 10240u) - 768;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            rz = (int32_t)(random % 1536u) - 384;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            rvx = (int32_t)(random % 2049u) - 1024;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            rvy = (int32_t)(random % 2049u) - 1024;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            rvz = (int32_t)(random % 2049u) - 1024;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            position = (NativeCourseVec3){(float)rx / 256.0f,
                                          (float)ry / 256.0f,
                                          (float)rz / 256.0f};
            velocity = (NativeCourseVec3){(float)rvx / 256.0f,
                                          (float)rvy / 256.0f,
                                          (float)rvz / 256.0f};
            radius = (float)(32u + random % 193u) / 256.0f;
        }
        {
            NativeCourseVec3 reference_position = position;
            NativeCourseVec3 reference_velocity = velocity;
            NativeCourseVec3 direct_position = position;
            NativeCourseVec3 direct_velocity = velocity;
            bool reference_hit = reference_resolve_sphere_walls(
                &asset, &reference_position, &reference_velocity, radius);
            bool direct_hit = native_course_resolve_sphere_walls(
                &asset, &direct_position, &direct_velocity, radius);
            matches = reference_hit == direct_hit &&
                      reference_position.x == direct_position.x &&
                      reference_position.y == direct_position.y &&
                      reference_position.z == direct_position.z &&
                      reference_velocity.x == direct_velocity.x &&
                      reference_velocity.y == direct_velocity.y &&
                      reference_velocity.z == direct_velocity.z;
        }
        for (size_t i = 0; i < wall_count; ++i) {
            if ((walls[i].flags & NATIVE_COURSE_WALL_COLLIDABLE) == 0) {
                continue;
            }
            ++collidable_pairs;
            if (wall_envelope_overlaps_sphere(&walls[i], position, radius)) {
                ++admitted_pairs;
            }
        }
    }
    CHECK(matches,
          "%u deterministic collision queries are bit-exact with the old narrow phase",
          query_count);
    CHECK(admitted_pairs * 100u < collidable_pairs * 2u,
          "coarse envelopes admit %zu of %zu wall/query pairs (<2%%)",
          admitted_pairs, collidable_pairs);
    free(walls);
}

static void test_course_barrier_collision(void)
{
    NativeCourseFace face;
    NativeCourseVec3 normal;

    puts("solid underside and wall-column barriers");
    CHECK(native_course_face_from_ref(
              &native_course_fixture,
              (NativeFaceRef){10, 6, NATIVE_COURSE_FACE_WALL_COLUMN, 2},
              &face),
          "wall-column east side is available from the canonical collision builder");
    normal = face_normal(&face);
    CHECK(normal.x > 0.999f && fabsf(normal.y) < 0.0001f &&
              fabsf(normal.z) < 0.0001f,
          "canonical wall-column winding points outward");
    CHECK(face.vertices_q[1].z == 48 && face.vertices_q[2].z == 32,
          "a half-mask diagonal neighbor without the opposite physics edge exposes the raw column base");

    {
        NativeCourseVec3 position = {0.375f, 0.625f, 1.65f};
        NativeCourseVec3 velocity = {0, 0, 1};
        CHECK(native_course_resolve_sphere_barriers(
                  &native_course_fixture, &position, &velocity, 0.20f),
              "a sphere below a layered bridge resolves against its solid underside");
        CHECK(near(position.z, 1.55, 0.0001) &&
                  near(velocity.z, 0.0, 0.0001),
              "underside contact pushes downward and removes only inward velocity");
    }
    {
        NativeCourseVec3 position = {0.375f, 0.625f, 1.85f};
        NativeCourseVec3 velocity = {0, 0, -1};
        NativeCourseVec3 original_position = position;
        NativeCourseVec3 original_velocity = velocity;
        CHECK(!native_course_resolve_sphere_barriers(
                  &native_course_fixture, &position, &velocity, 0.10f) &&
                  memcmp(&position, &original_position, sizeof(position)) == 0 &&
                  memcmp(&velocity, &original_velocity, sizeof(velocity)) == 0,
              "the solid underside is one-sided and ignores its upper back face");
    }
    {
        NativeCourseVec3 position = {0.20f, 0.80f, 1.70f};
        NativeCourseVec3 velocity = {1, -1, 1};
        CHECK(native_course_resolve_sphere_barriers(
                  &native_course_fixture, &position, &velocity, 0.15f) &&
                  isfinite(position.x) && isfinite(position.y) &&
                  isfinite(position.z) && position.z < 1.70f,
              "closest-point collision resolves an underside vertex beyond the cell XY footprint");
    }
    {
        NativeCourseVec3 position = {0.83f, 0.375f, 0.70f};
        NativeCourseVec3 velocity = {-1, 0, 0};
        NativeCourseBarrierResult result;
        CHECK(native_course_resolve_sphere_barriers_with_overlay_result(
                  &native_course_fixture, NULL, &position, &velocity, 0.12f,
                  &result) &&
                  position.x > 0.869f && fabsf(velocity.x) < 0.0001f &&
                  result.terrain_step_axes == 0,
              "derived wall-column contact does not report a terrain-step axis");
    }
    {
        NativeCourseAsset derived_only = native_course_fixture;
        NativeCourseVec3 position = {0.83f, 0.375f, 0.70f};
        NativeCourseVec3 velocity = {-1, 0.25f, 0.10f};
        derived_only.walls = NULL;
        derived_only.wall_count = 0;
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &derived_only, NULL, &position, &position, &velocity,
                  0.12f) &&
                  near(position.x, 0.87, 0.0001) &&
                  near(position.y, 0.375, 0.0001) &&
                  near(position.z, 0.70, 0.0001) &&
                  near(velocity.x, 1.0, 0.0001) &&
                  near(velocity.y, 0.25, 0.0001) &&
                  near(velocity.z, 0.10, 0.0001),
              "arcade wall columns reverse normal speed and keep tangent "
              "speed (p %.4f,%.4f,%.4f v %.4f,%.4f,%.4f)",
              position.x, position.y, position.z,
              velocity.x, velocity.y, velocity.z);
    }
    {
        NativeCourseVec3 position = {0.70f, 0.375f, 0.70f};
        NativeCourseVec3 velocity = {1, 0, 0};
        NativeCourseVec3 original_position = position;
        NativeCourseVec3 original_velocity = velocity;
        CHECK(!native_course_resolve_sphere_barriers(
                  &native_course_fixture, &position, &velocity, 0.04f) &&
                  memcmp(&position, &original_position, sizeof(position)) == 0 &&
                  memcmp(&velocity, &original_velocity, sizeof(velocity)) == 0,
              "a wall-column side ignores its interior back face");
    }
    {
        NativeCourseAsset sloped = native_course_fixture;
        NativeCoursePatch patches[2];
        int16_t heights[28];
        NativeCourseVec3 point;
        NativeCourseVec3 position;
        NativeCourseVec3 velocity;
        memcpy(patches, native_course_fixture.patches, sizeof(patches));
        memcpy(heights, native_course_fixture.height_deltas_q,
               sizeof(heights));
        for (size_t i = 20; i < 28; i += 2) {
            heights[i] = 0;
            heights[i + 1] = 64;
        }
        sloped.patches = patches;
        sloped.height_deltas_q = heights;
        CHECK(native_course_face_from_ref(
                  &sloped,
                  (NativeFaceRef){20, 2, NATIVE_COURSE_FACE_UNDERSIDE, 1},
                  &face),
              "sloped solid underside face is generated exactly");
        normal = face_normal(&face);
        point = (NativeCourseVec3){
            (native_course_q_to_float(face.vertices_q[0].x) +
             native_course_q_to_float(face.vertices_q[1].x) +
             native_course_q_to_float(face.vertices_q[2].x)) / 3.0f,
            (native_course_q_to_float(face.vertices_q[0].y) +
             native_course_q_to_float(face.vertices_q[1].y) +
             native_course_q_to_float(face.vertices_q[2].y)) / 3.0f,
            (native_course_q_to_float(face.vertices_q[0].z) +
             native_course_q_to_float(face.vertices_q[1].z) +
             native_course_q_to_float(face.vertices_q[2].z)) / 3.0f,
        };
        position = (NativeCourseVec3){point.x + normal.x * 0.10f,
                                      point.y + normal.y * 0.10f,
                                      point.z + normal.z * 0.10f};
        velocity = (NativeCourseVec3){-normal.x, -normal.y, -normal.z};
        CHECK(native_course_resolve_sphere_barriers(
                  &sloped, &position, &velocity, 0.15f) &&
                  fabsf((position.x - point.x) * normal.x +
                        (position.y - point.y) * normal.y +
                        (position.z - point.z) * normal.z - 0.15f) < 0.0002f &&
                  fabsf(velocity.x * normal.x + velocity.y * normal.y +
                        velocity.z * normal.z) < 0.0002f,
              "sloped underside uses its exact triangle normal for response");
    }

    {
        NativeCourseType types[3] = {
            {0, 0, 0, 0, 0},
            {1, 0, 0, 256,
             NATIVE_COURSE_TYPE_RENDER_TOP |
             NATIVE_COURSE_TYPE_TOP_COLLISION |
             NATIVE_COURSE_TYPE_WALL_COLUMN |
             NATIVE_COURSE_TYPE_WALL_COLLISION},
            {2, 0, 0, 256,
             NATIVE_COURSE_TYPE_RENDER_TOP |
             NATIVE_COURSE_TYPE_TOP_COLLISION |
             NATIVE_COURSE_TYPE_WALL_COLUMN |
             NATIVE_COURSE_TYPE_WALL_COLLISION},
        };
        NativeCoursePatch patch = {
            .id = 99, .columns = 2, .rows = 1,
            .cell_size_q = 64,
            .flags = NATIVE_COURSE_PATCH_CELL_CORNERS,
            .height_count = 6, .corner_height_count = 8, .cell_count = 2,
        };
        int16_t heights[6] = {0};
        int16_t corners[8] = {0};
        NativeCourseCell cells[2] = {
            {.region_id = 1, .type_id = 1, .triangle_mask = 3},
            {.region_id = 1, .type_id = 2, .triangle_mask = 3},
        };
        NativeCourseAsset adjacent = {
            .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS,
            .types = types, .type_count = 3,
            .patches = &patch, .patch_count = 1,
            .height_deltas_q = heights, .height_delta_count = 6,
            .cell_corner_deltas_q = corners, .cell_corner_delta_count = 8,
            .cells = cells, .cell_count = 2,
        };
        CHECK(!native_course_wall_column_face(&adjacent, 99, 0, 2,
                                               &face) &&
                  !native_course_wall_column_face(&adjacent, 99, 1, 6,
                                                   &face),
              "equal adjacent wall columns omit their buried shared side");
        types[2].flags = NATIVE_COURSE_TYPE_RENDER_TOP;
        types[2].wall_height_q = 0;
        for (int i = 4; i < 8; ++i) corners[i] = 256;
        CHECK(native_course_wall_column_face(&adjacent, 99, 0, 2,
                                              &face) &&
                  face.vertices_q[1].z == 0,
              "a valid render-only neighbor at equal raw height cannot bury a collidable column side");
        types[2].flags = NATIVE_COURSE_TYPE_RENDER_TOP |
                         NATIVE_COURSE_TYPE_TOP_COLLISION;
        cells[1].triangle_mask = 1;
        cells[1].diagonal = 0;
        CHECK(native_course_wall_column_face(&adjacent, 99, 0, 2,
                                              &face) &&
                  face.vertices_q[1].z == 0,
              "diagonal-0 half-mask neighbor without its west physics edge leaves the raw base exposed");
        cells[1].triangle_mask = 2;
        cells[1].diagonal = 1;
        CHECK(native_course_wall_column_face(&adjacent, 99, 0, 2,
                                              &face) &&
                  face.vertices_q[1].z == 0,
              "diagonal-1 half-mask neighbor without its west physics edge leaves the raw base exposed");
        types[2].flags = NATIVE_COURSE_TYPE_RENDER_TOP |
                         NATIVE_COURSE_TYPE_TOP_COLLISION |
                         NATIVE_COURSE_TYPE_WALL_COLUMN |
                         NATIVE_COURSE_TYPE_WALL_COLLISION;
        for (int i = 4; i < 8; ++i) corners[i] = 0;
        cells[1].triangle_mask = 3;
        cells[1].diagonal = 0;
        types[2].wall_height_q = 128;
        CHECK(native_course_wall_column_face(&adjacent, 99, 0, 2,
                                              &face) &&
                  face.vertices_q[0].z == 256 &&
                  face.vertices_q[1].z == 128 &&
                  !native_course_wall_column_face(&adjacent, 99, 1, 6,
                                                   &face),
              "only the taller adjacent column emits the unequal exposed interval");
        types[1].wall_height_q = 5;
        cells[1].type_id = 1;
        {
            NativeCourseVec3 position = {-0.01f, 0.125f, 0.01f};
            NativeCourseVec3 velocity = {1, 0, 0};
            CHECK(native_course_wall_column_face(&adjacent, 99, 0, 6,
                                                  &face) &&
                      native_course_resolve_sphere_barriers(
                          &adjacent, &position, &velocity, 0.02f) &&
                      position.x < -0.019f && fabsf(velocity.x) < 0.0001f,
                  "every positive authored Q-height column remains collidable");
        }
    }

    {
        NativeCourseType types[2] = {
            {0, 0, 0, 0, 0},
            {1, 0, 0, 0,
             NATIVE_COURSE_TYPE_RENDER_TOP |
             NATIVE_COURSE_TYPE_TOP_COLLISION},
        };
        NativeCoursePatch patch = {
            .id = 77, .columns = 1, .rows = 1, .cell_size_q = 64,
            .flags = NATIVE_COURSE_PATCH_CELL_CORNERS,
            .height_count = 4, .corner_height_count = 4, .cell_count = 1,
        };
        int16_t shared_heights[4] = {0};
        int16_t corners[4] = {0, 512, 0, 512};
        NativeCourseCell cell = {
            .region_id = 1, .type_id = 1, .triangle_mask = 3,
        };
        NativeCourseAsset steep = {
            .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS,
            .types = types, .type_count = 2,
            .patches = &patch, .patch_count = 1,
            .height_deltas_q = shared_heights, .height_delta_count = 4,
            .cell_corner_deltas_q = corners, .cell_corner_delta_count = 4,
            .cells = &cell, .cell_count = 1,
        };
        NativeCourseSupportQuery query = {
            .x = 0.125, .y = 0.125, .probe_z = 1.0,
            .max_above = 0.01, .max_below = 0.01,
            .preferred = native_course_invalid_face_ref(),
        };
        NativeCourseTopSample before;
        NativeCourseTopSample after;
        NativeCourseVec3 position = {0.125f, 0.125f, 1.05f};
        NativeCourseVec3 velocity = {0.5f, 0, 0};
        NativeCourseVec3 original_position = position;
        NativeCourseVec3 original_velocity = velocity;
        CHECK(native_course_find_support(&steep, &query, &before) &&
                  before.normal.z < 0.2f &&
                  !native_course_resolve_sphere_barriers(
                      &steep, &position, &velocity, 0.05f) &&
                  native_course_find_support(&steep, &query, &after) &&
                  top_samples_equal(&before, &after) &&
                  memcmp(&position, &original_position, sizeof(position)) == 0 &&
                  memcmp(&velocity, &original_velocity, sizeof(velocity)) == 0,
              "steep top support remains exact and is not mistaken for a barrier");
    }

    {
        NativeCourseVec3 first_position = {0.83f, 0.26f, 0.70f};
        NativeCourseVec3 first_velocity = {-1, -0.5f, 0.25f};
        NativeCourseVec3 second_position = first_position;
        NativeCourseVec3 second_velocity = first_velocity;
        bool first = native_course_resolve_sphere_barriers(
            &native_course_fixture, &first_position, &first_velocity, 0.14f);
        bool second = native_course_resolve_sphere_barriers(
            &native_course_fixture, &second_position, &second_velocity, 0.14f);
        CHECK(first && second &&
                  memcmp(&first_position, &second_position,
                         sizeof(first_position)) == 0 &&
                  memcmp(&first_velocity, &second_velocity,
                         sizeof(first_velocity)) == 0,
              "three fixed derived passes and one authored-wall pass are bit-deterministic at a compound corner");
    }
}

static void test_terrain_riser_collision(void)
{
    NativeCourseType types[2] = {
        {0, 0, 0, 0, 0},
        {1, 0, 0, 0,
         NATIVE_COURSE_TYPE_RENDER_TOP |
         NATIVE_COURSE_TYPE_TOP_COLLISION},
    };
    NativeCoursePatch patch = {
        .id = 88, .columns = 2, .rows = 1, .cell_size_q = 64,
        .flags = NATIVE_COURSE_PATCH_CELL_CORNERS,
        .height_count = 6, .corner_height_count = 8, .cell_count = 2,
    };
    int16_t heights[6] = {0};
    int16_t corners[8] = {80, 80, 80, 80, 0, 0, 0, 0};
    NativeCourseCell cells[2] = {
        {.region_id = 1, .type_id = 1, .triangle_mask = 3},
        {.region_id = 1, .type_id = 1, .triangle_mask = 3},
    };
    NativeCourseAsset asset = {
        .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS |
                             NATIVE_COURSE_FEATURE_TERRAIN_RISERS,
        .types = types, .type_count = 2,
        .patches = &patch, .patch_count = 1,
        .height_deltas_q = heights, .height_delta_count = 6,
        .cell_corner_deltas_q = corners, .cell_corner_delta_count = 8,
        .cells = cells, .cell_count = 2,
    };
    NativeCourseFace face;
    NativeCourseVec3 normal;

    puts("arcade terrain riser barriers");
    CHECK(native_course_terrain_riser_face(&asset, 88, 0, 2, &face) &&
              native_course_face_from_ref(&asset, face.ref, &face),
          "a ten-raw-height step has a stable derived east-side face");
    normal = face_normal(&face);
    CHECK(normal.x > 0.999f && fabsf(normal.y) < 0.0001f &&
              fabsf(normal.z) < 0.0001f,
          "the high cell's riser normal points outward toward low terrain");
    {
        NativeCourseVec3 position = {0.35f, 0.125f, 0.155f};
        NativeCourseVec3 velocity = {-1.0f, 0.0f, 0.0f};
        CHECK(native_course_resolve_sphere_barriers(
                  &asset, &position, &velocity, 0.155f) &&
                  position.x > 0.4049f && fabsf(velocity.x) < 0.0001f,
              "a low-side marble stops outside a ten-raw-height step");
    }
    {
        NativeCourseVec3 position = {0.35f, 0.125f, 0.155f};
        NativeCourseVec3 velocity = {-1.0f, 0.25f, 0.0f};
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &position, &position, &velocity, 0.155f) &&
                  position.x > 0.4049f && near(velocity.x, 1.0, 0.0001) &&
                  near(velocity.y, 0.25, 0.0001),
              "arcade terrain risers reflect normal speed and preserve tangent");
    }
    {
        NativeCourseAsset malformed_steps = asset;
        NativeCourseVec3 position = {0.35f, 0.125f, 0.155f};
        NativeCourseVec3 velocity = {-1.0f, 0.25f, 0.0f};
        malformed_steps.required_features |=
            NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS;
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &malformed_steps, NULL, &position, &position, &velocity,
                  0.155f) &&
                  position.x > 0.4049f && near(velocity.x, 1.0, 0.0001) &&
                  near(velocity.y, 0.25, 0.0001),
              "an invalid exact-step contract retains ordinary riser confinement");
    }
    {
        NativeCourseVec3 legacy_position = {0.35f, 0.40f, 0.155f};
        NativeCourseVec3 legacy_velocity = {-1.0f, 0.25f, 0.0f};
        NativeCourseVec3 arcade_position = legacy_position;
        NativeCourseVec3 arcade_velocity = legacy_velocity;
        NativeCourseVec3 previous_position = arcade_position;
        CHECK(!native_course_resolve_sphere_barriers(
                  &asset, &legacy_position, &legacy_velocity, 0.155f) &&
                  native_course_resolve_arcade_sphere_barriers_with_overlay(
                      &asset, NULL, &previous_position, &arcade_position,
                      &arcade_velocity, 0.155f) &&
                  arcade_position.x > 0.4049f &&
                  near(arcade_position.y, 0.40, 0.0001) &&
                  near(arcade_velocity.x, 1.0, 0.0001) &&
                  near(arcade_velocity.y, 0.25, 0.0001),
              "arcade risers block the axis-expanded step corner instead of sliding past");
    }
    {
        const float tangent_boundaries[2] = {
            -0.155f,
            0.25f + 0.155f,
        };
        bool excluded = true;
        for (size_t i = 0; i < 2; ++i) {
            NativeCourseVec3 position = {
                0.35f, tangent_boundaries[i], 0.155f,
            };
            NativeCourseVec3 previous_position = position;
            NativeCourseVec3 velocity = {-1.0f, 0.25f, 0.0f};
            excluded = excluded &&
                !native_course_resolve_arcade_sphere_barriers_with_overlay(
                    &asset, NULL, &previous_position, &position,
                    &velocity, 0.155f);
        }
        CHECK(excluded,
              "arcade riser tangent bounds stay exclusive at both endpoints");
    }
    {
        NativeCourseVec3 position = {0.20f, 0.125f, 0.15f};
        NativeCourseVec3 velocity = {1.0f, 0.0f, 0.0f};
        NativeCourseVec3 original_position = position;
        NativeCourseVec3 original_velocity = velocity;
        CHECK(!native_course_resolve_sphere_barriers(
                  &asset, &position, &velocity, 0.10f) &&
                  memcmp(&position, &original_position, sizeof(position)) == 0 &&
                  memcmp(&velocity, &original_velocity, sizeof(velocity)) == 0,
              "the same riser is one-sided so a marble may roll down it");
    }
    for (int i = 0; i < 4; ++i) corners[i] = 56;
    {
        NativeCourseVec3 position = {0.35f, 0.125f, 0.155f};
        NativeCourseVec3 velocity = {-1.0f, 0.0f, 0.0f};
        CHECK(native_course_terrain_riser_face(&asset, 88, 0, 2, &face) &&
                  native_course_resolve_sphere_barriers(
                      &asset, &position, &velocity, 0.155f),
              "a seven-raw-height rim remains a collidable riser");
    }
    for (int i = 0; i < 4; ++i) corners[i] = 24;
    {
        NativeCourseVec3 position = {0.35f, 0.125f, 0.155f};
        NativeCourseVec3 velocity = {-1.0f, 0.0f, 0.0f};
        NativeCourseVec3 original_position = position;
        NativeCourseVec3 original_velocity = velocity;
        CHECK(!native_course_terrain_riser_face(&asset, 88, 0, 2, &face) &&
                  !native_course_resolve_sphere_barriers(
                      &asset, &position, &velocity, 0.155f) &&
                  memcmp(&position, &original_position, sizeof(position)) == 0 &&
                  memcmp(&velocity, &original_velocity, sizeof(velocity)) == 0,
              "a three-raw-height seam stays below the preview riser threshold");
    }
    for (int i = 0; i < 4; ++i) corners[i] = 80;
    cells[1].type_id = 0;
    cells[1].triangle_mask = 0;
    CHECK(!native_course_terrain_riser_face(&asset, 88, 0, 2, &face),
          "a deck-to-void edge remains a real fall rather than an invisible wall");
}

static void test_raw_zero_terrain_side(void)
{
    const int32_t sentinel_q = -131072;
    NativeCourseType types[2] = {
        {0, 0, 0, 0, 0},
        {1, 0, 0, 0,
         NATIVE_COURSE_TYPE_RENDER_TOP |
         NATIVE_COURSE_TYPE_TOP_COLLISION},
    };
    NativeCoursePatch patch = {
        .id = 89, .columns = 2, .rows = 1, .cell_size_q = 64,
        .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
        .corner_height_count = 8, .cell_count = 2,
    };
    int32_t corners[8] = {
        -131072, -131072, -131072, -131072,
        -288, -288, -288, -288,
    };
    uint8_t render_masks[2] = {0, 3};
    NativeCourseCell cells[2] = {
        {.region_id = 1, .type_id = 1, .triangle_mask = 3},
        {.region_id = 1, .type_id = 1, .triangle_mask = 3},
    };
    NativeCoursePatchExtension patch_extension = {
        .zero_sentinel_delta_q = -131072,
        .flags = NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL,
    };
    NativeCourseExtension extension = {
        .byte_size = sizeof(extension),
        .cell_corner_deltas_q32 = corners,
        .cell_corner_delta_q32_count = 8,
        .render_triangle_masks = render_masks,
        .render_triangle_mask_count = 2,
        .patch_extensions = &patch_extension,
        .patch_extension_count = 1,
    };
    NativeCourseAsset asset = {
        .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                             NATIVE_COURSE_FEATURE_RENDER_MASKS |
                             NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
                             NATIVE_COURSE_FEATURE_TERRAIN_RISERS,
        .types = types, .type_count = 2,
        .patches = &patch, .patch_count = 1,
        .cells = cells, .cell_count = 2,
        .extension = &extension,
    };
    NativeCourseFace face;

    puts("arcade physical raw-zero terrain sides");
    CHECK(!native_course_terrain_riser_face(&asset, 89, 1, 6, &face),
          "the public/render-facing riser path still hides raw-zero sides");
    {
        NativeCourseFaceIterator iterator;
        size_t visible_faces = 0;
        native_course_face_iterator_init(&iterator);
        while (native_course_face_next(&asset, &iterator, &face)) {
            if (native_course_face_is_visible(&asset, face.ref)) {
                ++visible_faces;
            }
        }
        CHECK(visible_faces == 2,
              "raw-zero collision eligibility emits no renderer face");
    }
    {
        NativeCourseVec3 previous = {0.18f, 0.10f, -5.0f};
        NativeCourseVec3 position = {0.20f, 0.12f, -5.0f};
        NativeCourseVec3 velocity = {1.0f, 0.25f, -0.5f};
        NativeCourseVec3 legacy_position = position;
        NativeCourseVec3 legacy_velocity = velocity;
        CHECK(!native_course_resolve_sphere_barriers(
                  &asset, &legacy_position, &legacy_velocity, 0.155f) &&
                  native_course_resolve_arcade_sphere_barriers_with_overlay(
                      &asset, NULL, &previous, &position,
                      &velocity, 0.155f) &&
                  near(position.x, previous.x, 0.000001) &&
                  near(position.y, 0.12, 0.000001) &&
                  near(position.z, -5.0, 0.000001) &&
                  near(velocity.x, -1.0, 0.000001) &&
                  near(velocity.y, 0.25, 0.000001) &&
                  near(velocity.z, -0.5, 0.000001),
              "an arcade low-side hit restores normal position and speed only");
    }
    {
        float high_edge_z = native_course_q_to_float(-288);
        NativeCourseVec3 previous = {
            0.18f, 0.12f,
            high_edge_z - 3.0f / 32.0f + 0.155f,
        };
        NativeCourseVec3 position = {
            0.20f, 0.12f,
            high_edge_z - 3.0f / 32.0f + 0.155f,
        };
        NativeCourseVec3 velocity = {1.0f, 0.0f, 0.0f};
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "a high edge only three raw above the marble does not reflect");

        previous.z = high_edge_z - 4.0f / 32.0f + 0.155f;
        position = (NativeCourseVec3){
            0.20f, 0.12f,
            high_edge_z - 4.0f / 32.0f + 0.155f,
        };
        velocity = (NativeCourseVec3){1.0f, 0.0f, 0.0f};
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f) &&
                  near(position.x, previous.x, 0.000001) &&
                  velocity.x < -0.99f,
              "a high edge exactly four raw above the marble reflects");
    }
    {
        const float half_cell = 4.0f / 32.0f;
        const float epsilon = 1.0f / 4096.0f;
        NativeCourseVec3 previous = {0.10f, 0.12f, -5.0f};
        NativeCourseVec3 position = {
            0.25f - half_cell + epsilon, 0.12f, -5.0f,
        };
        NativeCourseVec3 velocity = {1.0f, 0.0f, 0.0f};
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "a normal distance just inside four raw reflects");

        position = (NativeCourseVec3){
            0.25f - half_cell, 0.12f, -5.0f,
        };
        velocity = (NativeCourseVec3){1.0f, 0.0f, 0.0f};
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "a normal distance of exactly four raw does not reflect");

        position = (NativeCourseVec3){
            0.25f - half_cell - epsilon, 0.12f, -5.0f,
        };
        velocity = (NativeCourseVec3){1.0f, 0.0f, 0.0f};
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "a normal distance beyond four raw does not reflect");
    }
    {
        NativeCourseVec3 previous = {0.30f, 0.12f, -1.0f};
        NativeCourseVec3 position = {0.20f, 0.12f, -1.0f};
        NativeCourseVec3 velocity = {-1.0f, 0.0f, -0.25f};
        NativeCourseVec3 original_position = position;
        NativeCourseVec3 original_velocity = velocity;
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f) &&
                  memcmp(&position, &original_position, sizeof(position)) == 0 &&
                  memcmp(&velocity, &original_velocity, sizeof(velocity)) == 0,
              "high-deck to raw-zero travel remains a one-sided real fall");
    }
    {
        NativeCourseVec3 previous = {0.18f, 0.35f, -5.0f};
        NativeCourseVec3 position = {
            0.20f, 0.25f + 0.424f * 0.25f, -5.0f,
        };
        NativeCourseVec3 velocity = {1.0f, 0.25f, 0.0f};
        CHECK(native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f) &&
                  near(position.x, previous.x, 0.000001) &&
                  near(position.y, 0.356, 0.000001) &&
                  velocity.x < -0.99f && velocity.y > 0.24f,
              "the square half-cell endpoint catches the observed 0.424 overrun");
    }
    {
        const float half_cell = 4.0f / 32.0f;
        const float epsilon = 1.0f / 4096.0f;
        NativeCourseVec3 previous = {0.18f, 0.35f, -5.0f};
        NativeCourseVec3 position = {
            0.20f, 0.25f + half_cell, -5.0f,
        };
        NativeCourseVec3 velocity = {1.0f, 0.25f, 0.0f};
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "an endpoint overrun of exactly four raw does not reflect");

        position = (NativeCourseVec3){
            0.20f, 0.25f + half_cell + epsilon, -5.0f,
        };
        velocity = (NativeCourseVec3){1.0f, 0.25f, 0.0f};
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "an endpoint overrun beyond four raw does not reflect");
    }
    for (int i = 4; i < 8; ++i) corners[i] = sentinel_q + 24;
    {
        float low_z = native_course_q_to_float(sentinel_q);
        NativeCourseVec3 previous = {0.18f, 0.12f, low_z + 0.155f};
        NativeCourseVec3 position = {0.20f, 0.12f, low_z + 0.155f};
        NativeCourseVec3 velocity = {1.0f, 0.0f, 0.0f};
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "a three-raw-height physical seam stays below the riser threshold");
    }
    for (int i = 4; i < 8; ++i) corners[i] = -288;
    cells[0].type_id = 0;
    cells[0].triangle_mask = 0;
    {
        NativeCourseVec3 previous = {0.18f, 0.12f, -5.0f};
        NativeCourseVec3 position = {0.20f, 0.12f, -5.0f};
        NativeCourseVec3 velocity = {1.0f, 0.0f, 0.0f};
        CHECK(!native_course_resolve_arcade_sphere_barriers_with_overlay(
                  &asset, NULL, &previous, &position,
                  &velocity, 0.155f),
              "a truly absent low cell remains void rather than an invisible wall");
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

    {
        NativeCourseWallCollisionBox box = {96, 64, 224, 96};
        NativeCourseExtension extension = {
            .byte_size = sizeof(extension),
            .wall_collision_boxes = &box,
            .wall_collision_box_count = 1,
        };
        malformed = native_course_fixture;
        malformed.version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED;
        malformed.required_features |=
            NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES;
        malformed.extension = &extension;
        malformed.content_hash = native_course_content_hash(&malformed);
        CHECK(native_course_validate(&malformed, &result),
              "a complete v1.1 wall-box extension validates");

        box.min_x_q = box.max_x_q;
        malformed.content_hash = native_course_content_hash(&malformed);
        CHECK(!native_course_validate(&malformed, &result) &&
                  result.code == NATIVE_COURSE_INVALID_WALL,
              "inverted wall-box bounds are rejected at runtime");

        box.min_x_q = 96;
        extension.wall_collision_box_count = 0;
        malformed.content_hash = native_course_content_hash(&malformed);
        CHECK(!native_course_validate(&malformed, &result) &&
                  result.code == NATIVE_COURSE_INVALID_ARRAY,
              "the wall-box feature requires one box per wall at runtime");
    }
}

/* Four flat cells at word 0x4000 unless a test changes them. */
static void step_word_fixture(int32_t corners[16], NativeCoursePatch *patch,
                              NativeCoursePatchExtension *patch_extension,
                              NativeCourseExtension *extension,
                              NativeCourseAsset *asset)
{
    memset(corners, 0, sizeof(int32_t) * 16);
    *patch = (NativeCoursePatch){
        .id = 91, .columns = 2, .rows = 2, .cell_size_q = 64,
        .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
        .corner_height_count = 16, .cell_count = 4,
    };
    *patch_extension = (NativeCoursePatchExtension){
        .zero_sentinel_delta_q = -131072,
        .flags = NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL,
    };
    *extension = (NativeCourseExtension){
        .byte_size = sizeof(*extension),
        .cell_corner_deltas_q32 = corners,
        .cell_corner_delta_q32_count = 16,
        .patch_extensions = patch_extension,
        .patch_extension_count = 1,
    };
    *asset = (NativeCourseAsset){
        .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                             NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
                             NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS,
        .patches = patch, .patch_count = 1,
        .extension = extension,
    };
}

static void test_arcade_terrain_step_corner_words(void)
{
    enum {
        WORD_ZERO_Q = 393216,     /* 0x4000 + Q/8 = 0x10000 */
        SAME_WORD_Q = 524288,     /* 0x4000 + Q/8 = 0x14000 */
        SIGNED_LOW_Q = 163840,    /* 0x4000 + Q/8 = 0x9000, signed -0x7000 */
        TOP_WORD_Q = 131064,      /* 0x4000 + Q/8 = 0x7FFF */
    };
    int32_t corners[16];
    NativeCoursePatch patch;
    NativeCoursePatchExtension patch_extension;
    NativeCourseExtension extension;
    NativeCourseAsset asset;
    NativeCourseTerrainStepEval eval;
    NativeCourseTerrainStepEval sentinel_eval;

    puts("arcade terrain step corners are compared as signed words");
    /* Cells: (0,0)=0, (1,0)=1, (0,1)=2, (1,1)=3; corners P00,P10,P01,P11. */
    step_word_fixture(corners, &patch, &patch_extension, &extension, &asset);
    for (int corner = 4; corner < 8; ++corner) corners[corner] = SAME_WORD_Q;
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 4, 4, 4, 0x4000, &eval) &&
              eval.edge_flag[NATIVE_COURSE_STEP_EAST] == 0 &&
              eval.edge_height[NATIVE_COURSE_STEP_EAST] == 0 &&
              eval.lip_bits == 0 && eval.x_rule == 0,
          "a neighbour exactly +0x10000 raw up is the same word: no edge, no lip");

    step_word_fixture(corners, &patch, &patch_extension, &extension, &asset);
    for (int corner = 4; corner < 8; ++corner) corners[corner] = SIGNED_LOW_Q;
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 4, 4, 4, 0x4000, &eval) &&
              eval.edge_flag[NATIVE_COURSE_STEP_EAST] == 4 &&
              eval.lip_bits == 0 && eval.x_rule == 0,
          "a neighbour at word 0x9000 orders below word 0x4000");
    CHECK(native_course_terrain_step_eval(&asset, NULL, 11, 4, 12, 4,
                                          0x4000 - 8, &eval) &&
              eval.edge_flag[NATIVE_COURSE_STEP_WEST] == 2 &&
              eval.edge_height[NATIVE_COURSE_STEP_WEST] == 8 && eval.x_rule == 1,
          "and from that cell, word 0x4000 is the higher neighbour");

    step_word_fixture(corners, &patch, &patch_extension, &extension, &asset);
    for (int corner = 4; corner < 8; ++corner) corners[corner] = WORD_ZERO_Q;
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 4, 4, 4, 0x4000, &eval),
          "a corner whose low word is 0 evaluates");
    for (int corner = 4; corner < 8; ++corner) corners[corner] = -131072;
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 4, 4, 4, 0x4000,
                                          &sentinel_eval) &&
              memcmp(&eval, &sentinel_eval, sizeof(eval)) == 0,
          "and it reads exactly as the no-floor sentinel");

    /* The vertex shared by all four cells is (0,0) P11. */
    step_word_fixture(corners, &patch, &patch_extension, &extension, &asset);
    corners[12] = TOP_WORD_Q;
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 6, 6, 6, 0x4000, &eval) &&
              (eval.corner_bits & 0x02) != 0 &&
              eval.corner_height[1] == 0x7FFF - 0x4000,
          "control: a diagonal corner at word 0x7FFF is the highest");
    corners[12] = SAME_WORD_Q;
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 6, 6, 6, 0x4000, &eval) &&
              (eval.corner_bits & 0x22) == 0,
          "a diagonal corner +0x10000 raw up ties, so that vertex has no corner bit");
    corners[12] = SIGNED_LOW_Q;
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 6, 6, 6, 0x4000, &eval) &&
              (eval.corner_bits & 0x02) == 0,
          "a diagonal corner at word 0x9000 is not the highest");
    corners[9] = corners[6] = -128; /* (0,1) P10 and (1,0) P01 drop 16 raw. */
    CHECK(native_course_terrain_step_eval(&asset, NULL, 6, 6, 6, 6, 0x4000, &eval) &&
              (eval.corner_bits & 0x20) != 0 && (eval.corner_bits & 0x02) == 0 &&
              eval.corner_height[1] == 0,
          "so this cell's own corner is, over a signed-low diagonal");
}

/* Nine flat cells with their floor at word 0x4000; tests raise them in raw. */
enum { STEP_Z0 = 0x4000 };

typedef struct StepFixture {
    NativeCourseType types[2];
    NativeCoursePatch patch;
    int32_t corners[36];
    uint8_t render_masks[9];
    NativeCourseCell cells[9];
    NativeCoursePatchExtension patch_extension;
    NativeCourseExtension extension;
    NativeCourseAsset asset;
} StepFixture;

static void step_fixture_init(StepFixture *f)
{
    memset(f, 0, sizeof(*f));
    f->types[1] = (NativeCourseType){
        1, 0, 0, 0,
        NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION,
    };
    f->patch = (NativeCoursePatch){
        .id = 92, .columns = 3, .rows = 3, .cell_size_q = 64,
        .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
        .corner_height_count = 36, .cell_count = 9,
    };
    for (int i = 0; i < 9; ++i) {
        f->render_masks[i] = 3;
        f->cells[i] = (NativeCourseCell){
            .region_id = 1, .type_id = 1, .triangle_mask = 3,
        };
    }
    f->patch_extension = (NativeCoursePatchExtension){
        .zero_sentinel_delta_q = -131072,
        .flags = NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL,
    };
    f->extension = (NativeCourseExtension){
        .byte_size = sizeof(f->extension),
        .cell_corner_deltas_q32 = f->corners,
        .cell_corner_delta_q32_count = 36,
        .render_triangle_masks = f->render_masks,
        .render_triangle_mask_count = 9,
        .patch_extensions = &f->patch_extension,
        .patch_extension_count = 1,
    };
    f->asset = (NativeCourseAsset){
        .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                             NATIVE_COURSE_FEATURE_RENDER_MASKS |
                             NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
                             NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS,
        .types = f->types, .type_count = 2,
        .patches = &f->patch, .patch_count = 1,
        .cells = f->cells, .cell_count = 9,
        .extension = &f->extension,
    };
}

/* Corners in course order P00,P10,P01,P11. */
static void step_corner(StepFixture *f, int a, int b, int corner, int raw)
{
    f->corners[(b * 3 + a) * 4 + corner] = raw * 8;
}

static void step_cell(StepFixture *f, int a, int b, int p00, int p10, int p01,
                      int p11)
{
    step_corner(f, a, b, 0, p00);
    step_corner(f, a, b, 1, p10);
    step_corner(f, a, b, 2, p01);
    step_corner(f, a, b, 3, p11);
}

/* The middle cell (1,1): eighths within it, its arrival delta, Z over the floor. */
static NativeCourseTerrainStepEval step_at(const StepFixture *f, int fa, int fb,
                                           int d5, int d6, int z_raw)
{
    NativeCourseTerrainStepEval eval;
    memset(&eval, 0, sizeof(eval));
    native_course_terrain_step_eval(&f->asset, NULL, 8 + fa, 8 + fb,
                                    (1 + d5) * 8 + 4, (1 + d6) * 8 + 4,
                                    STEP_Z0 + z_raw, &eval);
    return eval;
}

static bool step_rules(const NativeCourseTerrainStepEval *eval, int x, int y)
{
    return eval->x_rule == x && eval->y_rule == y;
}

static void test_arcade_terrain_step_corner_rules(void)
{
    static const struct {
        const char *name;
        int a, b, corner;
        uint8_t bit;
        int index, fa, fb, x, y, no_d5, no_d6;
    } diagonal[4] = {
        {"north-west", 0, 2, 1, 0x01, 0, 3, 5, 1, -1, -1, 1},
        {"north-east", 2, 2, 0, 0x02, 1, 5, 5, -1, -1, 1, 1},
        {"south-east", 2, 0, 2, 0x04, 2, 5, 3, -1, 1, 1, -1},
        {"south-west", 0, 0, 3, 0x08, 3, 3, 3, 1, 1, -1, -1},
    };
    static const struct {
        const char *name;
        int corner;
        uint8_t bit;
        int index, x, y;
    } own[4] = {
        {"north-west", 2, 0x10, 0, -1, 1},
        {"north-east", 3, 0x20, 1, 1, 1},
        {"south-east", 1, 0x40, 2, 1, -1},
        {"south-west", 0, 0x80, 3, -1, -1},
    };
    StepFixture f;
    NativeCourseTerrainStepEval e;

    puts("arcade terrain step corner rules");
    for (int i = 0; i < 4; ++i) {
        const int x = diagonal[i].x;
        const int y = diagonal[i].y;
        const int fa = diagonal[i].fa;
        const int fb = diagonal[i].fb;
        step_fixture_init(&f);
        step_corner(&f, diagonal[i].a, diagonal[i].b, diagonal[i].corner, 8);
        e = step_at(&f, fa, fb, 0, 0, 0);
        CHECK(e.corner_bits == diagonal[i].bit &&
                  e.corner_height[diagonal[i].index] == 8 &&
                  step_rules(&e, x, y),
              "a %s diagonal corner stops both axes", diagonal[i].name);
        e = step_at(&f, fa, fb, 0, 0, 4);
        CHECK(step_rules(&e, x, y), "%s diagonal: h=4 stops", diagonal[i].name);
        e = step_at(&f, fa, fb, 0, 0, 5);
        CHECK(step_rules(&e, 0, 0), "%s diagonal: h=3 does not", diagonal[i].name);
        e = step_at(&f, 4, fb, 0, 0, 0);
        CHECK(step_rules(&e, 0, 0), "%s diagonal: eighth 4 in X is free", diagonal[i].name);
        e = step_at(&f, fa, 4, 0, 0, 0);
        CHECK(step_rules(&e, 0, 0), "%s diagonal: eighth 4 in Y is free", diagonal[i].name);
        e = step_at(&f, 7 - fa, fb, 0, 0, 0);
        CHECK(step_rules(&e, 0, 0), "%s diagonal: the far half in X is free", diagonal[i].name);
        e = step_at(&f, fa, 7 - fb, 0, 0, 0);
        CHECK(step_rules(&e, 0, 0), "%s diagonal: the far half in Y is free", diagonal[i].name);
        e = step_at(&f, fa, fb, diagonal[i].no_d5, 0, 0);
        CHECK(step_rules(&e, 0, 0), "%s diagonal: excluded arriving in X", diagonal[i].name);
        e = step_at(&f, fa, fb, 0, diagonal[i].no_d6, 0);
        CHECK(step_rules(&e, 0, 0), "%s diagonal: excluded arriving in Y", diagonal[i].name);
        e = step_at(&f, fa, fb, -diagonal[i].no_d5, 0, 0);
        CHECK(step_rules(&e, x, y), "%s diagonal: not excluded the other way in X",
              diagonal[i].name);
        e = step_at(&f, fa, fb, 0, -diagonal[i].no_d6, 0);
        CHECK(step_rules(&e, x, y), "%s diagonal: not excluded the other way in Y",
              diagonal[i].name);
    }
    for (int i = 0; i < 4; ++i) {
        bool diagonal_entry = true;
        step_fixture_init(&f);
        step_corner(&f, 1, 1, own[i].corner, 8);
        for (int d5 = -1; d5 <= 1; d5 += 2) {
            for (int d6 = -1; d6 <= 1; d6 += 2) {
                e = step_at(&f, 4, 4, d5, d6, 0);
                diagonal_entry = diagonal_entry && e.corner_bits == own[i].bit &&
                                 e.corner_height[own[i].index] == 8 &&
                                 step_rules(&e, own[i].x, own[i].y);
            }
        }
        CHECK(diagonal_entry, "this cell's %s corner stops a diagonal entry", own[i].name);
        e = step_at(&f, 4, 4, 0, 1, 0);
        CHECK(e.x_rule == 0, "own %s corner: no X stop without an X entry", own[i].name);
        e = step_at(&f, 4, 4, 0, -1, 0);
        CHECK(e.x_rule == 0, "own %s corner: nor from the other Y side", own[i].name);
        e = step_at(&f, 4, 4, 1, 0, 0);
        CHECK(e.y_rule == 0, "own %s corner: no Y stop without a Y entry", own[i].name);
        e = step_at(&f, 4, 4, -1, 0, 0);
        CHECK(e.y_rule == 0, "own %s corner: nor from the other X side", own[i].name);
        e = step_at(&f, 4, 4, 1, 1, 4);
        CHECK(step_rules(&e, own[i].x, own[i].y), "own %s corner: h=4 stops", own[i].name);
        e = step_at(&f, 4, 4, 1, 1, 5);
        CHECK(step_rules(&e, 0, 0), "own %s corner: h=3 does not", own[i].name);
    }

    /* Later rules override earlier ones, in the ROM's order. */
    step_fixture_init(&f);
    step_corner(&f, 1, 1, 1, 8);
    step_corner(&f, 2, 2, 0, 8);
    e = step_at(&f, 5, 5, -1, -1, 0);
    CHECK(e.corner_bits == (0x40 | 0x02) && step_rules(&e, -1, -1),
          "the north-east rule overrides the one before it");
    step_fixture_init(&f);
    step_corner(&f, 1, 1, 0, 8);
    step_corner(&f, 2, 0, 2, 8);
    e = step_at(&f, 5, 3, -1, 1, 0);
    CHECK(e.corner_bits == (0x80 | 0x04) && step_rules(&e, -1, 1),
          "the south-east rule overrides the one before it");
    step_fixture_init(&f);
    step_corner(&f, 1, 1, 2, 8);
    step_corner(&f, 0, 0, 3, 8);
    e = step_at(&f, 3, 3, 1, 1, 0);
    CHECK(e.corner_bits == (0x10 | 0x08) && step_rules(&e, 1, 1),
          "the south-west rule overrides the one before it");
    step_fixture_init(&f);
    step_corner(&f, 1, 1, 0, 8);
    step_corner(&f, 0, 1, 3, 16);
    e = step_at(&f, 2, 6, 1, 1, 0);
    CHECK(e.edge_flag[NATIVE_COURSE_STEP_WEST] == 1 &&
              e.edge_height[NATIVE_COURSE_STEP_WEST] == 12 &&
              step_rules(&e, -1, -1),
          "a corner rule overrides the cardinal rule before it");
}

static void test_arcade_terrain_step_lip_rules(void)
{
    static const struct {
        const char *name;
        int a, b, side;
        uint8_t bit;
        int inside_fa, inside_fb, outside_fa, outside_fb;
        int table_a[4], table_b[4], table_entry[4];
        int table_count;
    } sides[4] = {
        {"West", 0, 1, NATIVE_COURSE_STEP_WEST, 1, 1, 2, 4, 2,
         {0, 1, 2, 3}, {2, 2, 2, 2}, {0, 0, 1, 2}, 4},
        {"North", 1, 2, NATIVE_COURSE_STEP_NORTH, 2, 2, 6, 2, 4,
         {2, 2, 2, 0}, {7, 6, 5, 0}, {0, 0, 1, 0}, 3},
        {"East", 2, 1, NATIVE_COURSE_STEP_EAST, 4, 6, 2, 4, 2,
         {7, 6, 5, 0}, {2, 2, 2, 0}, {0, 0, 1, 0}, 3},
        {"South", 1, 0, NATIVE_COURSE_STEP_SOUTH, 8, 2, 1, 2, 4,
         {2, 2, 2, 2}, {0, 1, 2, 3}, {0, 0, 1, 2}, 4},
    };
    StepFixture f;
    NativeCourseTerrainStepEval e;

    puts("arcade terrain step lip rules");
    for (int i = 0; i < 4; ++i) {
        const int fa = sides[i].inside_fa;
        const int fb = sides[i].inside_fb;
        step_fixture_init(&f);
        step_cell(&f, sides[i].a, sides[i].b, 16, 16, 16, 16);
        e = step_at(&f, fa, fb, 0, 0, 17);
        CHECK(e.lip_bits == 0, "%s lip: not at h=-1", sides[i].name);
        e = step_at(&f, fa, fb, 0, 0, 16);
        CHECK(e.lip_bits == sides[i].bit && e.lip_z_word == STEP_Z0 + 16,
              "%s lip: h=0 holds at the edge", sides[i].name);
        e = step_at(&f, fa, fb, 0, 0, 13);
        CHECK(e.lip_bits == sides[i].bit && e.lip_z_word == STEP_Z0 + 16,
              "%s lip: h=3 holds at the edge", sides[i].name);
        e = step_at(&f, fa, fb, 0, 0, 12);
        CHECK(e.lip_bits == 0, "%s lip: not at h=4", sides[i].name);
        e = step_at(&f, sides[i].outside_fa, sides[i].outside_fb, 0, 0, 13);
        CHECK(e.lip_bits == 0, "%s lip: not at eighth 4", sides[i].name);
        for (int t = 0; t < sides[i].table_count; ++t) {
            e = step_at(&f, sides[i].table_a[t], sides[i].table_b[t], 0, 0, 13);
            CHECK(e.lip_z_word == STEP_Z0 + 16 - sides[i].table_entry[t],
                  "%s lip: %d eighths in holds %d below the edge", sides[i].name, t,
                  sides[i].table_entry[t]);
        }
        step_fixture_init(&f);
        step_cell(&f, sides[i].a, sides[i].b, -16, -16, -16, -16);
        e = step_at(&f, fa, fb, 0, 0, -2);
        CHECK(e.edge_flag[sides[i].side] == 4 &&
                  e.edge_height[sides[i].side] == 2 && e.lip_bits == 0,
              "%s lip: not when this cell is the higher one", sides[i].name);
        /* The same over a sloped neighbour, which is flag 3: one shared corner moves. */
        step_corner(&f, sides[i].a, sides[i].b,
                    sides[i].side == NATIVE_COURSE_STEP_WEST    ? 1
                    : sides[i].side == NATIVE_COURSE_STEP_SOUTH ? 2
                                                                : 0,
                    -8);
        e = step_at(&f, fa, fb, 0, 0, -2);
        CHECK(e.edge_flag[sides[i].side] == 3 && e.lip_bits == 0,
              "%s lip: nor over a sloped lower neighbour", sides[i].name);
    }

    /* Two bits: the lowest table entry sets the hold, and the first side wins a tie. */
    step_fixture_init(&f);
    step_cell(&f, 0, 1, 3, 3, 3, 3);
    step_cell(&f, 1, 0, 2, 2, 2, 2);
    e = step_at(&f, 3, 1, 0, 0, 0);
    CHECK(e.lip_bits == (1 | 8) && e.lip_z_word == STEP_Z0 + 2,
          "the South lip's lower table entry sets the hold over the West's");
    step_fixture_init(&f);
    step_cell(&f, 0, 1, 2, 2, 2, 2);
    step_cell(&f, 1, 0, 3, 3, 3, 3);
    e = step_at(&f, 0, 3, 0, 0, 0);
    CHECK(e.lip_bits == (1 | 8) && e.lip_z_word == STEP_Z0 + 2,
          "the West lip's lower table entry sets the hold over the South's");
    step_fixture_init(&f);
    step_cell(&f, 0, 1, 1, 1, 1, 1);
    step_cell(&f, 1, 0, 3, 3, 3, 3);
    e = step_at(&f, 0, 0, 0, 0, 0);
    CHECK(e.lip_bits == (1 | 8) && e.lip_z_word == STEP_Z0 + 1,
          "West wins a table tie with South");
    step_fixture_init(&f);
    step_cell(&f, 1, 2, 1, 1, 1, 1);
    step_cell(&f, 2, 1, 3, 3, 3, 3);
    e = step_at(&f, 7, 7, 0, 0, 0);
    CHECK(e.lip_bits == (2 | 4) && e.lip_z_word == STEP_Z0 + 1,
          "North wins a table tie with East");
}

static NativeCourseCornerOverlayResult step_overlay_everywhere(
    const void *context, uint32_t patch_id, uint32_t cell_index, uint8_t corner,
    int32_t *delta_q)
{
    (void)context;
    (void)patch_id;
    (void)cell_index;
    (void)corner;
    *delta_q = 0;
    return NATIVE_COURSE_CORNER_VALUE;
}

typedef struct StepPlacementOverlay {
    const NativeCourseAsset *asset;
    uint64_t identity;
    uint64_t generation;
    NativeCourseCornerOverlayResult result;
    int32_t delta_q;
} StepPlacementOverlay;

static NativeCourseCornerOverlayResult step_placement_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner, int32_t *delta_q)
{
    const StepPlacementOverlay *placement = context;
    (void)patch_id;
    (void)cell_index;
    (void)corner;
    if (placement == NULL || delta_q == NULL) {
        return NATIVE_COURSE_CORNER_UNBOUND;
    }
    *delta_q = placement->delta_q;
    return placement->result;
}

static bool step_placement_validate(
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseAsset *asset)
{
    const StepPlacementOverlay *placement;
    if (overlay == NULL || overlay->context == NULL ||
        overlay->lookup != step_placement_lookup) {
        return false;
    }
    placement = overlay->context;
    return placement->asset == asset &&
           placement->identity == overlay->identity &&
           placement->generation == overlay->generation;
}

static void test_arcade_floor_z(void)
{
    StepFixture f;
    NativeCourseArcadeSupportEvidence evidence;
    NativeCourseAsset other_asset;
    NativeCoursePatch malformed_patch;
    StepPlacementOverlay placement;
    NativeCourseCornerOverlay overlay;
    int32_t floor_z;
    bool parity = true;

    puts("exact arcade placement floor");
    step_fixture_init(&f);
    f.asset.magic = NATIVE_COURSE_MAGIC;
    f.asset.version_major = NATIVE_COURSE_VERSION_MAJOR;
    f.asset.version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED;
    f.asset.q_shift = NATIVE_COURSE_Q_SHIFT;
    f.asset.course_id = NATIVE_COURSE_ID_PRACTICE;
    for (int b = 0; b < 3; ++b) {
        for (int a = 0; a < 3; ++a) {
            int base = b * 12 + a * 5;
            step_cell(&f, a, b, base, base + 3, base + 7, base + 11);
        }
    }
    step_cell(&f, 1, 1, 0, 8, 16, 32);
    f.asset.content_hash = native_course_content_hash(&f.asset);

    CHECK(native_course_arcade_floor_z(&f.asset, NULL, 11, 11, &floor_z) &&
              floor_z == INT32_C(0x400c0000),
          "the diagonal itself uses the shared P00/P11 edge");
    CHECK(native_course_arcade_floor_z(&f.asset, NULL, 11, 12, &floor_z) &&
              floor_z == INT32_C(0x400e0000),
          "fb greater than fa selects the P00/P11/P01 triangle");
    CHECK(native_course_arcade_floor_z(&f.asset, NULL, 12, 11, &floor_z) &&
              floor_z == INT32_C(0x400d0000),
          "fa greater than fb selects the P00/P10/P11 triangle");

    for (int y = 0; y < 24 && parity; ++y) {
        for (int x = 0; x < 24; ++x) {
            int32_t exact_floor;
            if (!native_course_arcade_floor_z(
                    &f.asset, NULL, (int16_t)x, (int16_t)y, &exact_floor) ||
                !native_course_arcade_support_evidence(
                    &f.asset, NULL, x, y, x, y, STEP_Z0, &evidence) ||
                exact_floor != evidence.floor_z) {
                parity = false;
                break;
            }
        }
    }
    CHECK(parity,
          "all 576 position eighths match the exact support floor");

    floor_z = INT32_C(0x12345678);
    CHECK(!native_course_arcade_floor_z(&f.asset, NULL, -1, 4, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "negative position words fail without touching output");
    CHECK(!native_course_arcade_floor_z(&f.asset, NULL, 24, 4, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "the first word past the patch fails closed");
    CHECK(!native_course_arcade_floor_z(
              &f.asset, NULL, INT16_MIN, INT16_MAX, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "extreme signed position words fail closed");
    CHECK(!native_course_arcade_floor_z(NULL, NULL, 4, 4, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "a missing asset fails without touching output");
    malformed_patch = f.patch;
    malformed_patch.origin_x_q = 1;
    other_asset = f.asset;
    other_asset.patches = &malformed_patch;
    CHECK(!native_course_arcade_floor_z(
              &other_asset, NULL, 4, 4, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "a patch outside the exact arcade contract fails closed");

    placement = (StepPlacementOverlay){
        .asset = &f.asset,
        .identity = UINT64_C(0x91),
        .generation = UINT64_C(7),
        .result = NATIVE_COURSE_CORNER_VALUE,
        .delta_q = 64,
    };
    overlay = (NativeCourseCornerOverlay){
        .context = &placement,
        .lookup = step_placement_lookup,
        .identity = placement.identity,
        .generation = placement.generation,
        .validate_current = step_placement_validate,
    };
    CHECK(native_course_arcade_floor_z(&f.asset, &overlay, 12, 12, &floor_z) &&
              floor_z == INT32_C(0x40080000),
          "a validated current overlay supplies all effective corners");
    placement.result = NATIVE_COURSE_CORNER_UNRESOLVED;
    floor_z = INT32_C(0x12345678);
    CHECK(!native_course_arcade_floor_z(
              &f.asset, &overlay, 12, 12, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "an unresolved dynamic corner fails without touching output");
    placement.result = NATIVE_COURSE_CORNER_VALUE;
    overlay.identity++;
    CHECK(!native_course_arcade_floor_z(
              &f.asset, &overlay, 12, 12, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "a mismatched overlay identity fails closed");
    overlay.identity = placement.identity;
    overlay.generation++;
    CHECK(!native_course_arcade_floor_z(
              &f.asset, &overlay, 12, 12, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "a stale overlay generation fails closed");
    overlay.generation = placement.generation;
    other_asset = f.asset;
    CHECK(!native_course_arcade_floor_z(
              &other_asset, &overlay, 12, 12, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "a current overlay borrowed by another asset fails closed");
    overlay.context = NULL;
    CHECK(!native_course_arcade_floor_z(
              &f.asset, &overlay, 12, 12, &floor_z) &&
              floor_z == INT32_C(0x12345678),
          "a mismatched overlay context fails closed");
}

static void test_arcade_terrain_step_off_grid(void)
{
    StepFixture f;
    NativeCourseTerrainStepEval e;

    puts("arcade terrain step grid limits");
    step_fixture_init(&f);
    /* (0,2) is what an unchecked cell index past the right column would read. */
    step_cell(&f, 0, 2, 8, 8, 8, 8);
    CHECK(native_course_terrain_step_eval(&f.asset, NULL, 3 * 8 + 4, 8 + 4,
                                          3 * 8 + 4, 8 + 4, 0, &e) &&
              e.edge_flag[NATIVE_COURSE_STEP_WEST] == 2 &&
              e.edge_flag[NATIVE_COURSE_STEP_NORTH] == 0 &&
              e.edge_flag[NATIVE_COURSE_STEP_SOUTH] == 0 &&
              e.edge_flag[NATIVE_COURSE_STEP_EAST] == 0,
          "past the right column there is no floor and no wrapped row");
    step_fixture_init(&f);
    /* (2,0) is what an unchecked negative column in row 1 would read. */
    step_cell(&f, 2, 0, 8, 8, 8, 8);
    CHECK(native_course_terrain_step_eval(&f.asset, NULL, -4, 8 + 4, -4, 8 + 4,
                                          0, &e) &&
              e.edge_flag[NATIVE_COURSE_STEP_EAST] == 2 &&
              e.edge_flag[NATIVE_COURSE_STEP_NORTH] == 0 &&
              e.edge_flag[NATIVE_COURSE_STEP_SOUTH] == 0 &&
              e.edge_flag[NATIVE_COURSE_STEP_WEST] == 0,
          "before the left column there is no floor either");
    step_fixture_init(&f);
    CHECK(native_course_terrain_step_eval(&f.asset, NULL, 8 + 4, -4, 8 + 4, -4,
                                          0, &e) &&
              e.edge_flag[NATIVE_COURSE_STEP_NORTH] == 2 &&
              e.edge_flag[NATIVE_COURSE_STEP_SOUTH] == 0,
          "below the first row");
    CHECK(native_course_terrain_step_eval(&f.asset, NULL, 8 + 4, 3 * 8 + 4, 8 + 4,
                                          3 * 8 + 4, 0, &e) &&
              e.edge_flag[NATIVE_COURSE_STEP_SOUTH] == 2 &&
              e.edge_flag[NATIVE_COURSE_STEP_NORTH] == 0,
          "past the last row");
    {
        /* An overlay answers for any index, so only the grid check keeps it off. */
        NativeCourseCornerOverlay overlay = {
            NULL, step_overlay_everywhere, 1, 1, NULL,
        };
        CHECK(native_course_terrain_step_eval(&f.asset, &overlay, 8 + 4, -4, 8 + 4,
                                              -4, 0, &e) &&
                  e.edge_flag[NATIVE_COURSE_STEP_NORTH] == 2,
              "below the first row an overlay is not consulted");
        CHECK(native_course_terrain_step_eval(&f.asset, &overlay, -4, 8 + 4, -4,
                                              8 + 4, 0, &e) &&
                  e.edge_flag[NATIVE_COURSE_STEP_EAST] == 2,
              "nor before the left column");
    }
}

/* World position at the middle of an eighth in the middle cell. */
static float step_world(double eighths)
{
    return (float)((8.0 + eighths) / 32.0);
}

static bool step_barrier_stops(const StepFixture *f, double fa, double fb,
                               float vx, float vy, double contact_raw,
                               double slope, bool *restored)
{
    const float radius = 0.155f;
    float x = step_world(fa);
    float y = step_world(fb);
    NativeCourseVec3 position = {
        x, y, (float)(contact_raw / 32.0 + radius * slope),
    };
    NativeCourseVec3 velocity = {vx, vy, 0.0f};
    bool hit = native_course_resolve_sphere_barriers(&f->asset, &position,
                                                     &velocity, radius);
    if (restored != NULL) {
        *restored = hit &&
                    position.x == (velocity.x != vx ? x - vx / 120.0f : x) &&
                    position.y == (velocity.y != vy ? y - vy / 120.0f : y) &&
                    (velocity.x == vx || velocity.x == -vx) &&
                    (velocity.y == vy || velocity.y == -vy);
    }
    return hit;
}

static void test_arcade_terrain_step_response(void)
{
    static const struct {
        const char *name;
        int a, b;
        double fa, fb;
        float into_x, into_y;
    } sides[4] = {
        {"West", 0, 1, 1.5, 2.5, -1.0f, 0.0f},
        {"North", 1, 2, 2.5, 6.5, 0.0f, 1.0f},
        {"East", 2, 1, 6.5, 2.5, 1.0f, 0.0f},
        {"South", 1, 0, 2.5, 1.5, 0.0f, -1.0f},
    };
    StepFixture f;
    bool restored;

    puts("arcade terrain step response");
    for (int i = 0; i < 4; ++i) {
        const float into_x = sides[i].into_x;
        const float into_y = sides[i].into_y;
        const float tangent_x = into_y != 0.0f ? 0.25f : 0.0f;
        const float tangent_y = into_x != 0.0f ? 0.25f : 0.0f;
        step_fixture_init(&f);
        step_cell(&f, sides[i].a, sides[i].b, 16, 16, 16, 16);
        CHECK(step_barrier_stops(&f, sides[i].fa, sides[i].fb, into_x + tangent_x,
                                 into_y + tangent_y, 0.0, 1.0, &restored) &&
                  restored,
              "%s step: moving in restores that axis and reverses only it", sides[i].name);
        CHECK(!step_barrier_stops(&f, sides[i].fa, sides[i].fb, -into_x + tangent_x,
                                  -into_y + tangent_y, 0.0, 1.0, NULL),
              "%s step: moving away is free", sides[i].name);
        CHECK(!step_barrier_stops(&f, sides[i].fa, sides[i].fb, tangent_x, tangent_y,
                                  0.0, 1.0, NULL),
              "%s step: moving along it is free", sides[i].name);
    }

    /* How the native Z becomes a word: snapped to the floor when close to it. */
    step_fixture_init(&f);
    step_cell(&f, 0, 1, 3, 3, 3, 3);
    CHECK(!step_barrier_stops(&f, 1.5, 2.5, -0.1f, 0.0f, -0.95, 1.0, NULL),
          "just within a raw below the floor snaps up, so h=3 misses");
    CHECK(step_barrier_stops(&f, 1.5, 2.5, -0.1f, 0.0f, -1.05, 1.0, NULL),
          "just beyond it does not snap, so h=5 stops");
    step_fixture_init(&f);
    step_cell(&f, 0, 1, 4, 4, 4, 4);
    CHECK(step_barrier_stops(&f, 1.5, 2.5, -0.1f, 0.0f, 0.95, 1.0, NULL),
          "just within a raw above the floor keeps the floor word, so h=4 stops");
    CHECK(!step_barrier_stops(&f, 1.5, 2.5, -0.1f, 0.0f, 1.05, 1.0, NULL),
          "just beyond it reads its own word, so h=3 misses");

    /*
     * A saddle cell, so the triangle matters: at (1,5) the floor is +8 raw on the
     * triangle fb>=fa, and -8 on the other. The contact sits lower by the radius
     * over the slope: sqrt(1+(16^2+16^2)/64) = 3.
     */
    step_fixture_init(&f);
    step_cell(&f, 1, 1, 0, 16, 16, 0);
    step_cell(&f, 0, 1, 12, 12, 12, 12);
    CHECK(step_barrier_stops(&f, 1.5, 5.5, -0.1f, 0.0f, 7.5, 3.0, NULL),
          "a saddle's floor word comes from the right triangle and slope: h=4 stops");
    step_cell(&f, 0, 1, 11, 11, 11, 11);
    CHECK(!step_barrier_stops(&f, 1.5, 5.5, -0.1f, 0.0f, 7.5, 3.0, NULL),
          "and h=3 misses");

    /* The word snapped to is the earlier position's, the arcade's Z lag. */
    step_fixture_init(&f);
    step_cell(&f, 1, 1, 0, 16, 0, 16);
    step_cell(&f, 0, 1, 9, 9, 9, 9);
    CHECK(!step_barrier_stops(&f, 2.95, 2.5, -0.375f, 0.0f, 5.2, sqrt(5.0), NULL),
          "Z snaps to the floor at the previous eighth: h=3 misses");
    step_cell(&f, 0, 1, 10, 10, 10, 10);
    CHECK(step_barrier_stops(&f, 2.95, 2.5, -0.375f, 0.0f, 5.2, sqrt(5.0), NULL),
          "and h=4 stops");

    /* Slopes of -0x8000 on both axes make a slope square of 2^31 in an int. */
    step_fixture_init(&f);
    f.corners[(4) * 4 + 0] = 0;
    f.corners[(4) * 4 + 1] = 0;
    f.corners[(4) * 4 + 2] = 0x8000 * 8;
    f.corners[(4) * 4 + 3] = 0x10000 * 8;
    CHECK(step_barrier_stops(&f, 2.5, 5.5, 0.0f, 0.25f, -28672.0 + 0.5,
                             sqrt(1.0 + 2147483648.0 / 64.0), NULL),
          "both slopes at -0x8000 still snap to the floor word, and the rule fires");
}

static void test_arcade_terrain_step_support(void)
{
    static const struct {
        int top, fa;
        double probe, expect;
        const char *name;
    } cases[] = {
        {2, 1, 0.0, 2.0, "a 2-raw edge lifts the floor to it"},
        {3, 1, -1.2, 3.0, "a probe 1.2 raw under the floor still snaps, h=3 lifts"},
        {3, 1, -1.3, 0.0, "1.3 raw under does not snap, h=5 does not lift"},
        {4, 1, 1.2, 0.0, "1.2 raw over still snaps, h=4 does not lift"},
        {4, 1, 1.3, 4.0, "1.3 raw over reads its own word, h=3 lifts"},
        {1, 3, 0.0, 0.0, "a hold below the floor does not lower it"},
    };
    StepFixture f;

    puts("arcade terrain step support lift");
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        NativeCourseSupportQuery query = {
            .x = step_world(cases[i].fa + 0.5), .y = step_world(2.5),
            .probe_z = cases[i].probe / 32.0,
            .max_above = 0.5, .max_below = 2.0, .preferred_skin = 0.5,
            .preferred = native_course_invalid_face_ref(),
        };
        NativeCourseTopSample top;
        step_fixture_init(&f);
        step_cell(&f, 0, 1, cases[i].top, cases[i].top, cases[i].top, cases[i].top);
        CHECK(native_course_find_support(&f.asset, &query, &top) &&
                  near(top.height * 32.0, cases[i].expect, 0.000001),
              "%s (%.3f)", cases[i].name, top.height * 32.0);
    }
}

static void test_arcade_terrain_step_contract(void)
{
    NativeCourseType types[2] = {
        {0, 0, 0, 0, 0},
        {1, 0, 0, 0,
         NATIVE_COURSE_TYPE_RENDER_TOP |
         NATIVE_COURSE_TYPE_TOP_COLLISION},
    };
    NativeCoursePatch patch = {
        .id = 90, .columns = 2, .rows = 1, .cell_size_q = 64,
        .flags = NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
        .corner_height_count = 8, .cell_count = 2,
    };
    /* Cell 1 stands ten raw heights above cell 0. */
    int32_t corners[8] = {0, 0, 0, 0, 80, 80, 80, 80};
    uint8_t render_masks[2] = {3, 3};
    NativeCourseCell cells[2] = {
        {.region_id = 1, .type_id = 1, .triangle_mask = 3},
        {.region_id = 1, .type_id = 1, .triangle_mask = 3},
    };
    NativeCoursePatchExtension patch_extension = {
        .zero_sentinel_delta_q = -131072,
        .flags = NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL,
    };
    NativeCourseExtension extension = {
        .byte_size = sizeof(extension),
        .cell_corner_deltas_q32 = corners,
        .cell_corner_delta_q32_count = 8,
        .render_triangle_masks = render_masks,
        .render_triangle_mask_count = 2,
        .patch_extensions = &patch_extension,
        .patch_extension_count = 1,
    };
    NativeCourseAsset asset = {
        .required_features = NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                             NATIVE_COURSE_FEATURE_RENDER_MASKS |
                             NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
                             NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS,
        .types = types, .type_count = 2,
        .patches = &patch, .patch_count = 1,
        .cells = cells, .cell_count = 2,
        .extension = &extension,
    };
    NativeCourseAsset malformed = native_course_fixture;
    NativeCourseExtension empty = {.byte_size = sizeof(empty)};
    NativeCourseValidationResult result;
    NativeCourseTerrainStepEval eval;

    puts("arcade terrain step rule");
    malformed.required_features |= NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS;
    malformed.content_hash = native_course_content_hash(&malformed);
    CHECK(!native_course_validate(&malformed, &result) &&
              result.code == NATIVE_COURSE_INVALID_FEATURES,
          "the terrain step feature requires v1.1");
    malformed.version_minor = NATIVE_COURSE_VERSION_MINOR_EXTENDED;
    malformed.extension = &empty;
    malformed.content_hash = native_course_content_hash(&malformed);
    CHECK(!native_course_validate(&malformed, &result) &&
              result.code == NATIVE_COURSE_INVALID_FEATURES,
          "the terrain step feature requires its one-patch corner contract");
    CHECK(!native_course_terrain_step_eval(&native_course_fixture, NULL, 0, 0,
                                           0, 0, 0x4000, &eval),
          "the rule does not evaluate a course outside its contract");

    CHECK(native_course_terrain_step_eval(&asset, NULL, 5, 4, 4, 4, 0x4000,
                                          &eval) &&
              eval.edge_flag[NATIVE_COURSE_STEP_EAST] == 2 &&
              eval.edge_height[NATIVE_COURSE_STEP_EAST] == 10 &&
              eval.x_rule == -1 && eval.y_rule == 0,
          "any course's corners give the East rule past the low cell's midpoint");
    CHECK(native_course_terrain_step_eval(&asset, NULL, 4, 4, 3, 4, 0x4000,
                                          &eval) &&
              eval.x_rule == 0,
          "the midpoint itself is free");
    {
        NativeCourseVec3 position = {5.5f / 32.0f, 4.5f / 32.0f, 0.155f};
        NativeCourseVec3 velocity = {1.0f, 0.25f, -0.5f};
        float restored = position.x - 1.0f / 120.0f;
        CHECK(native_course_resolve_sphere_barriers(&asset, &position, &velocity,
                                                    0.155f) &&
                  position.x == restored && velocity.x == -1.0f &&
                  position.y == 4.5f / 32.0f && velocity.y == 0.25f &&
                  position.z == 0.155f && velocity.z == -0.5f,
              "the barrier restores the stopped axis and reverses only that speed");
    }
    {
        NativeCourseVec3 position = {5.5f / 32.0f, 4.5f / 32.0f, 0.155f};
        NativeCourseVec3 velocity = {-1.0f, 0.25f, 0.0f};
        CHECK(!native_course_resolve_sphere_barriers(&asset, &position, &velocity,
                                                     0.155f) &&
                  velocity.x == -1.0f,
              "a marble moving away from the edge is free");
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
    test_direct_support_lookup();
    test_explicit_wall_collision();
    test_wall_broadphase_equivalence();
    test_course_barrier_collision();
    test_terrain_riser_collision();
    test_arcade_terrain_step_contract();
    test_arcade_terrain_step_corner_words();
    test_arcade_terrain_step_corner_rules();
    test_arcade_terrain_step_lip_rules();
    test_arcade_floor_z();
    test_arcade_terrain_step_off_grid();
    test_arcade_terrain_step_response();
    test_arcade_terrain_step_support();
    test_raw_zero_terrain_side();
    test_malformed_data();
    if (failures != 0) {
        printf("native course tests failed: %u\n", failures);
        return 1;
    }
    puts("native course tests passed");
    return 0;
}
