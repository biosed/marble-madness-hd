#include "levels_arcade_preview.h"
#include "native_arcade_dispatch_tables.h"

#include "native_arcade_actors.h"
#include "native_arcade_runtime.h"
#include "native_course_arcade_dynamic_sidecars.h"

#include <assert.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static float course_q(const NativeCourseAsset *course, int32_t value)
{
    return ldexpf((float)value, -(int)course->q_shift);
}

static void wall_normal(const NativeCourseAsset *course,
                        const NativeCourseWall *wall, float *normal_x,
                        float *normal_y)
{
    float dx = course_q(course, wall->x1_q - wall->x0_q);
    float dy = course_q(course, wall->y1_q - wall->y0_q);
    float length = hypotf(dx, dy);
    *normal_x = dy / length;
    *normal_y = -dx / length;
    if (wall->winding != 0) {
        *normal_x = -*normal_x;
        *normal_y = -*normal_y;
    }
}

static void verify_practice_bar_collisions(void)
{
    const NativeLevel *level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    const NativeCourseAsset *course = level->course;
    const float radius = level->marble_radius;
    size_t index;

    assert(course->wall_count == 10);
    for (index = 0; index < course->wall_count; ++index) {
        const NativeCourseWall *wall = &course->walls[index];
        float normal_x;
        float normal_y;
        float midpoint_x = course_q(course, wall->x0_q + wall->x1_q) * 0.5f;
        float midpoint_y = course_q(course, wall->y0_q + wall->y1_q) * 0.5f;
        float midpoint_z = course_q(course, wall->bottom0_q + wall->top0_q) * 0.5f;
        NativeCourseVec3 front_position;
        NativeCourseVec3 front_velocity;
        wall_normal(course, wall, &normal_x, &normal_y);
        if ((wall->flags & NATIVE_COURSE_WALL_TWO_SIDED) == 0) {
            assert(normal_x < -0.99f || normal_y < -0.99f);
        }
        front_position = (NativeCourseVec3){
            midpoint_x + normal_x * radius * 0.5f,
            midpoint_y + normal_y * radius * 0.5f,
            midpoint_z,
        };
        front_velocity = (NativeCourseVec3){-normal_x, -normal_y, 0.0f};
        assert(native_course_resolve_sphere_walls(
            course, &front_position, &front_velocity, radius));
        assert(front_velocity.x * normal_x + front_velocity.y * normal_y >=
               -0.00001f);
    }

    {
        const NativeCourseWall *horizontal = &course->walls[2];
        const NativeCourseWall *vertical = &course->walls[3];
        NativeCourseVec3 horizontal_position = {
            course_q(course, horizontal->x0_q + horizontal->x1_q) * 0.5f,
            course_q(course, horizontal->y0_q) + radius * 0.5f,
            course_q(course, horizontal->bottom0_q + horizontal->top0_q) *
                0.5f,
        };
        NativeCourseVec3 vertical_position = {
            course_q(course, vertical->x0_q) + radius * 0.5f,
            course_q(course, vertical->y0_q + vertical->y1_q) * 0.5f,
            course_q(course, vertical->bottom0_q + vertical->top0_q) * 0.5f,
        };
        NativeCourseVec3 horizontal_velocity = {0.0f, -1.0f, 0.0f};
        NativeCourseVec3 vertical_velocity = {-1.0f, 0.0f, 0.0f};
        assert(native_course_resolve_sphere_walls(
            course, &horizontal_position, &horizontal_velocity, radius));
        assert(native_course_resolve_sphere_walls(
            course, &vertical_position, &vertical_velocity, radius));
        assert(fabsf(horizontal_position.y - (4.125f + radius)) < 0.00001f);
        assert(fabsf(vertical_position.x - (4.125f + radius)) < 0.00001f);
    }
}

