#include "native_arcade_barrier_private.h"

#include <limits.h>

enum {
    RAW_ZERO_FOOTPRINT_Q19 = INT32_C(4) << 16,
    RAW_ZERO_CLEARANCE_Q16 = INT32_C(4) << 16,
    RAW_ZERO_CELL_Q19 = INT32_C(1) << 19,
};

typedef struct RawZeroCell {
    const NativeCourseCell *cell;
    int32_t delta_q[4];
    int64_t height_q[4];
    uint8_t render_mask;
} RawZeroCell;

typedef enum RawZeroStatus {
    RAW_ZERO_OK = 0,
    RAW_ZERO_UNRESOLVED,
} RawZeroStatus;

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
                            NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
                            NATIVE_COURSE_FEATURE_RENDER_MASKS |
                            NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
                            NATIVE_COURSE_FEATURE_TERRAIN_RISERS |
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

static bool raw_zero_collision_cell(const NativeCourseAsset *course,
                                    const NativeCoursePatch *patch,
                                    uint32_t cell_index,
                                    const NativeCourseCell **cell_out)
{
    uint64_t global;
    const NativeCourseCell *cell;
    const NativeCourseType *type;

    if (cell_index >= patch->cell_count) return false;
    global = (uint64_t)patch->cell_offset + cell_index;
    if (global >= course->cell_count) return false;
    cell = &course->cells[global];
    if (cell->type_id == 0 || cell->type_id >= course->type_count ||
        cell->triangle_mask == 0) {
        return false;
    }
    type = &course->types[cell->type_id];
    if (type->id != cell->type_id ||
        (type->flags & NATIVE_COURSE_TYPE_TOP_COLLISION) == 0 ||
        (type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0) {
        return false;
    }
    *cell_out = cell;
    return true;
}

static bool raw_zero_cardinal_edge(const NativeCourseCell *cell,
                                   uint8_t mask, int side)
{
    mask &= UINT8_C(3);
    if (mask == 0) return false;
    if (mask == UINT8_C(3)) return true;
    if (cell->diagonal == 0) {
        return (side == 0 || side == 1)
                   ? (mask & UINT8_C(1)) != 0
                   : (mask & UINT8_C(2)) != 0;
    }
    return (side == 0 || side == 3)
               ? (mask & UINT8_C(1)) != 0
               : (mask & UINT8_C(2)) != 0;
}

static RawZeroStatus raw_zero_load_cell(
    const NativeCourseAsset *course, const NativeCoursePatch *patch,
    const NativeCoursePatchExtension *patch_extension,
    const NativeCourseCornerOverlay *overlay, uint32_t cell_index,
    RawZeroCell *loaded)
{
    static const uint8_t triangle_corners[2][2][3] = {
        {{0, 1, 3}, {0, 3, 2}},
        {{0, 1, 2}, {1, 3, 2}},
    };
    const NativeCourseExtension *extension = course->extension;
    uint64_t global_cell = (uint64_t)patch->cell_offset + cell_index;
    uint8_t mask;

    if (!raw_zero_collision_cell(course, patch, cell_index,
                                 &loaded->cell)) {
        return RAW_ZERO_UNRESOLVED;
    }
    mask = loaded->cell->triangle_mask;
    if ((course->required_features &
         NATIVE_COURSE_FEATURE_RENDER_MASKS) != 0) {
        if (extension == NULL || extension->render_triangle_masks == NULL ||
            global_cell >= extension->render_triangle_mask_count) {
            return RAW_ZERO_UNRESOLVED;
        }
        mask = extension->render_triangle_masks[global_cell];
    }
    for (uint8_t corner = 0; corner < UINT8_C(4); ++corner) {
        uint64_t local = (uint64_t)cell_index * UINT64_C(4) + corner;
        uint64_t global = (uint64_t)patch->corner_height_offset + local;
        int32_t delta_q = 0;
        NativeCourseCornerOverlayResult overlay_result = overlay->lookup(
            overlay->context, patch->id, cell_index, corner, &delta_q);
        if (overlay_result == NATIVE_COURSE_CORNER_UNRESOLVED ||
            (overlay_result != NATIVE_COURSE_CORNER_UNBOUND &&
             overlay_result != NATIVE_COURSE_CORNER_VALUE)) {
            return RAW_ZERO_UNRESOLVED;
        }
        if (overlay_result == NATIVE_COURSE_CORNER_UNBOUND) {
            if (extension == NULL ||
                extension->cell_corner_deltas_q32 == NULL ||
                local >= patch->corner_height_count ||
                global >= extension->cell_corner_delta_q32_count) {
                return RAW_ZERO_UNRESOLVED;
            }
            delta_q = extension->cell_corner_deltas_q32[global];
        }
        loaded->delta_q[corner] = delta_q;
        loaded->height_q[corner] =
            (int64_t)patch->origin_z_q + (int64_t)delta_q;
    }

    if ((course->required_features &
         NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0) {
        for (uint8_t triangle = 0; triangle < UINT8_C(2); ++triangle) {
            uint8_t bit = (uint8_t)(UINT8_C(1) << triangle);
            if ((mask & bit) == 0) continue;
            for (uint8_t vertex = 0; vertex < UINT8_C(3); ++vertex) {
                uint8_t corner = triangle_corners[loaded->cell->diagonal]
                                                 [triangle][vertex];
                if (loaded->delta_q[corner] ==
                    patch_extension->zero_sentinel_delta_q) {
                    mask &= (uint8_t)~bit;
                    break;
                }
            }
        }
    }
    loaded->render_mask = mask;
    return RAW_ZERO_OK;
}

static bool raw_zero_is_physical(
    const RawZeroCell *cell,
    const NativeCoursePatchExtension *patch_extension)
{
    if (cell->render_mask != 0) return false;
    for (uint8_t corner = 0; corner < UINT8_C(4); ++corner) {
        if (cell->delta_q[corner] !=
            patch_extension->zero_sentinel_delta_q) {
            return false;
        }
    }
    return true;
}

static int64_t floor_divide_q19(int64_t value)
{
    if (value >= 0) return value / RAW_ZERO_CELL_Q19;
    return -((-value + RAW_ZERO_CELL_Q19 - 1) / RAW_ZERO_CELL_Q19);
}

static bool raw_zero_face_hits(
    const RawZeroCell *high, const RawZeroCell *low,
    int side, int32_t column, int32_t row,
    const NativeArcadeBarrierBody *body)
{
    static const uint8_t high_a[4] = {0, 1, 3, 2};
    static const uint8_t high_b[4] = {1, 3, 2, 0};
    static const uint8_t low_a[4] = {2, 0, 1, 3};
    static const uint8_t low_b[4] = {3, 2, 0, 1};
    static const uint8_t tangent_min_corner[4] = {0, 1, 2, 0};
    static const uint8_t tangent_max_corner[4] = {1, 3, 3, 2};
    int64_t min_x = (int64_t)column * RAW_ZERO_CELL_Q19;
    int64_t min_y = (int64_t)row * RAW_ZERO_CELL_Q19;
    int64_t max_x = min_x + RAW_ZERO_CELL_Q19;
    int64_t max_y = min_y + RAW_ZERO_CELL_Q19;
    int64_t plane;
    int64_t normal_distance;
    int64_t tangent;
    int64_t tangent_min;
    int64_t tangent_max;
    int64_t local;
    int64_t edge_num64;
    int64_t contact_clearance_num64;
    int64_t z_min;
    int64_t z_max;
    bool inward;

    if (high->height_q[high_a[side]] - low->height_q[low_a[side]] <
            NATIVE_COURSE_ARCADE_RISER_MIN_Q ||
        high->height_q[high_b[side]] - low->height_q[low_b[side]] <
            NATIVE_COURSE_ARCADE_RISER_MIN_Q) {
        return false;
    }

    if (side == 0) {
        plane = min_y;
        normal_distance = plane - body->y;
        tangent = body->x;
        tangent_min = min_x;
        tangent_max = max_x;
        inward = body->velocity_y > 0;
    } else if (side == 1) {
        plane = max_x;
        normal_distance = body->x - plane;
        tangent = body->y;
        tangent_min = min_y;
        tangent_max = max_y;
        inward = body->velocity_x < 0;
    } else if (side == 2) {
        plane = max_y;
        normal_distance = body->y - plane;
        tangent = body->x;
        tangent_min = min_x;
        tangent_max = max_x;
        inward = body->velocity_y < 0;
    } else {
        plane = min_x;
        normal_distance = plane - body->x;
        tangent = body->y;
        tangent_min = min_y;
        tangent_max = max_y;
        inward = body->velocity_x > 0;
    }
    if (normal_distance < 0 ||
        normal_distance >= RAW_ZERO_FOOTPRINT_Q19 ||
        tangent <= tangent_min - RAW_ZERO_FOOTPRINT_Q19 ||
        tangent >= tangent_max + RAW_ZERO_FOOTPRINT_Q19 || !inward) {
        return false;
    }

    local = tangent - tangent_min;
    if (local < 0) local = 0;
    if (local > RAW_ZERO_CELL_Q19) local = RAW_ZERO_CELL_Q19;
    z_min = high->height_q[tangent_min_corner[side]];
    z_max = high->height_q[tangent_max_corner[side]];
    /*
     * edge_num64 is the interpolated high edge in Q16, multiplied by 64.
     * 8192 Q16 units/course-Q and 524288 Q19 units/cell cancel to one
     * in the interpolation term, avoiding division and all float rounding.
     */
    edge_num64 = INT64_C(0x40000000) * INT64_C(64) +
                 z_min * INT64_C(524288) + (z_max - z_min) * local;
    contact_clearance_num64 =
        ((int64_t)body->z + RAW_ZERO_CLEARANCE_Q16) * INT64_C(64);
    return edge_num64 >= contact_clearance_num64;
}

static RawZeroStatus resolve_raw_zero_sides(
    const NativeCourseAsset *course, const NativeCourseCornerOverlay *overlay,
    NativeArcadeBarrierBody *body,
    const NativeArcadeRawZeroSuppression *suppression,
    uint8_t *restore_axes)
{
    static const int8_t dc[4] = {0, 1, 0, -1};
    static const int8_t dr[4] = {-1, 0, 1, 0};
    static const uint8_t opposite[4] = {2, 3, 0, 1};
    const NativeCoursePatch *patch;
    const NativeCoursePatchExtension *patch_extension;
    int64_t first_column;
    int64_t last_column;
    int64_t first_row;
    int64_t last_row;
    uint8_t axes = 0;

    *restore_axes = 0;
    if ((course->required_features &
         NATIVE_COURSE_FEATURE_TERRAIN_RISERS) == 0) {
        return RAW_ZERO_OK;
    }
    if (course->patch_count != 1 || course->patches == NULL ||
        course->extension == NULL ||
        course->extension->patch_extensions == NULL ||
        course->extension->patch_extension_count != 1 ||
        !native_course_arcade_support_available(course)) {
        return RAW_ZERO_UNRESOLVED;
    }
    patch = &course->patches[0];
    patch_extension = &course->extension->patch_extensions[0];
    if ((course->required_features &
         (NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
          NATIVE_COURSE_FEATURE_ZERO_SENTINEL)) !=
            (NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
             NATIVE_COURSE_FEATURE_ZERO_SENTINEL) ||
        (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) == 0 ||
        patch->cell_size_q != NATIVE_COURSE_V1_CELL_SIZE_Q ||
        patch->origin_x_q != 0 || patch->origin_y_q != 0 ||
        (patch_extension->flags &
         NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) == 0) {
        return RAW_ZERO_UNRESOLVED;
    }

    first_column = floor_divide_q19(
        (int64_t)body->x - RAW_ZERO_FOOTPRINT_Q19);
    last_column = floor_divide_q19(
        (int64_t)body->x + RAW_ZERO_FOOTPRINT_Q19);
    first_row = floor_divide_q19(
        (int64_t)body->y - RAW_ZERO_FOOTPRINT_Q19);
    last_row = floor_divide_q19(
        (int64_t)body->y + RAW_ZERO_FOOTPRINT_Q19);
    if (first_column < 0) first_column = 0;
    if (first_row < 0) first_row = 0;
    if (last_column >= patch->columns) {
        last_column = (int64_t)patch->columns - 1;
    }
    if (last_row >= patch->rows) {
        last_row = (int64_t)patch->rows - 1;
    }
    if (first_column > last_column || first_row > last_row) {
        return RAW_ZERO_OK;
    }

    for (int64_t row = first_row; row <= last_row; ++row) {
        for (int64_t column = first_column; column <= last_column; ++column) {
            uint32_t cell_index = (uint32_t)row * patch->columns +
                                  (uint32_t)column;
            const NativeCourseCell *high_static;
            RawZeroCell high;
            if (!raw_zero_collision_cell(course, patch, cell_index,
                                         &high_static)) {
                continue;
            }
            (void)high_static;
            if (raw_zero_load_cell(course, patch, patch_extension, overlay,
                                   cell_index, &high) != RAW_ZERO_OK) {
                return RAW_ZERO_UNRESOLVED;
            }
            for (int side = 0; side < 4; ++side) {
                int64_t neighbor_column = column + dc[side];
                int64_t neighbor_row = row + dr[side];
                uint32_t neighbor_index;
                const NativeCourseCell *low_static;
                RawZeroCell low;
                if (suppression != NULL) {
                    bool suppressed = false;
                    for (uint8_t suppress_index = 0;
                         suppress_index < suppression->count;
                         ++suppress_index) {
                        const NativeArcadeRawZeroFace *face =
                            &suppression->face[suppress_index];
                        if (face->patch_id == patch->id &&
                            face->cell_index == cell_index &&
                            face->side == (uint8_t)side) {
                            suppressed = true;
                            break;
                        }
                    }
                    if (suppressed) continue;
                }
                if (!raw_zero_cardinal_edge(
                        high.cell, high.cell->triangle_mask, side) ||
                    !raw_zero_cardinal_edge(
                        high.cell, high.render_mask, side) ||
                    neighbor_column < 0 || neighbor_row < 0 ||
                    neighbor_column >= patch->columns ||
                    neighbor_row >= patch->rows) {
                    continue;
                }
                neighbor_index =
                    (uint32_t)neighbor_row * patch->columns +
                    (uint32_t)neighbor_column;
                if (!raw_zero_collision_cell(course, patch, neighbor_index,
                                             &low_static) ||
                    !raw_zero_cardinal_edge(
                        low_static, low_static->triangle_mask,
                        opposite[side])) {
                    continue;
                }
                if (raw_zero_load_cell(
                        course, patch, patch_extension, overlay,
                        neighbor_index, &low) != RAW_ZERO_OK) {
                    return RAW_ZERO_UNRESOLVED;
                }
                if (raw_zero_cardinal_edge(
                        low.cell, low.render_mask, opposite[side]) ||
                    !raw_zero_is_physical(&low, patch_extension) ||
                    !raw_zero_face_hits(
                        &high, &low, side, (int32_t)column, (int32_t)row,
                        body)) {
                    continue;
                }
                /*
                 * Match the authoritative row/column/side scan: a side
                 * restores immediately, so that coordinate and reversed
                 * velocity are the tangent/input seen by every later side.
                 */
                if (side == 1 || side == 3) {
                    body->x = body->body_start_x;
                    body->velocity_x = wrapped_negate(body->velocity_x);
                    axes |= NATIVE_COURSE_BARRIER_AXIS_X;
                } else {
                    body->y = body->body_start_y;
                    body->velocity_y = wrapped_negate(body->velocity_y);
                    axes |= NATIVE_COURSE_BARRIER_AXIS_Y;
                }
            }
        }
    }
    *restore_axes = axes;
    return RAW_ZERO_OK;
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

static NativeArcadeBarrierStatus validate_request(
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeBarrierBody *body,
    NativeArcadeBarrierResult *result,
    const NativeCourseAsset **course)
{
    if (provider == NULL || body == NULL || result == NULL) {
        return NATIVE_ARCADE_BARRIER_INVALID_ARGUMENT;
    }
    if (!provider_matches_course(provider)) {
        return NATIVE_ARCADE_BARRIER_INVALID_PROVIDER;
    }
    *course = provider->course;
    if (overlay == NULL || overlay->lookup == NULL ||
        overlay->validate_current == NULL ||
        !overlay->validate_current(overlay, *course)) {
        return NATIVE_ARCADE_BARRIER_OVERLAY_NOT_CURRENT;
    }
    return NATIVE_ARCADE_BARRIER_OK;
}

static NativeArcadeBarrierStatus resolve_physical_unchecked(
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeRawZeroSuppression *suppression,
    NativeArcadeBarrierResult *candidate)
{
    if (resolve_raw_zero_sides(
            course, overlay, &candidate->body,
            suppression,
            &candidate->raw_zero_restore_axes) != RAW_ZERO_OK) {
        return NATIVE_ARCADE_BARRIER_UNRESOLVED_TERRAIN;
    }
    if (course->course_id == NATIVE_COURSE_ID_PRACTICE) {
        candidate->proxy_restore_axes =
            resolve_proxy_walls(course, &candidate->body);
    }
    candidate->restore_axes = candidate->terrain_restore_axes |
                              candidate->raw_zero_restore_axes |
                              candidate->proxy_restore_axes;
    candidate->grid_dirty = candidate->restore_axes != 0;
    return NATIVE_ARCADE_BARRIER_OK;
}

NativeArcadeBarrierStatus
native_arcade_barrier_resolve_physical_after_terrain(
    const NativeArcadeBarrierProvider *provider,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeBarrierBody *body,
    const NativeArcadeRawZeroSuppression *suppression,
    NativeArcadeBarrierResult *result)
{
    NativeArcadeBarrierResult candidate = {0};
    const NativeCourseAsset *course = NULL;
    NativeArcadeBarrierStatus status;

    if (suppression != NULL) {
        if (suppression->count >
            NATIVE_ARCADE_RAW_ZERO_SUPPRESSION_MAX) {
            return NATIVE_ARCADE_BARRIER_INVALID_ARGUMENT;
        }
        for (uint8_t index = 0; index < suppression->count; ++index) {
            if (suppression->face[index].side >=
                NATIVE_ARCADE_RAW_ZERO_SIDE_COUNT) {
                return NATIVE_ARCADE_BARRIER_INVALID_ARGUMENT;
            }
        }
    }
    status = validate_request(provider, overlay, body, result, &course);
    if (status != NATIVE_ARCADE_BARRIER_OK) return status;
    candidate.body = *body;
    status = resolve_physical_unchecked(
        course, overlay, suppression, &candidate);
    if (status != NATIVE_ARCADE_BARRIER_OK) return status;
    *result = candidate;
    return NATIVE_ARCADE_BARRIER_OK;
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

    NativeArcadeBarrierStatus status = validate_request(
        provider, overlay, body, result, &course);
    if (status != NATIVE_ARCADE_BARRIER_OK) return status;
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
    status = resolve_physical_unchecked(course, overlay, NULL, &candidate);
    if (status != NATIVE_ARCADE_BARRIER_OK) return status;
    *result = candidate;
    return NATIVE_ARCADE_BARRIER_OK;
}
