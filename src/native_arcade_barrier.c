#include "native_arcade_barrier.h"

#include <limits.h>

static int16_t signed_high_word(int32_t value)
{
    uint16_t bits = (uint16_t)((uint32_t)value >> 16);
    return bits <= (uint16_t)INT16_MAX
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int32_t wrapped_negate(int32_t value)
{
    uint32_t bits = UINT32_C(0) - (uint32_t)value;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static int32_t floor_divide_by_eight(int32_t value)
{
    if (value >= 0) return value / 8;
    return -(int32_t)(((uint64_t)(-(int64_t)value) + UINT64_C(7)) /
                      UINT64_C(8));
}

static bool provider_matches_course(const NativeArcadeBarrierProvider *provider)
{
    const NativeCourseAsset *course;
    if (provider == NULL || provider->course == NULL) return false;
    course = provider->course;
    return provider->content_hash == course->content_hash &&
           provider->wall_count == course->wall_count &&
           provider->required_features == course->required_features &&
           provider->course_id == course->course_id &&
           provider->proxy_walls ==
               (course->course_id == NATIVE_COURSE_ID_PRACTICE);
}

static bool course_has_wall_columns(const NativeCourseAsset *course)
{
    for (size_t i = 0; i < course->type_count; ++i) {
        if ((course->types[i].flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0) {
            return true;
        }
    }
    return false;
}

NativeArcadeBarrierStatus native_arcade_barrier_provider_init(
    const NativeCourseAsset *course, NativeArcadeBarrierProvider *provider)
{
    NativeArcadeBarrierProvider candidate;
    uint32_t unsupported_features =
        NATIVE_COURSE_FEATURE_LAYERED_PATCHES |
        NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE;

    if (course == NULL || provider == NULL) {
        return NATIVE_ARCADE_BARRIER_INVALID_ARGUMENT;
    }
    if (!native_course_validate(course, NULL)) {
        return NATIVE_ARCADE_BARRIER_INVALID_COURSE;
    }
    if (course->course_id != NATIVE_COURSE_ID_PRACTICE &&
        course->course_id != NATIVE_COURSE_ID_BEGINNER) {
        return NATIVE_ARCADE_BARRIER_UNSUPPORTED_COURSE;
    }
    if (!native_course_arcade_support_available(course) ||
        (course->required_features & unsupported_features) != 0 ||
        course_has_wall_columns(course)) {
        return NATIVE_ARCADE_BARRIER_UNSUPPORTED_GEOMETRY;
    }
    if (course->course_id == NATIVE_COURSE_ID_PRACTICE) {
        uint32_t required = NATIVE_COURSE_FEATURE_EXPLICIT_WALLS |
                            NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES;
        if ((course->required_features & required) != required ||
            course->wall_count == 0 || course->extension == NULL ||
            course->extension->wall_collision_box_count !=
                course->wall_count) {
            return NATIVE_ARCADE_BARRIER_UNSUPPORTED_GEOMETRY;
        }
    } else if ((course->required_features &
                NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) == 0 ||
               (course->required_features &
                (NATIVE_COURSE_FEATURE_EXPLICIT_WALLS |
                 NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES |
                 NATIVE_COURSE_FEATURE_TERRAIN_RISERS)) != 0 ||
               course->wall_count != 0) {
        return NATIVE_ARCADE_BARRIER_UNSUPPORTED_GEOMETRY;
    }

    candidate.course = course;
    candidate.content_hash = course->content_hash;
    candidate.wall_count = course->wall_count;
    candidate.required_features = course->required_features;
    candidate.course_id = course->course_id;
    candidate.proxy_walls =
        course->course_id == NATIVE_COURSE_ID_PRACTICE;
    *provider = candidate;
    return NATIVE_ARCADE_BARRIER_OK;
}

static uint8_t resolve_terrain(
    NativeArcadeBarrierBody *body,
    const NativeCourseArcadeSupportEvidence *evidence)
{
    uint8_t axes = 0;
    if ((evidence->terrain.x_rule > 0 && body->velocity_x < 0) ||
        (evidence->terrain.x_rule < 0 && body->velocity_x > 0)) {
        body->x = body->body_start_x;
        body->velocity_x = wrapped_negate(body->velocity_x);
        axes |= NATIVE_COURSE_BARRIER_AXIS_X;
    }
    if ((evidence->terrain.y_rule > 0 && body->velocity_y < 0) ||
        (evidence->terrain.y_rule < 0 && body->velocity_y > 0)) {
        body->y = body->body_start_y;
        body->velocity_y = wrapped_negate(body->velocity_y);
        axes |= NATIVE_COURSE_BARRIER_AXIS_Y;
    }
    return axes;
}

static uint8_t proxy_box_axes(
    const NativeCourseWall *wall,
    const NativeCourseWallCollisionBox *box,
    int32_t x_word, int32_t y_word,
    int32_t velocity_x, int32_t velocity_y)
{
    int32_t min_x = floor_divide_by_eight(box->min_x_q);
    int32_t min_y = floor_divide_by_eight(box->min_y_q);
    int32_t max_x = floor_divide_by_eight(box->max_x_q);
    int32_t max_y = floor_divide_by_eight(box->max_y_q);
    const int32_t cap_words = NATIVE_COURSE_V1_CELL_SIZE_Q / 8;
    uint8_t axes = 0;

    if (x_word <= min_x || x_word >= max_x ||
        y_word <= min_y || y_word >= max_y) {
        return 0;
    }
    if (wall->x0_q == wall->x1_q) {
        axes |= NATIVE_COURSE_BARRIER_AXIS_X;
        if ((y_word < min_y + cap_words && velocity_y > 0) ||
            (y_word > max_y - cap_words && velocity_y < 0)) {
            axes |= NATIVE_COURSE_BARRIER_AXIS_Y;
        }
    } else {
        axes |= NATIVE_COURSE_BARRIER_AXIS_Y;
        if ((x_word < min_x + cap_words && velocity_x > 0) ||
            (x_word > max_x - cap_words && velocity_x < 0)) {
            axes |= NATIVE_COURSE_BARRIER_AXIS_X;
        }
    }
    return axes;
}

static uint8_t resolve_proxy_walls(const NativeCourseAsset *course,
                                   NativeArcadeBarrierBody *body)
{
    const NativeCourseWallCollisionBox *boxes =
        course->extension->wall_collision_boxes;
    int32_t x_word = signed_high_word(body->x);
    int32_t y_word = signed_high_word(body->y);
    int32_t velocity_x = body->velocity_x;
    int32_t velocity_y = body->velocity_y;
    uint8_t axes = 0;

    for (size_t i = 0; i < course->wall_count; ++i) {
        if ((course->walls[i].flags & NATIVE_COURSE_WALL_COLLIDABLE) == 0) {
            continue;
        }
        axes |= proxy_box_axes(&course->walls[i], &boxes[i],
                               x_word, y_word, velocity_x, velocity_y);
    }
    if ((axes & NATIVE_COURSE_BARRIER_AXIS_X) != 0) {
        body->x = body->body_start_x;
        body->velocity_x = wrapped_negate(body->velocity_x);
    }
    if ((axes & NATIVE_COURSE_BARRIER_AXIS_Y) != 0) {
        body->y = body->body_start_y;
        body->velocity_y = wrapped_negate(body->velocity_y);
    }
    return axes;
}

NativeArcadeBarrierStatus native_arcade_barrier_resolve(
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeBarrierBody *body,
    NativeArcadeBarrierResult *result)
{
    NativeCourseArcadeSupportEvidence evidence;
    NativeArcadeBarrierResult candidate = {0};
    const NativeCourseAsset *course;

    if (provider == NULL || body == NULL || result == NULL) {
        return NATIVE_ARCADE_BARRIER_INVALID_ARGUMENT;
    }
    if (!provider_matches_course(provider)) {
        return NATIVE_ARCADE_BARRIER_INVALID_PROVIDER;
    }
    course = provider->course;
    if (overlay == NULL || overlay->lookup == NULL ||
        overlay->validate_current == NULL ||
        !overlay->validate_current(overlay, course)) {
        return NATIVE_ARCADE_BARRIER_OVERLAY_NOT_CURRENT;
    }
    if (!native_course_arcade_support_evidence(
            course, overlay,
            signed_high_word(body->x), signed_high_word(body->y),
            signed_high_word(body->body_start_x),
            signed_high_word(body->body_start_y),
            signed_high_word(body->z), &evidence)) {
        return NATIVE_ARCADE_BARRIER_UNRESOLVED_TERRAIN;
    }

    candidate.body = *body;
    candidate.terrain_restore_axes =
        resolve_terrain(&candidate.body, &evidence);
    if (provider->proxy_walls) {
        candidate.proxy_restore_axes =
            resolve_proxy_walls(course, &candidate.body);
    }
    candidate.restore_axes = candidate.terrain_restore_axes |
                             candidate.proxy_restore_axes;
    candidate.grid_dirty = candidate.restore_axes != 0;
    *result = candidate;
    return NATIVE_ARCADE_BARRIER_OK;
}