static void verify_practice_arcade_bar_boxes(void)
{
    const NativeLevel *level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    const NativeCourseAsset *course = level->course;
    const NativeCourseWallCollisionBox *boxes;
    static const int32_t expected[10][4] = {
        {1536, 768, 1632, 1088}, {768, 1536, 1088, 1632},
        {1536, 992, 1856, 1088}, {992, 1536, 1088, 1856},
        {1536, 1536, 1856, 1632}, {1536, 1536, 1632, 1856},
        {1920, 1536, 2240, 1632}, {1536, 1920, 1632, 2240},
        {3328, 2336, 3440, 3104}, {2320, 3264, 3168, 3376},
    };

    assert((course->required_features &
            NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES) != 0);
    assert(course->extension != NULL);
    assert(course->extension->wall_collision_box_count == course->wall_count);
    boxes = course->extension->wall_collision_boxes;
    for (size_t index = 0; index < course->wall_count; ++index) {
        const NativeCourseWall *wall = &course->walls[index];
        const NativeCourseWallCollisionBox *box = &boxes[index];
        bool primary_x = wall->x0_q == wall->x1_q;
        float min_primary = course_q(
            course, primary_x ? box->min_x_q : box->min_y_q);
        float max_primary = course_q(
            course, primary_x ? box->max_x_q : box->max_y_q);
        float tangent = course_q(
            course,
            primary_x ? (box->min_y_q + box->max_y_q) / 2
                      : (box->min_x_q + box->max_x_q) / 2);
        assert(box->min_x_q == expected[index][0]);
        assert(box->min_y_q == expected[index][1]);
        assert(box->max_x_q == expected[index][2]);
        assert(box->max_y_q == expected[index][3]);
        for (int side = 0; side < 2; ++side) {
            float previous_primary = side == 0 ? min_primary - 0.02f
                                               : max_primary + 0.02f;
            float attempted_primary = side == 0 ? min_primary + 0.04f
                                                : max_primary - 0.01f;
            float primary_velocity = side == 0 ? 1.0f : -1.0f;
            NativeCourseVec3 previous = primary_x
                ? (NativeCourseVec3){previous_primary, tangent, 100.0f}
                : (NativeCourseVec3){tangent, previous_primary, 100.0f};
            NativeCourseVec3 position = primary_x
                ? (NativeCourseVec3){attempted_primary, tangent, 100.0f}
                : (NativeCourseVec3){tangent, attempted_primary, 100.0f};
            NativeCourseVec3 velocity = primary_x
                ? (NativeCourseVec3){primary_velocity, 0.25f, 0.5f}
                : (NativeCourseVec3){0.25f, primary_velocity, 0.5f};
            assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
                course, NULL, &previous, &position, &velocity,
                level->marble_radius));
            if (primary_x) {
                assert(position.x == previous.x);
                assert(side == 0 ? velocity.x < -0.99f
                                 : velocity.x > 0.99f);
                assert(fabsf(velocity.y - 0.25f) < 0.00001f);
            } else {
                assert(position.y == previous.y);
                assert(side == 0 ? velocity.y < -0.99f
                                 : velocity.y > 0.99f);
                assert(fabsf(velocity.x - 0.25f) < 0.00001f);
            }
            assert(fabsf(velocity.z - 0.5f) < 0.00001f);
        }
    }

    {
        const NativeCourseWallCollisionBox *box = &boxes[8];
        float min_x = course_q(course, box->min_x_q);
        float max_x = course_q(course, box->max_x_q);
        float min_y = course_q(course, box->min_y_q);
        float max_y = course_q(course, box->max_y_q);
        float cap_width = course_q(course, NATIVE_COURSE_V1_CELL_SIZE_Q);
        NativeCourseVec3 previous = {min_x - 0.02f, max_y - 0.03f, 100.0f};
        NativeCourseVec3 position = {min_x + 0.04f, max_y - 0.03f, 100.0f};
        NativeCourseVec3 velocity = {1.0f, 0.0f, 0.0f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && velocity.x < -0.99f);

        previous = (NativeCourseVec3){(min_x + max_x) * 0.5f,
                                      max_y + 0.02f, 100.0f};
        position = (NativeCourseVec3){(min_x + max_x) * 0.5f,
                                      max_y - 0.01f, 100.0f};
        velocity = (NativeCourseVec3){0.25f, -1.0f, 0.0f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && position.y == previous.y);
        assert(velocity.x < -0.24f && velocity.y > 0.99f);

        previous = (NativeCourseVec3){min_x - 0.02f, max_y + 0.02f, 100.0f};
        position = (NativeCourseVec3){min_x + 0.04f, max_y - 0.01f, 100.0f};
        velocity = (NativeCourseVec3){1.0f, -1.0f, 0.0f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && position.y == previous.y);
        assert(velocity.x < -0.99f && velocity.y > 0.99f);

        previous = (NativeCourseVec3){min_x - 0.02f,
                                      (min_y + max_y) * 0.5f,
                                      100.0f};
        position = previous;
        position.x = min_x;
        velocity = (NativeCourseVec3){1.0f, 0.0f, 0.0f};
        assert(!native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));

        previous.x = max_x + 0.02f;
        position.x = max_x - 0.01f;
        velocity.x = -1.0f;
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && velocity.x > 0.99f);

        previous = (NativeCourseVec3){51.978f * 0.25f,
                                      48.426f * 0.25f, 100.0f};
        position = (NativeCourseVec3){52.130f * 0.25f,
                                      48.447f * 0.25f, 100.0f};
        velocity = (NativeCourseVec3){1.0f, 1.0f, 0.0f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x);
        assert(position.y == 48.447f * 0.25f);
        assert(velocity.x < -0.99f && velocity.y > 0.99f);

        position = (NativeCourseVec3){52.130f * 0.25f,
                                      48.447f * 0.25f, 100.0f};
        velocity = (NativeCourseVec3){1.0f, -1.0f, 0.0f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && position.y == previous.y);
        assert(velocity.x < -0.99f && velocity.y > 0.99f);

        previous = (NativeCourseVec3){min_x - 0.02f,
                                      max_y - cap_width - 0.01f, 100.0f};
        position = (NativeCourseVec3){min_x + 0.04f,
                                      max_y - cap_width, 100.0f};
        velocity = (NativeCourseVec3){1.0f, 1.0f, 0.0f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && position.y == max_y - cap_width);
        assert(velocity.x < -0.99f && velocity.y > 0.99f);

        previous.y = min_y + cap_width + 0.01f;
        position = (NativeCourseVec3){min_x + 0.04f,
                                      min_y + cap_width, 100.0f};
        velocity = (NativeCourseVec3){1.0f, -1.0f, 0.0f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && position.y == min_y + cap_width);
        assert(velocity.x < -0.99f && velocity.y < -0.99f);

        previous = position;
        position.y = max_y;
        velocity = (NativeCourseVec3){1.0f, 1.0f, 0.0f};
        assert(!native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));

        previous = (NativeCourseVec3){min_x - 0.02f,
                                      min_y - 0.02f, 100.0f};
        position = (NativeCourseVec3){min_x + 0.01f,
                                      min_y + 0.01f, 100.0f};
        velocity = (NativeCourseVec3){1.0f, 1.0f, 0.0f};
        assert(!native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
    }

    {
        const NativeCourseWallCollisionBox *box = &boxes[6];
        float max_x = course_q(course, box->max_x_q);
        float min_y = course_q(course, box->min_y_q);
        NativeCourseVec3 previous = {
            max_x - 0.15f, min_y - 0.01f, 100.0f,
        };
        NativeCourseVec3 position = {
            max_x - 0.125f, min_y + 0.0625f, 100.0f,
        };
        NativeCourseVec3 velocity = {1.0f, 1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == max_x - 0.125f && velocity.x > 0.99f);
        assert(position.y == previous.y && velocity.y < -0.99f);
        assert(velocity.z == 0.5f);

        previous = (NativeCourseVec3){
            max_x + 0.01f, min_y - 0.01f, 100.0f,
        };
        position = (NativeCourseVec3){
            max_x - 0.125f, min_y + 0.0625f, 100.0f,
        };
        velocity = (NativeCourseVec3){-1.0f, 1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && velocity.x > 0.99f);
        assert(position.y == previous.y && velocity.y < -0.99f);
        assert(velocity.z == 0.5f);

        previous = (NativeCourseVec3){
            course_q(course, box->min_x_q) + 0.15f,
            min_y - 0.01f, 100.0f,
        };
        position = (NativeCourseVec3){
            course_q(course, box->min_x_q) + 0.125f,
            min_y + 0.0625f, 100.0f,
        };
        velocity = (NativeCourseVec3){-1.0f, 1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == course_q(course, box->min_x_q) + 0.125f);
        assert(velocity.x < -0.99f);
        assert(position.y == previous.y && velocity.y < -0.99f);

        position = (NativeCourseVec3){
            course_q(course, box->min_x_q) + 0.125f,
            min_y + 0.0625f, 100.0f,
        };
        velocity = (NativeCourseVec3){1.0f, 1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && velocity.x < -0.99f);
        assert(position.y == previous.y && velocity.y < -0.99f);

        previous = (NativeCourseVec3){
            max_x - 0.15f, min_y - 0.01f, 100.0f,
        };
        position = (NativeCourseVec3){
            max_x - course_q(course, NATIVE_COURSE_V1_CELL_SIZE_Q),
            min_y + 0.0625f, 100.0f,
        };
        velocity = (NativeCourseVec3){-1.0f, 1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x ==
               max_x - course_q(course, NATIVE_COURSE_V1_CELL_SIZE_Q));
        assert(velocity.x < -0.99f);
        assert(position.y == previous.y && velocity.y < -0.99f);

        position.x = max_x;
        position.y = min_y + 0.0625f;
        velocity = (NativeCourseVec3){-1.0f, 1.0f, 0.5f};
        assert(!native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
    }

    {
        const NativeCourseWallCollisionBox *box = &boxes[7];
        float min_x = course_q(course, box->min_x_q);
        float max_y = course_q(course, box->max_y_q);
        NativeCourseVec3 previous = {
            min_x - 0.01f, max_y - 0.15f, 100.0f,
        };
        NativeCourseVec3 position = {
            min_x + 0.0625f, max_y - 0.125f, 100.0f,
        };
        NativeCourseVec3 velocity = {1.0f, 1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && velocity.x < -0.99f);
        assert(position.y == max_y - 0.125f && velocity.y > 0.99f);

        position = (NativeCourseVec3){
            min_x + 0.0625f, max_y - 0.125f, 100.0f,
        };
        velocity = (NativeCourseVec3){1.0f, -1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && velocity.x < -0.99f);
        assert(position.y == previous.y && velocity.y > 0.99f);
    }

    {
        NativeCourseVec3 previous = {
            25.570f * 0.25f, 34.680f * 0.25f, 100.0f,
        };
        NativeCourseVec3 position = {
            25.490f * 0.25f, 34.680f * 0.25f, 100.0f,
        };
        NativeCourseVec3 velocity = {-1.0f, 0.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && velocity.x > 0.99f);
        assert(position.y == 34.680f * 0.25f && velocity.y == 0.0f);
        assert(velocity.z == 0.5f);
    }

    {
        NativeCourseVec3 previous = {
            24.014f * 0.25f, 23.980f * 0.25f, 100.0f,
        };
        NativeCourseVec3 position = {
            24.130f * 0.25f, 24.130f * 0.25f, 100.0f,
        };
        NativeCourseVec3 velocity = {1.0f, 1.0f, 0.5f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            course, NULL, &previous, &position, &velocity,
            level->marble_radius));
        assert(position.x == previous.x && position.y == previous.y);
        assert(velocity.x < -0.99f && velocity.y < -0.99f);
        assert(velocity.z == 0.5f);

        {
            NativeCourseWall reversed_walls[10];
            NativeCourseWallCollisionBox reversed_boxes[10];
            NativeCourseExtension reversed_extension = *course->extension;
            NativeCourseAsset reversed_course = *course;
            NativeCourseWall wall_swap;
            NativeCourseWallCollisionBox box_swap;
            memcpy(reversed_walls, course->walls, sizeof(reversed_walls));
            memcpy(reversed_boxes, boxes, sizeof(reversed_boxes));
            wall_swap = reversed_walls[4];
            reversed_walls[4] = reversed_walls[5];
            reversed_walls[5] = wall_swap;
            box_swap = reversed_boxes[4];
            reversed_boxes[4] = reversed_boxes[5];
            reversed_boxes[5] = box_swap;
            reversed_extension.wall_collision_boxes = reversed_boxes;
            reversed_course.walls = reversed_walls;
            reversed_course.extension = &reversed_extension;
            position = (NativeCourseVec3){
                24.130f * 0.25f, 24.130f * 0.25f, 100.0f,
            };
            velocity = (NativeCourseVec3){1.0f, 1.0f, 0.5f};
            assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
                &reversed_course, NULL, &previous, &position, &velocity,
                level->marble_radius));
            assert(position.x == previous.x && position.y == previous.y);
            assert(velocity.x < -0.99f && velocity.y < -0.99f);
        }
    }
}

