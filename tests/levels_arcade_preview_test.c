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
    assert(native_arcade_preview_level(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    assert(native_arcade_preview_slug(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    assert(native_arcade_preview_known_gaps(NATIVE_ARCADE_PREVIEW_COUNT) == NULL);
    puts("arcade preview level tests passed");
    return 0;
}
