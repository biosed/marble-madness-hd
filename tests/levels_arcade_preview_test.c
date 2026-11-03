#include "levels_arcade_preview.h"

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
}

static void verify_level(size_t index, const char *slug)
{
    const NativeLevel *level = native_arcade_preview_level(index);
    const NativeCourseAsset *course;
    const NativeCourseRouteNode *start;
    const NativeCourseRouteNode *goal;

    assert(level != NULL);
    assert(level->course != NULL);
    assert(strstr(level->name, "ARCADE TERRAIN PREVIEW - NOT EXACT") != NULL);
    assert(strcmp(native_arcade_preview_slug(index), slug) == 0);
    assert(native_arcade_preview_known_gaps(index) != NULL);
    assert(fabsf(level->marble_radius - 0.155f) < 0.000001f);
    assert(fabsf(level->time_limit - 60.0f) < 0.000001f);
    assert(level->finish_rollthrough_enabled);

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

int main(void)
{
    verify_level(NATIVE_ARCADE_PREVIEW_PRACTICE, "practice");
    verify_level(NATIVE_ARCADE_PREVIEW_BEGINNER, "beginner");
    verify_practice_bar_collisions();
    verify_practice_terrain_risers();
    assert(native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    assert(native_arcade_preview_slug(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    assert(native_arcade_preview_known_gaps(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    puts("arcade preview level tests passed");
    return 0;
}