static void verify_practice_terrain_risers(void)
{
    const NativeLevel *practice_level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    const NativeLevel *beginner_level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    const NativeCourseAsset *practice = practice_level->course;
    const NativeCourseAsset *beginner = beginner_level->course;
    size_t riser_count = 0;

    assert((practice->required_features &
            NATIVE_COURSE_FEATURE_TERRAIN_RISERS) != 0);
    assert((beginner->required_features &
            NATIVE_COURSE_FEATURE_TERRAIN_RISERS) == 0);
    assert(practice_level->arcade_physics_enabled);
    assert(!beginner_level->arcade_physics_enabled);
    assert(practice_level->local_respawn_enabled);
    assert(beginner_level->local_respawn_enabled);
    for (size_t patch_index = 0; patch_index < practice->patch_count;
         ++patch_index) {
        const NativeCoursePatch *patch = &practice->patches[patch_index];
        const NativeCoursePatchExtension *patch_extension;
        int64_t sentinel_z;
        assert(practice->extension != NULL);
        assert(patch_index < practice->extension->patch_extension_count);
        patch_extension =
            &practice->extension->patch_extensions[patch_index];
        sentinel_z = (int64_t)patch->origin_z_q +
                     patch_extension->zero_sentinel_delta_q;
        for (uint32_t cell_index = 0; cell_index < patch->cell_count;
             ++cell_index) {
            for (uint16_t subindex = 0; subindex < 8; ++subindex) {
                NativeCourseFace face;
                if (!native_course_terrain_riser_face(
                        practice, patch->id, cell_index, subindex, &face)) {
                    continue;
                }
                ++riser_count;
                for (size_t vertex = 0; vertex < 3; ++vertex) {
                    assert(face.vertices_q[vertex].z != sentinel_z);
                }
            }
        }
    }
    assert(riser_count == 74);

    {
        NativeCourseBarrierResult result = {0};
        NativeCourseVec3 previous = {
            36.49001693725586f * 0.25f,
            49.42508888244629f * 0.25f,
            -155.5f / 32.0f + practice_level->marble_radius,
        };
        NativeCourseVec3 position = {
            36.65378570556641f * 0.25f,
            49.23658180236816f * 0.25f,
            -160.5f / 32.0f + practice_level->marble_radius,
        };
        NativeCourseVec3 velocity = {1.0f, -0.25f, -0.5f};
        assert(native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
            practice, NULL, &previous, &position, &velocity,
            practice_level->marble_radius, INT16_C(0x3f5f), &result));
        assert(result.terrain_step_axes == NATIVE_COURSE_BARRIER_AXIS_X);
        assert(position.x == previous.x && velocity.x < -0.99f);
        assert(position.y == 49.23658180236816f * 0.25f &&
               velocity.y < -0.24f);
        assert(position.z ==
                   -160.5f / 32.0f + practice_level->marble_radius &&
               velocity.z == -0.5f);
    }
    {
        NativeCourseVec3 previous = {
            63.54113578796387f * 0.25f,
            59.58687782287598f * 0.25f,
            -69.5f / 32.0f + practice_level->marble_radius,
        };
        NativeCourseVec3 position = {
            63.20051383972168f * 0.25f,
            59.78071212768555f * 0.25f,
            -69.5f / 32.0f + practice_level->marble_radius,
        };
        NativeCourseVec3 velocity = {-1.0f, 0.25f, -0.25f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            practice, NULL, &previous, &position, &velocity,
            practice_level->marble_radius));
        assert(position.x == previous.x && velocity.x > 0.99f);
        assert(position.y == 59.78071212768555f * 0.25f &&
               velocity.y > 0.24f);
        assert(position.z ==
                   -69.5f / 32.0f + practice_level->marble_radius &&
               velocity.z == -0.25f);
    }
    {
        NativeCourseVec3 previous = {
            65.58486747741699f * 0.25f,
            58.230037689208984f * 0.25f,
            -40.875f / 32.0f + practice_level->marble_radius,
        };
        NativeCourseVec3 position = {
            65.92548942565918f * 0.25f,
            58.423871994018555f * 0.25f,
            -40.875f / 32.0f + practice_level->marble_radius,
        };
        NativeCourseVec3 velocity = {1.0f, 0.25f, -0.25f};
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay(
            practice, NULL, &previous, &position, &velocity,
            practice_level->marble_radius));
        assert(position.x == previous.x && velocity.x < -0.99f);
        assert(position.y == 58.423871994018555f * 0.25f &&
               velocity.y > 0.24f);
        assert(position.z ==
                   -40.875f / 32.0f + practice_level->marble_radius &&
               velocity.z == -0.25f);
    }
    {
        const double q19_per_world = 4.0 * 524288.0;
        const double z_q16_per_world = 32.0 * 65536.0;
        const int32_t previous_x_q19 = 25808511;
        const int32_t previous_y_q19 = 29153623;
        const int32_t current_x_q19 = 25569402;
        const int32_t current_y_q19 = 29091279;
        const int32_t contact_z_q16 = 1071923200;
        NativeCourseTerrainStepEval eval;
        NativeCourseVec3 previous = {
            (float)((double)previous_x_q19 / q19_per_world),
            (float)((double)previous_y_q19 / q19_per_world),
            (float)(((double)contact_z_q16 - 1073741824.0) /
                    z_q16_per_world) + practice_level->marble_radius,
        };
        NativeCourseVec3 position = {
            (float)((double)current_x_q19 / q19_per_world),
            (float)((double)current_y_q19 / q19_per_world),
            previous.z,
        };
        NativeCourseVec3 velocity = {-3.42049575f, -0.891838014f, 0.0f};
        NativeCourseVec3 expected_position = position;
        NativeCourseVec3 expected_velocity = velocity;
        NativeCourseBarrierResult result = {0};

        assert(native_course_terrain_step_eval(
            practice, NULL, current_x_q19 / 65536,
            current_y_q19 / 65536, previous_x_q19 / 65536,
            previous_y_q19 / 65536, contact_z_q16 / 65536, &eval));
        assert(eval.edge_flag[NATIVE_COURSE_STEP_EAST] == 1 &&
               eval.edge_height[NATIVE_COURSE_STEP_EAST] == 6 &&
               eval.x_rule == -1);
        assert(!native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
            practice, NULL, &previous, &position, &velocity,
            practice_level->marble_radius,
            (int16_t)((uint32_t)contact_z_q16 >> 16), &result));
        assert(result.terrain_step_axes == 0);
        assert(memcmp(&position, &expected_position, sizeof(position)) == 0);
        assert(memcmp(&velocity, &expected_velocity, sizeof(velocity)) == 0);
    }
    {
        const double q19_per_world = 4.0 * 524288.0;
        NativeCourseTerrainStepEval eval;
        NativeCourseVec3 previous = {
            (float)(12747111.0 / q19_per_world),
            (float)(15330030.0 / q19_per_world),
            -18.0f / 32.0f + practice_level->marble_radius,
        };
        NativeCourseVec3 position = {
            (float)(12782272.0 / q19_per_world),
            (float)(15361218.0 / q19_per_world),
            previous.z,
        };
        NativeCourseVec3 velocity = {
            0.50298214f,
            0.446147889f,
            0.0f,
        };
        NativeCourseVec3 expected_position = position;
        NativeCourseVec3 expected_velocity = velocity;
        NativeCourseVec3 ordinary_position = position;
        NativeCourseVec3 ordinary_velocity = velocity;
        NativeCourseBarrierResult result = {0};

        assert(native_course_terrain_step_eval(
            practice, NULL, 195, 234, 194, 233, 0x3fee, &eval));
        assert(eval.edge_flag[NATIVE_COURSE_STEP_EAST] == 1 &&
               eval.edge_height[NATIVE_COURSE_STEP_EAST] == 3 &&
               eval.x_rule == 0 && eval.y_rule == 0);
        assert(native_course_resolve_arcade_sphere_barriers_with_overlay_result(
            practice, NULL, &previous, &ordinary_position,
            &ordinary_velocity, practice_level->marble_radius, &result));
        assert(result.terrain_step_axes == 0);
        /* Captured false wall: cell 2954, West face side 3/subindices 6 and 7. */
        assert(ordinary_position.x ==
                   25.0f * 0.25f - practice_level->marble_radius &&
               ordinary_position.y == expected_position.y &&
               ordinary_position.z == expected_position.z &&
               ordinary_velocity.x == -expected_velocity.x &&
               ordinary_velocity.y == expected_velocity.y &&
               ordinary_velocity.z == expected_velocity.z);
        memset(&result, 0, sizeof(result));
        assert(!native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
            practice, NULL, &previous, &position, &velocity,
            practice_level->marble_radius, INT16_C(0x3fee), &result));
        assert(result.terrain_step_axes == 0);
        assert(memcmp(&position, &expected_position, sizeof(position)) == 0);
        assert(memcmp(&velocity, &expected_velocity, sizeof(velocity)) == 0);
    }
    {
        const double q19_per_world = 4.0 * 524288.0;
        const double z_q16_per_world = 32.0 * 65536.0;
        const int32_t previous_x_q19 = INT32_C(39216613);
        const int32_t previous_y_q19 = INT32_C(31403397);
        const int32_t current_x_q19 = INT32_C(39288701);
        const int32_t current_y_q19 = INT32_C(31626215);
        const int32_t body_start_z_q16 = INT32_C(1071259648);
        const int32_t contact_z_q16 = INT32_C(1071185920);
        const int32_t grounded_z_q16 = INT32_C(1071382528);
        const int16_t exact_z_word = INT16_C(0x3fd9);
        const float radius = practice_level->marble_radius;
        NativeCourseTerrainStepEval rounded_eval;
        NativeCourseTerrainStepEval exact_eval;
        NativeCourseArcadeSupportEvidence evidence;
        ArcadeSupportBodyInput support_input = {0};
        ArcadeSupportBodyResult support_result;
        NativeCourseVec3 previous = {
            (float)((double)previous_x_q19 / q19_per_world),
            (float)((double)previous_y_q19 / q19_per_world),
            (float)(((double)body_start_z_q16 - 1073741824.0) /
                    z_q16_per_world) + radius,
        };
        NativeCourseVec3 position = {
            (float)((double)current_x_q19 / q19_per_world),
            (float)((double)current_y_q19 / q19_per_world),
            (float)(((double)contact_z_q16 - 1073741824.0) /
                    z_q16_per_world) + radius,
        };
        NativeCourseVec3 velocity = {
            1.03122711f,
            3.18746543f,
            -1.0546875f,
        };
        NativeCourseVec3 expected_position = position;
        NativeCourseVec3 expected_velocity = velocity;
        NativeCourseBarrierResult barrier_result = {0};
        double reconstructed_contact_z =
            (double)position.z - (double)radius;
        int32_t reconstructed_z_word = INT32_C(0x4000) +
            (int32_t)floor(reconstructed_contact_z * 32.0);

        /*
         * k3_44 f2490: the Q16 contact is exactly raw -39.  Reconstructing it
         * through the rendered float centre crosses floor() to raw -40,
         * falsely turning this same-body landing from height three to four.
         */
        assert(reconstructed_z_word == INT32_C(0x3fd8));
        assert(native_course_terrain_step_eval(
            practice, NULL, current_x_q19 / 65536,
            current_y_q19 / 65536, previous_x_q19 / 65536,
            previous_y_q19 / 65536, reconstructed_z_word, &rounded_eval));
        assert(rounded_eval.edge_flag[NATIVE_COURSE_STEP_SOUTH] == 4 &&
               rounded_eval.edge_height[NATIVE_COURSE_STEP_SOUTH] == 4 &&
               rounded_eval.y_rule == -1);
        assert(native_course_terrain_step_eval(
            practice, NULL, current_x_q19 / 65536,
            current_y_q19 / 65536, previous_x_q19 / 65536,
            previous_y_q19 / 65536, exact_z_word, &exact_eval));
        assert(exact_eval.edge_flag[NATIVE_COURSE_STEP_SOUTH] == 4 &&
               exact_eval.edge_height[NATIVE_COURSE_STEP_SOUTH] == 3 &&
               exact_eval.x_rule == 0 && exact_eval.y_rule == 0);
        assert(!native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
            practice, NULL, &previous, &position, &velocity, radius,
            exact_z_word, &barrier_result));
        assert(barrier_result.terrain_step_axes == 0);
        assert(memcmp(&position, &expected_position, sizeof(position)) == 0);
        assert(memcmp(&velocity, &expected_velocity, sizeof(velocity)) == 0);

        assert(native_course_arcade_support_evidence(
            practice, NULL, current_x_q19 / 65536,
            current_y_q19 / 65536, previous_x_q19 / 65536,
            previous_y_q19 / 65536, exact_z_word, &evidence));
        assert(evidence.terrain.edge_flag[NATIVE_COURSE_STEP_SOUTH] == 4 &&
               evidence.terrain.edge_height[NATIVE_COURSE_STEP_SOUTH] == 3 &&
               evidence.floor_z == grounded_z_q16);
        support_input.memory.state = ARCADE_SUPPORT_AIRBORNE;
        support_input.vertical = (ArcadeVerticalBody){
            contact_z_q16,
            -INT32_C(73728),
        };
        memcpy(support_input.terrain.edge_flag,
               evidence.terrain.edge_flag,
               sizeof(support_input.terrain.edge_flag));
        memcpy(support_input.terrain.edge_height,
               evidence.terrain.edge_height,
               sizeof(support_input.terrain.edge_height));
        support_input.terrain.corner_bits = evidence.terrain.corner_bits;
        memcpy(support_input.terrain.corner_height,
               evidence.terrain.corner_height,
               sizeof(support_input.terrain.corner_height));
        support_input.terrain.floor_z = evidence.floor_z;
        support_input.terrain.gradient_x = evidence.gradient_x;
        support_input.terrain.gradient_y = evidence.gradient_y;
        support_input.body_start_z = body_start_z_q16;
        support_input.grounded_z = grounded_z_q16;
        support_input.x_word = (int16_t)(current_x_q19 / 65536);
        support_input.y_word = (int16_t)(current_y_q19 / 65536);
        support_input.body_start_x_word =
            (int16_t)(previous_x_q19 / 65536);
        support_input.body_start_y_word =
            (int16_t)(previous_y_q19 / 65536);
        support_result = arcade_physics_resolve_support_body(&support_input);
        assert(support_result.edge_mask == 0 &&
               support_result.resolver_memory.state ==
                   ARCADE_SUPPORT_AIRBORNE &&
               support_result.memory.state == ARCADE_SUPPORT_GROUNDED &&
               support_result.vertical.position_z == grounded_z_q16 &&
               support_result.vertical.velocity_z == 0 &&
               support_result.landed &&
               support_result.landing_severity == 0);
    }
}

static void verify_level(size_t index, const char *slug)
{
    const NativeLevel *level = native_arcade_preview_level(index);
    const NativeCourseAsset *course;
    const NativeCourseRouteNode *start;
    const NativeCourseRouteNode *goal;

    assert(level != NULL);
    assert(level->course != NULL);
    assert(native_level_arcade_actor_contract_valid(level));
    assert(strstr(level->name, "ARCADE TERRAIN PREVIEW - NOT EXACT") != NULL);
    assert(strcmp(native_arcade_preview_slug(index), slug) == 0);
    assert(native_arcade_preview_known_gaps(index) != NULL);
    assert(level->arcade_runtime != NULL);
    assert(level->arcade_runtime->tables != NULL);
    assert(level->arcade_runtime->tables->dispatcher != NULL);
    assert(level->arcade_runtime->tables->dispatcher->race ==
           level->arcade_runtime->race);
    if (index == NATIVE_ARCADE_PREVIEW_PRACTICE) {
        assert(level->arcade_runtime->tables->dispatcher->record_count == 13);
        assert(level->arcade_runtime->tables->dispatcher->identity ==
               UINT64_C(0x83b4e969560f9cc8));
    } else {
        assert(level->arcade_runtime->tables->dispatcher->record_count == 9);
        assert(level->arcade_runtime->tables->dispatcher->identity ==
               UINT64_C(0xc82f6fc37f1d3244));
    }
    assert(level->arcade_runtime->tables->landing == NULL);
    assert(fabsf(level->marble_radius - 0.155f) < 0.000001f);
    assert(fabsf(level->time_limit - 60.0f) < 0.000001f);
    if (index == NATIVE_ARCADE_PREVIEW_PRACTICE) {
        assert(level->arcade_runtime->race == NATIVE_ARCADE_RACE_PRACTICE);
        assert(level->arcade_runtime->stream.axis_min == -16144);
        assert(level->arcade_runtime->stream.axis_span == 360);
        assert(level->arcade_runtime->dynamic ==
               &native_course_arcade_preview_practice_dynamic);
        assert(level->arcade_runtime->dynamic->identity ==
               NATIVE_ARCADE_PRACTICE_DYNAMIC_IDENTITY);
        assert(level->finish_rollthrough_enabled);
        assert(level->finish_line_count == 3);
        assert(level->finish_lines[0].axis == NATIVE_FINISH_AXIS_Y);
        assert(level->finish_lines[0].direction == 1);
        assert(level->finish_lines[0].coordinate == 16.0f);
        assert(level->finish_lines[0].tangent_min == 18.0f);
        assert(level->finish_lines[0].tangent_max == 20.0f);
        assert(level->finish_lines[1].axis == NATIVE_FINISH_AXIS_Y);
        assert(level->finish_lines[1].direction == -1);
        assert(level->finish_lines[1].coordinate == 17.25f);
        assert(level->finish_lines[2].axis == NATIVE_FINISH_AXIS_X);
        assert(level->finish_lines[2].direction == 1);
        assert(level->finish_lines[2].coordinate == 18.0f);
        assert(level->finish_lines[2].tangent_min == 16.0f);
        assert(level->finish_lines[2].tangent_max == 17.0f);
        assert(level->arcade_finish_velocity_x_q19 == 0x1f000);
        assert(level->arcade_finish_velocity_y_q19 == 0x01800);
        assert(level->arcade_finish_body_steps == 30);
    } else {
        assert(level->arcade_runtime->race == NATIVE_ARCADE_RACE_BEGINNER);
        assert(level->arcade_runtime->stream.axis_min == -16152);
        assert(level->arcade_runtime->stream.axis_span == 920);
        assert(level->arcade_runtime->dynamic ==
               &native_course_arcade_preview_beginner_dynamic);
        assert(level->arcade_runtime->dynamic->identity ==
               NATIVE_ARCADE_BEGINNER_DYNAMIC_IDENTITY);
        assert(!level->finish_rollthrough_enabled);
        assert(level->finish_line_count == 1);
        assert(level->finish_lines[0].axis == NATIVE_FINISH_AXIS_Y);
        assert(level->finish_lines[0].direction == 1);
        assert(level->finish_lines[0].coordinate == 27.25f);
        assert(level->finish_lines[0].tangent_min == 27.5f);
        assert(level->finish_lines[0].tangent_max == 28.5f);
        assert(level->arcade_finish_body_steps == 0);
    }

    course = level->course;
    assert(course->route_count >= 2);
    start = &course->route[0];
    goal = &course->route[course->route_count - 1];
    assert((start->flags & NATIVE_COURSE_ROUTE_START) != 0);
    assert((goal->flags & NATIVE_COURSE_ROUTE_GOAL) != 0);

    assert(level->spawn.x == course_q(course, start->x_q));
    assert(level->spawn.y == course_q(course, start->y_q));
    assert(level->spawn.z == course_q(course, start->z_q));
    assert(level->goal.x == course_q(course, goal->x_q));
    assert(level->goal.y == course_q(course, goal->y_q));
    assert(level->goal.z == course_q(course, goal->z_q));
    assert(level->goal_radius == course_q(course, goal->radius_q));
}

static void verify_exact_respawn_floors(void)
{
    const NativeLevel *practice_level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    const NativeLevel *beginner_level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    const int16_t practice_cells[][2] = {
        {66, 57}, {69, 57}, {73, 57}, {76, 62}, {60, 57},
    };
    const int16_t beginner_cells[][2] = {{47, 55}};
    NativeCourseDynamicRuntime practice_runtime;
    NativeCourseDynamicRuntime beginner_runtime;
    NativeCourseDynamicInput practice_input = {0};
    NativeCourseDynamicInput beginner_input = {0};
    NativeCourseCornerOverlay practice_overlay;
    NativeCourseCornerOverlay beginner_overlay;
    NativeCourseArcadeSupportEvidence evidence;
    int32_t floor_z;

    practice_input.stream_position_valid = true;
    practice_input.stream_position = 0;
    beginner_input.stream_position_valid = true;
    beginner_input.stream_position = 13;
    native_course_dynamic_power_on(&practice_runtime);
    native_course_dynamic_power_on(&beginner_runtime);
    assert(native_course_dynamic_setup(
        &practice_runtime, practice_level->course,
        practice_level->arcade_runtime->dynamic, practice_input));
    assert(native_course_dynamic_setup(
        &beginner_runtime, beginner_level->course,
        beginner_level->arcade_runtime->dynamic, beginner_input));
    practice_overlay =
        native_course_dynamic_overlay_current(&practice_runtime);
    beginner_overlay =
        native_course_dynamic_overlay_current(&beginner_runtime);

    for (size_t i = 0;
         i < sizeof(practice_cells) / sizeof(practice_cells[0]); ++i) {
        int16_t x_word = (int16_t)(practice_cells[i][0] * 8 + 4);
        int16_t y_word = (int16_t)(practice_cells[i][1] * 8 + 4);
        assert(native_course_arcade_floor_z(
            practice_level->course, &practice_overlay,
            x_word, y_word, &floor_z));
        assert(native_course_arcade_support_evidence(
            practice_level->course, &practice_overlay,
            x_word, y_word, x_word, y_word, 0, &evidence));
        assert(floor_z == evidence.floor_z);
    }
    for (size_t i = 0;
         i < sizeof(beginner_cells) / sizeof(beginner_cells[0]); ++i) {
        int16_t x_word = (int16_t)(beginner_cells[i][0] * 8 + 4);
        int16_t y_word = (int16_t)(beginner_cells[i][1] * 8 + 4);
        assert(native_course_arcade_floor_z(
            beginner_level->course, &beginner_overlay,
            x_word, y_word, &floor_z));
        assert(native_course_arcade_support_evidence(
            beginner_level->course, &beginner_overlay,
            x_word, y_word, x_word, y_word, 0, &evidence));
        assert(floor_z == evidence.floor_z);
    }

    floor_z = INT32_C(0x12345678);
    assert(!native_course_arcade_floor_z(
        beginner_level->course, &practice_overlay,
        (int16_t)(beginner_cells[0][0] * 8 + 4),
        (int16_t)(beginner_cells[0][1] * 8 + 4),
        &floor_z));
    assert(floor_z == INT32_C(0x12345678));
}

/* Exact support bypasses generic contact, so keep visible roll pinned here. */
static void verify_practice_marble_rolls(void)
{
    const NativeLevel *level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    NativeControls hold = {1.0f, 0.0f, 0};
    NativeControls idle = {0.0f, 0.0f, 0};
    static NativeGame game;
    Quaternion start;
    float axis_speed;
    int i;

    native_game_init(&game, level);
    native_game_start(&game);
    while (game.countdown_time > 0) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
    }
    start = game.marble_orientation;
    for (i = 0; i < 60; ++i) {
        native_game_update_controls(&game, 1.0f / 120.0f, hold);
    }
    assert(game.grounded);
    axis_speed = hypotf(game.marble_velocity.x, game.marble_velocity.y) /
                 game.marble_radius;
    assert(axis_speed > 1.0f);
    assert(fabsf(hypotf(game.marble_angular_velocity.x,
                        game.marble_angular_velocity.y) - axis_speed) <
           axis_speed * 0.25f);
    assert(fabsf(game.marble_orientation.w - start.w) > 0.01f);
    /* Rolling toward +x turns about +y. */
    assert(game.marble_angular_velocity.y * game.marble_velocity.x > 0);
}

static bool has_game_event(const NativeGame *game, NativeGameEventType type)
{
    size_t i;
    for (i = 0; i < game->event_count; ++i) {
        if (game->events[i].type == type) return true;
    }
    return false;
}

/* ROM 0x12490/0x1269E has no time limit: a state-2 flight survives while its
 * wrapped saved-ground drop remains at or below 0x800000. */
static void verify_practice_fall_uses_height_not_time(void)
{
    const NativeLevel *level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    NativeControls idle = {0.0f, 0.0f, 0};
    static NativeGame game;
    int i;

    native_game_init(&game, level);
    native_game_start(&game);
    while (game.countdown_time > 0) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
    }
    game.marble_position.z += 16.0f;
    game.previous_marble_position = game.marble_position;
    game.arcade_vertical_body.position_z += 16 * 32 * 65536;
    game.arcade_vertical_body.velocity_z = 0x100000;
    game.grounded = false;
    game.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    game.arcade_vertical_airborne = true;
    game.arcade_grounded_z_q16 = game.arcade_vertical_body.position_z;
    game.arcade_body_time = 0;
    game.fall_time = 0;
    for (i = 0; i < 144; ++i) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
        assert(!has_game_event(&game, GAME_EVENT_FALL));
    }
    assert(game.fall_time > 1.10f);
    assert(game.falls == 0 && game.mode == GAME_PLAYING);
    assert(game.arcade_support_state == ARCADE_SUPPORT_AIRBORNE);
}

static void verify_practice_landing_precedes_height_fall(void)
{
    const NativeLevel *level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_PRACTICE);
    NativeControls idle = {0.0f, 0.0f, 0};
    static NativeGame game;
    int i;

    native_game_init(&game, level);
    native_game_start(&game);
    while (game.countdown_time > 0) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
    }
    game.grounded = false;
    game.arcade_support_state = ARCADE_SUPPORT_AIRBORNE;
    game.arcade_vertical_airborne = true;
    game.arcade_vertical_body.velocity_z = 0;
    game.arcade_grounded_z_q16 =
        game.arcade_vertical_body.position_z + 0x800001;
    game.arcade_body_time = 0;
    for (i = 0; i < 4; ++i) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
    }
    assert(game.arcade_support_state == ARCADE_SUPPORT_GROUNDED);
    assert(game.falls == 0 && game.shatter_time > 0);
    assert(has_game_event(&game, GAME_EVENT_SHATTER));
    assert(!has_game_event(&game, GAME_EVENT_FALL));
}

static void verify_legacy_fall_rule_is_unchanged(void)
{
    const NativeLevel *level =
        native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_BEGINNER);
    NativeControls idle = {0.0f, 0.0f, 0};
    static NativeGame game;

    native_game_init(&game, level);
    native_game_start(&game);
    while (game.countdown_time > 0) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
    }
    game.marble_position.z += 16.0f;
    game.previous_marble_position = game.marble_position;
    game.marble_velocity = (Vec3){0, 0, 0};
    game.grounded = false;
    game.fall_time = 1.11f;
    native_game_update_controls(&game, 1.0f / 120.0f, idle);
    assert(game.falls == 1);
    assert(has_game_event(&game, GAME_EVENT_FALL));
}

int main(void)
{
    verify_level(NATIVE_ARCADE_PREVIEW_PRACTICE, "practice");
    verify_level(NATIVE_ARCADE_PREVIEW_BEGINNER, "beginner");
    verify_exact_respawn_floors();
    verify_practice_bar_collisions();
    verify_practice_arcade_bar_boxes();
    verify_practice_terrain_risers();
    verify_practice_fall_uses_height_not_time();
    verify_practice_landing_precedes_height_fall();
    verify_legacy_fall_rule_is_unchanged();
    verify_practice_marble_rolls();
    assert(native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    assert(native_arcade_preview_slug(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    assert(native_arcade_preview_known_gaps(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    puts("arcade preview level tests passed");
    return 0;
}
