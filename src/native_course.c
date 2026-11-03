#include "native_course.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <string.h>

static const double support_epsilon = 1.0e-9;
static const double maximum_walkable_slope = 1.5;

static void validation_result(NativeCourseValidationResult *result,
                              NativeCourseValidationCode code,
                              size_t index, size_t detail)
{
    if (result == NULL) return;
    result->code = code;
    result->index = index <= UINT32_MAX ? (uint32_t)index : UINT32_MAX;
    result->detail = detail <= UINT32_MAX ? (uint32_t)detail : UINT32_MAX;
}

static bool array_present(const void *pointer, size_t count)
{
    return (pointer != NULL) == (count != 0);
}

static bool range_present(uint32_t offset, uint32_t count, size_t total)
{
    uint64_t end = (uint64_t)offset + (uint64_t)count;
    return end <= (uint64_t)total;
}

static bool ranges_overlap(uint32_t a_offset, uint32_t a_count,
                           uint32_t b_offset, uint32_t b_count)
{
    uint64_t a_end = (uint64_t)a_offset + a_count;
    uint64_t b_end = (uint64_t)b_offset + b_count;
    return (uint64_t)a_offset < b_end && (uint64_t)b_offset < a_end;
}

static bool add_i32_i16(int32_t base, int16_t delta, int32_t *result)
{
    int64_t value = (int64_t)base + (int64_t)delta;
    if (value < INT32_MIN || value > INT32_MAX) return false;
    *result = (int32_t)value;
    return true;
}

static bool add_i32_i32(int32_t base, int32_t delta, int32_t *result)
{
    int64_t value = (int64_t)base + (int64_t)delta;
    if (value < INT32_MIN || value > INT32_MAX) return false;
    *result = (int32_t)value;
    return true;
}

static bool add_i32_u32(int32_t base, uint64_t delta, int32_t *result)
{
    int64_t value;
    if (delta > (uint64_t)INT64_MAX) return false;
    value = (int64_t)base + (int64_t)delta;
    if (value < INT32_MIN || value > INT32_MAX) return false;
    *result = (int32_t)value;
    return true;
}

double native_course_q_to_double(int32_t value_q)
{
    return (double)value_q / (double)NATIVE_COURSE_Q_ONE;
}

float native_course_q_to_float(int32_t value_q)
{
    return (float)value_q / (float)NATIVE_COURSE_Q_ONE;
}

bool native_course_double_to_q(double value, int32_t *value_q)
{
    double scaled;
    double rounded;
    if (value_q == NULL || !isfinite(value)) return false;
    scaled = value * (double)NATIVE_COURSE_Q_ONE;
    if (scaled < (double)INT32_MIN - 0.5 ||
        scaled > (double)INT32_MAX + 0.5) {
        return false;
    }
    rounded = scaled < 0 ? ceil(scaled - 0.5) : floor(scaled + 0.5);
    if (rounded < (double)INT32_MIN || rounded > (double)INT32_MAX) {
        return false;
    }
    *value_q = (int32_t)rounded;
    return true;
}

NativeFaceRef native_course_invalid_face_ref(void)
{
    NativeFaceRef result = {
        NATIVE_COURSE_INVALID_ID,
        NATIVE_COURSE_INVALID_ID,
        UINT16_MAX,
        UINT16_MAX,
    };
    return result;
}

bool native_course_face_ref_valid(NativeFaceRef ref)
{
    bool ordinary;
    bool derived_side;
    if (ref.patch_id == NATIVE_COURSE_INVALID_ID ||
        ref.cell_index == NATIVE_COURSE_INVALID_ID) {
        return false;
    }
    ordinary = ref.subindex <= 1 &&
               (ref.face_kind == NATIVE_COURSE_FACE_TOP ||
                ref.face_kind == NATIVE_COURSE_FACE_UNDERSIDE ||
                ref.face_kind == NATIVE_COURSE_FACE_EXPLICIT_WALL);
    derived_side = (ref.face_kind == NATIVE_COURSE_FACE_WALL_COLUMN ||
                    ref.face_kind == NATIVE_COURSE_FACE_TERRAIN_RISER) &&
                   ref.subindex < 8;
    return ordinary || derived_side;
}

int native_course_face_ref_compare(NativeFaceRef a, NativeFaceRef b)
{
    if (a.patch_id != b.patch_id) return a.patch_id < b.patch_id ? -1 : 1;
    if (a.cell_index != b.cell_index) {
        return a.cell_index < b.cell_index ? -1 : 1;
    }
    if (a.face_kind != b.face_kind) return a.face_kind < b.face_kind ? -1 : 1;
    if (a.subindex != b.subindex) return a.subindex < b.subindex ? -1 : 1;
    return 0;
}

static const NativeCoursePatch *find_patch(const NativeCourseAsset *asset,
                                            uint32_t patch_id,
                                            size_t *patch_index)
{
    if (asset == NULL || asset->patches == NULL) return NULL;
    for (size_t i = 0; i < asset->patch_count; ++i) {
        if (asset->patches[i].id == patch_id) {
            if (patch_index != NULL) *patch_index = i;
            return &asset->patches[i];
        }
    }
    return NULL;
}

static const NativeCourseType *find_type(const NativeCourseAsset *asset,
                                          uint16_t type_id)
{
    if (asset == NULL || asset->types == NULL || type_id >= asset->type_count) {
        return NULL;
    }
    if (asset->types[type_id].id != type_id) return NULL;
    return &asset->types[type_id];
}

static const NativeCourseWall *find_wall(const NativeCourseAsset *asset,
                                          uint32_t wall_id,
                                          size_t *wall_index)
{
    if (asset == NULL || asset->walls == NULL) return NULL;
    for (size_t i = 0; i < asset->wall_count; ++i) {
        if (asset->walls[i].id == wall_id) {
            if (wall_index != NULL) *wall_index = i;
            return &asset->walls[i];
        }
    }
    return NULL;
}

static bool patch_cell(const NativeCourseAsset *asset,
                       const NativeCoursePatch *patch, uint32_t cell_index,
                       const NativeCourseCell **cell)
{
    uint64_t global;
    if (asset == NULL || patch == NULL || cell == NULL ||
        cell_index >= patch->cell_count) {
        return false;
    }
    global = (uint64_t)patch->cell_offset + cell_index;
    if (global >= asset->cell_count) return false;
    *cell = &asset->cells[global];
    return true;
}

static bool patch_corner_delta_i32(const NativeCourseAsset *asset,
                                   const NativeCoursePatch *patch,
                                   uint32_t cell_index, int corner,
                                   int32_t *delta_q)
{
    const NativeCourseExtension *extension;
    uint64_t local;
    uint64_t global;
    if (asset == NULL || patch == NULL || delta_q == NULL ||
        corner < 0 || corner >= 4 || cell_index >= patch->cell_count ||
        (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) == 0) {
        return false;
    }
    extension = asset->extension;
    if (extension == NULL) return false;
    local = (uint64_t)cell_index * 4 + (uint64_t)corner;
    global = (uint64_t)patch->corner_height_offset + local;
    if (local >= patch->corner_height_count ||
        global >= extension->cell_corner_delta_q32_count) {
        return false;
    }
    *delta_q = extension->cell_corner_deltas_q32[global];
    return true;
}

static NativeCourseCornerOverlayResult overlay_corner_delta(
    const NativeCourseCornerOverlay *overlay, uint32_t patch_id,
    uint32_t cell_index, uint8_t corner_index, int32_t *delta_q)
{
    if (overlay == NULL || overlay->lookup == NULL) {
        return NATIVE_COURSE_CORNER_UNBOUND;
    }
    return overlay->lookup(overlay->context, patch_id, cell_index,
                           corner_index, delta_q);
}

uint8_t native_course_effective_render_mask_with_overlay(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, const NativeCourseCornerOverlay *overlay)
{
    const NativeCourseCell *cell;
    const NativeCourseExtension *extension;
    size_t patch_index;
    uint8_t mask;
    if (asset == NULL || patch == NULL ||
        find_patch(asset, patch->id, &patch_index) != patch ||
        !patch_cell(asset, patch, cell_index, &cell)) {
        return 0;
    }
    mask = cell->triangle_mask;
    extension = asset->extension;
    if ((asset->required_features & NATIVE_COURSE_FEATURE_RENDER_MASKS) != 0) {
        uint64_t global = (uint64_t)patch->cell_offset + cell_index;
        if (extension == NULL ||
            global >= extension->render_triangle_mask_count) {
            return 0;
        }
        mask = extension->render_triangle_masks[global];
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0 &&
        extension != NULL &&
        extension->patch_extensions != NULL) {
        if (patch_index < extension->patch_extension_count) {
            const NativeCoursePatchExtension *patch_extension =
                &extension->patch_extensions[patch_index];
            if ((patch_extension->flags &
                 NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) != 0) {
                static const int diagonal_indices[2][2][3] = {
                    {{0, 1, 3}, {0, 3, 2}},
                    {{0, 1, 2}, {1, 3, 2}},
                };
                for (int sub = 0; sub < 2; ++sub) {
                    if ((mask & (uint8_t)(1u << sub)) == 0) continue;
                    for (int vertex = 0; vertex < 3; ++vertex) {
                        int32_t delta_q;
                        int corner = diagonal_indices[cell->diagonal][sub][vertex];
                        NativeCourseCornerOverlayResult overlay_result =
                            overlay_corner_delta(overlay, patch->id,
                                                 cell_index, (uint8_t)corner,
                                                 &delta_q);
                        if (overlay_result == NATIVE_COURSE_CORNER_UNRESOLVED ||
                            (overlay_result == NATIVE_COURSE_CORNER_UNBOUND &&
                             !patch_corner_delta_i32(asset, patch, cell_index,
                                                     corner, &delta_q)) ||
                            delta_q == patch_extension->zero_sentinel_delta_q) {
                            mask &= (uint8_t)~(1u << sub);
                            break;
                        }
                    }
                }
            }
        }
    }
    return mask;
}

uint8_t native_course_effective_render_mask(const NativeCourseAsset *asset,
                                            const NativeCoursePatch *patch,
                                            uint32_t cell_index)
{
    return native_course_effective_render_mask_with_overlay(
        asset, patch, cell_index, NULL);
}

bool native_course_patch_requires_authored_fascia(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch)
{
    const NativeCourseExtension *extension;
    size_t patch_index;
    if (asset == NULL || patch == NULL ||
        (asset->required_features &
         NATIVE_COURSE_FEATURE_ZERO_SENTINEL) == 0 ||
        find_patch(asset, patch->id, &patch_index) != patch) {
        return false;
    }
    extension = asset->extension;
    return extension != NULL && extension->patch_extensions != NULL &&
           patch_index < extension->patch_extension_count &&
           (extension->patch_extensions[patch_index].flags &
            NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) != 0;
}

bool native_course_face_is_visible_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeFaceRef ref)
{
    const NativeCoursePatch *patch;
    NativeCourseFace face;
    if (!native_course_face_from_ref_with_overlay(asset, overlay, ref, &face)) {
        return false;
    }
    if (ref.face_kind == NATIVE_COURSE_FACE_EXPLICIT_WALL) return true;
    if (ref.face_kind != NATIVE_COURSE_FACE_TOP &&
        ref.face_kind != NATIVE_COURSE_FACE_UNDERSIDE) {
        return false;
    }
    patch = find_patch(asset, ref.patch_id, NULL);
    return patch != NULL &&
           (native_course_effective_render_mask_with_overlay(
                asset, patch, ref.cell_index, overlay) &
            (uint8_t)(1u << ref.subindex)) != 0;
}

bool native_course_face_is_visible(const NativeCourseAsset *asset,
                                   NativeFaceRef ref)
{
    return native_course_face_is_visible_with_overlay(asset, NULL, ref);
}

static bool patch_height(const NativeCourseAsset *asset,
                         const NativeCoursePatch *patch, uint32_t local_index,
                         int32_t *height_q)
{
    uint64_t global;
    if (asset == NULL || patch == NULL || height_q == NULL ||
        local_index >= patch->height_count) {
        return false;
    }
    global = (uint64_t)patch->height_offset + local_index;
    if (global >= asset->height_delta_count) return false;
    return add_i32_i16(patch->origin_z_q, asset->height_deltas_q[global],
                       height_q);
}

static bool patch_cell_heights_with_overlay(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, const NativeCourseCornerOverlay *overlay,
    int32_t heights_q[4])
{
    uint32_t column;
    uint32_t row;
    uint32_t stride;
    uint32_t first;
    if (asset == NULL || patch == NULL || heights_q == NULL ||
        cell_index >= patch->cell_count) {
        return false;
    }
    if ((patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0) {
        for (int i = 0; i < 4; ++i) {
            int32_t delta_q;
            NativeCourseCornerOverlayResult overlay_result =
                overlay_corner_delta(overlay, patch->id, cell_index,
                                     (uint8_t)i, &delta_q);
            if (overlay_result == NATIVE_COURSE_CORNER_UNRESOLVED ||
                (overlay_result == NATIVE_COURSE_CORNER_UNBOUND &&
                 !patch_corner_delta_i32(asset, patch, cell_index, i,
                                         &delta_q)) ||
                !add_i32_i32(patch->origin_z_q, delta_q,
                             &heights_q[i])) {
                return false;
            }
        }
        return true;
    }
    if ((patch->flags & (NATIVE_COURSE_PATCH_CELL_CORNERS |
                         NATIVE_COURSE_PATCH_CELL_CORNERS_I32)) != 0) {
        uint64_t local = (uint64_t)cell_index * 4;
        uint64_t global = (uint64_t)patch->corner_height_offset + local;
        if (local + 4 > patch->corner_height_count ||
            global + 4 > asset->cell_corner_delta_count) {
            return false;
        }
        for (int i = 0; i < 4; ++i) {
            int32_t delta_q;
            NativeCourseCornerOverlayResult overlay_result =
                overlay_corner_delta(overlay, patch->id, cell_index,
                                     (uint8_t)i, &delta_q);
            if (overlay_result == NATIVE_COURSE_CORNER_UNRESOLVED) {
                return false;
            }
            if (overlay_result == NATIVE_COURSE_CORNER_UNBOUND) {
                delta_q = asset->cell_corner_deltas_q[global + (uint64_t)i];
            }
            if (
                !add_i32_i32(patch->origin_z_q, delta_q, &heights_q[i])) {
                return false;
            }
        }
        return true;
    }
    column = cell_index % patch->columns;
    row = cell_index / patch->columns;
    if (row >= patch->rows) return false;
    stride = (uint32_t)patch->columns + 1;
    first = row * stride + column;
    {
        const uint32_t indices[4] = {
            first, first + 1, first + stride, first + stride + 1,
        };
        for (int i = 0; i < 4; ++i) {
            if (!patch_height(asset, patch, indices[i], &heights_q[i])) {
                return false;
            }
        }
    }
    return true;
}

static bool patch_cell_heights(const NativeCourseAsset *asset,
                               const NativeCoursePatch *patch,
                               uint32_t cell_index,
                               int32_t heights_q[4])
{
    return patch_cell_heights_with_overlay(asset, patch, cell_index, NULL,
                                           heights_q);
}

static uint32_t face_flags_for(const NativeCourseType *type,
                               const NativeCourseCell *cell)
{
    uint32_t flags = 0;
    if ((type->flags & NATIVE_COURSE_TYPE_TOP_COLLISION) != 0) {
        flags |= NATIVE_COURSE_FACE_COLLIDABLE;
    }
    if ((type->flags & (NATIVE_COURSE_TYPE_LETHAL_ACID |
                        NATIVE_COURSE_TYPE_FALL_RESET)) != 0) {
        flags |= NATIVE_COURSE_FACE_LETHAL;
    }
    if ((type->flags & NATIVE_COURSE_TYPE_GOAL) != 0) {
        flags |= NATIVE_COURSE_FACE_GOAL;
    }
    if ((cell->flags & NATIVE_COURSE_CELL_CHECKPOINT_SAFE) != 0) {
        flags |= NATIVE_COURSE_FACE_CHECKPOINT;
    }
    return flags;
}

static bool top_face_with_overlay(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, uint16_t subindex,
    const NativeCourseCornerOverlay *overlay, NativeCourseFace *face)
{
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    NativeCoursePointQ corners[4];
    uint32_t column;
    uint32_t row;
    int32_t heights_q[4];
    int indices[3];
    int32_t x0;
    int32_t x1;
    int32_t y0;
    int32_t y1;
    int32_t wall_height = 0;

    if (face == NULL || subindex > 1 ||
        !patch_cell(asset, patch, cell_index, &cell) ||
        (cell->triangle_mask & (uint8_t)(1u << subindex)) == 0) {
        return false;
    }
    type = find_type(asset, cell->type_id);
    if (type == NULL || cell->type_id == 0 ||
        (type->flags & (NATIVE_COURSE_TYPE_RENDER_TOP |
                        NATIVE_COURSE_TYPE_TOP_COLLISION)) == 0) {
        return false;
    }
    if ((type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0) {
        wall_height = type->wall_height_q;
    }

    column = cell_index % patch->columns;
    row = cell_index / patch->columns;
    if (row >= patch->rows) return false;
    if (!add_i32_u32(patch->origin_x_q,
                     (uint64_t)column * patch->cell_size_q, &x0) ||
        !add_i32_u32(patch->origin_x_q,
                     (uint64_t)(column + 1) * patch->cell_size_q, &x1) ||
        !add_i32_u32(patch->origin_y_q,
                     (uint64_t)row * patch->cell_size_q, &y0) ||
        !add_i32_u32(patch->origin_y_q,
                     (uint64_t)(row + 1) * patch->cell_size_q, &y1)) {
        return false;
    }
    corners[0].x = x0; corners[0].y = y0;
    corners[1].x = x1; corners[1].y = y0;
    corners[2].x = x0; corners[2].y = y1;
    corners[3].x = x1; corners[3].y = y1;
    if (!patch_cell_heights_with_overlay(asset, patch, cell_index, overlay,
                                         heights_q)) {
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        int64_t raised;
        raised = (int64_t)heights_q[i] + wall_height;
        if (raised < INT32_MIN || raised > INT32_MAX) return false;
        corners[i].z = (int32_t)raised;
    }

    if (cell->diagonal == 0) {
        if (subindex == 0) {
            indices[0] = 0; indices[1] = 1; indices[2] = 3;
        } else {
            indices[0] = 0; indices[1] = 3; indices[2] = 2;
        }
    } else {
        if (subindex == 0) {
            indices[0] = 0; indices[1] = 1; indices[2] = 2;
        } else {
            indices[0] = 1; indices[1] = 3; indices[2] = 2;
        }
    }

    memset(face, 0, sizeof(*face));
    face->ref = (NativeFaceRef){patch->id, cell_index,
                                NATIVE_COURSE_FACE_TOP, subindex};
    for (int i = 0; i < 3; ++i) face->vertices_q[i] = corners[indices[i]];
    face->region_id = cell->region_id;
    face->type_id = cell->type_id;
    face->cell_flags = cell->flags;
    face->flags = face_flags_for(type, cell);
    return true;
}

static bool top_face(const NativeCourseAsset *asset,
                     const NativeCoursePatch *patch, uint32_t cell_index,
                     uint16_t subindex, NativeCourseFace *face)
{
    return top_face_with_overlay(asset, patch, cell_index, subindex, NULL,
                                 face);
}

static bool underside_face_with_overlay(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, uint16_t subindex,
    const NativeCourseCornerOverlay *overlay, NativeCourseFace *face)
{
    NativeCourseFace top;
    NativeCoursePointQ swap;
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    if (patch == NULL || face == NULL || patch->deck_thickness_q == 0 ||
        (patch->flags & NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) == 0 ||
        !patch_cell(asset, patch, cell_index, &cell)) {
        return false;
    }
    type = find_type(asset, cell->type_id);
    if (type == NULL ||
        (type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0 ||
        !top_face_with_overlay(asset, patch, cell_index, subindex, overlay,
                               &top)) {
        return false;
    }
    *face = top;
    face->ref.face_kind = NATIVE_COURSE_FACE_UNDERSIDE;
    for (int i = 0; i < 3; ++i) {
        int64_t z = (int64_t)face->vertices_q[i].z - patch->deck_thickness_q;
        if (z < INT32_MIN || z > INT32_MAX) return false;
        face->vertices_q[i].z = (int32_t)z;
    }
    swap = face->vertices_q[1];
    face->vertices_q[1] = face->vertices_q[2];
    face->vertices_q[2] = swap;
    face->flags = NATIVE_COURSE_FACE_COLLIDABLE;
    return true;
}

static bool cell_is_collision_wall_column(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index)
{
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    if (!patch_cell(asset, patch, cell_index, &cell) ||
        cell->type_id == 0 || cell->triangle_mask == 0) {
        return false;
    }
    type = find_type(asset, cell->type_id);
    return type != NULL &&
           (type->flags & (NATIVE_COURSE_TYPE_WALL_COLUMN |
                           NATIVE_COURSE_TYPE_WALL_COLLISION)) ==
               (NATIVE_COURSE_TYPE_WALL_COLUMN |
                NATIVE_COURSE_TYPE_WALL_COLLISION);
}

/* Cardinal side order matches the renderer contract: South, East, North, West. */
static bool cell_has_collision_cardinal_edge(const NativeCourseAsset *asset,
                                             const NativeCourseCell *cell,
                                             int side)
{
    const NativeCourseType *type;
    uint8_t mask;
    if (asset == NULL || cell == NULL || cell->type_id == 0 ||
        side < 0 || side > 3) {
        return false;
    }
    type = find_type(asset, cell->type_id);
    if (type == NULL ||
        (type->flags & NATIVE_COURSE_TYPE_TOP_COLLISION) == 0) {
        return false;
    }
    mask = cell->triangle_mask & 3u;
    if (mask == 0) return false;
    if (mask == 3u) return true;
    if (cell->diagonal == 0) {
        if (side == 0 || side == 1) return (mask & 1u) != 0;
        return (mask & 2u) != 0;
    }
    if (side == 0 || side == 3) return (mask & 1u) != 0;
    return (mask & 2u) != 0;
}

static bool cell_has_visible_cardinal_edge(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, const NativeCourseCell *cell,
    const NativeCourseCornerOverlay *overlay, int side)
{
    uint8_t mask;
    if (asset == NULL || patch == NULL || cell == NULL ||
        side < 0 || side > 3) {
        return false;
    }
    mask = native_course_effective_render_mask_with_overlay(
        asset, patch, cell_index, overlay);
    if (mask == 0) return false;
    if (mask == 3u) return true;
    if (cell->diagonal == 0) {
        if (side == 0 || side == 1) return (mask & 1u) != 0;
        return (mask & 2u) != 0;
    }
    if (side == 0 || side == 3) return (mask & 1u) != 0;
    return (mask & 2u) != 0;
}

static bool cell_corners_q_with_overlay(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, const NativeCourseCornerOverlay *overlay,
    NativeCoursePointQ base[4], NativeCoursePointQ top[4],
    const NativeCourseCell **out_cell, const NativeCourseType **out_type)
{
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    int32_t heights_q[4];
    int32_t x0;
    int32_t x1;
    int32_t y0;
    int32_t y1;
    int32_t raise = 0;
    uint32_t column;
    uint32_t row;
    if (asset == NULL || patch == NULL || base == NULL || top == NULL ||
        cell_index >= patch->cell_count ||
        !patch_cell(asset, patch, cell_index, &cell) ||
        cell->type_id == 0 || cell->triangle_mask == 0) {
        return false;
    }
    type = find_type(asset, cell->type_id);
    if (type == NULL ||
        !patch_cell_heights_with_overlay(asset, patch, cell_index, overlay,
                                         heights_q)) {
        return false;
    }
    if ((type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0) {
        raise = type->wall_height_q;
    }
    column = cell_index % patch->columns;
    row = cell_index / patch->columns;
    if (row >= patch->rows ||
        !add_i32_u32(patch->origin_x_q,
                     (uint64_t)column * patch->cell_size_q, &x0) ||
        !add_i32_u32(patch->origin_x_q,
                     (uint64_t)(column + 1) * patch->cell_size_q, &x1) ||
        !add_i32_u32(patch->origin_y_q,
                     (uint64_t)row * patch->cell_size_q, &y0) ||
        !add_i32_u32(patch->origin_y_q,
                     (uint64_t)(row + 1) * patch->cell_size_q, &y1)) {
        return false;
    }
    base[0] = (NativeCoursePointQ){x0, y0, heights_q[0]};
    base[1] = (NativeCoursePointQ){x1, y0, heights_q[1]};
    base[2] = (NativeCoursePointQ){x0, y1, heights_q[2]};
    base[3] = (NativeCoursePointQ){x1, y1, heights_q[3]};
    for (int i = 0; i < 4; ++i) {
        int64_t raised = (int64_t)base[i].z + raise;
        if (raised < INT32_MIN || raised > INT32_MAX) return false;
        top[i] = base[i];
        top[i].z = (int32_t)raised;
    }
    if (out_cell != NULL) *out_cell = cell;
    if (out_type != NULL) *out_type = type;
    return true;
}

static bool wall_column_face_with_overlay_internal(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, uint16_t subindex,
    const NativeCourseCornerOverlay *overlay, NativeCourseFace *face)
{
    static const int dc[4] = {0, 1, 0, -1};
    static const int dr[4] = {-1, 0, 1, 0};
    static const int opposite[4] = {2, 3, 0, 1};
    static const int corner_a[4] = {0, 1, 3, 2};
    static const int corner_b[4] = {1, 3, 2, 0};
    static const int neighbor_a[4] = {2, 0, 1, 3};
    static const int neighbor_b[4] = {3, 2, 0, 1};
    NativeCoursePointQ base[4];
    NativeCoursePointQ top[4];
    NativeCoursePointQ neighbor_base[4];
    NativeCoursePointQ neighbor_top[4];
    NativeCoursePointQ top_a;
    NativeCoursePointQ top_b;
    NativeCoursePointQ bottom_a;
    NativeCoursePointQ bottom_b;
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    uint32_t column;
    uint32_t row;
    int side;
    int triangle;
    int ncolumn;
    int nrow;
    bool neighbor_shared = false;

    if (asset == NULL || patch == NULL || face == NULL || subindex >= 8 ||
        !cell_is_collision_wall_column(asset, patch, cell_index) ||
        !cell_corners_q_with_overlay(asset, patch, cell_index, overlay,
                                     base, top, &cell, &type)) {
        return false;
    }
    side = subindex / 2;
    triangle = subindex & 1;
    if (!cell_has_collision_cardinal_edge(asset, cell, side)) return false;
    column = cell_index % patch->columns;
    row = cell_index / patch->columns;
    if (row >= patch->rows) return false;
    ncolumn = (int)column + dc[side];
    nrow = (int)row + dr[side];
    if (ncolumn >= 0 && ncolumn < (int)patch->columns &&
        nrow >= 0 && nrow < (int)patch->rows) {
        const NativeCourseCell *neighbor_cell;
        const NativeCourseType *neighbor_type;
        uint32_t neighbor_index =
            (uint32_t)nrow * patch->columns + (uint32_t)ncolumn;
        if (cell_corners_q_with_overlay(asset, patch, neighbor_index, overlay,
                                        neighbor_base, neighbor_top,
                                        &neighbor_cell, &neighbor_type) &&
            (neighbor_type->flags & NATIVE_COURSE_TYPE_TOP_COLLISION) != 0 &&
            cell_has_collision_cardinal_edge(asset, neighbor_cell,
                                             opposite[side])) {
            neighbor_shared = true;
        }
    }

    top_a = top[corner_a[side]];
    top_b = top[corner_b[side]];
    bottom_a = top_a;
    bottom_b = top_b;
    if (neighbor_shared) {
        if (neighbor_top[neighbor_a[side]].z < bottom_a.z) {
            bottom_a.z = neighbor_top[neighbor_a[side]].z;
        }
        if (neighbor_top[neighbor_b[side]].z < bottom_b.z) {
            bottom_b.z = neighbor_top[neighbor_b[side]].z;
        }
    } else {
        bottom_a.z = base[corner_a[side]].z;
        bottom_b.z = base[corner_b[side]].z;
    }

    /* Every positive authored Q interval is collision geometry. */
    if ((int64_t)top_a.z - bottom_a.z <= 0 &&
        (int64_t)top_b.z - bottom_b.z <= 0) {
        return false;
    }
    memset(face, 0, sizeof(*face));
    face->ref = (NativeFaceRef){patch->id, cell_index,
                                NATIVE_COURSE_FACE_WALL_COLUMN,
                                subindex};
    if (triangle == 0) {
        face->vertices_q[0] = top_a;
        face->vertices_q[1] = bottom_a;
        face->vertices_q[2] = bottom_b;
    } else {
        face->vertices_q[0] = top_a;
        face->vertices_q[1] = bottom_b;
        face->vertices_q[2] = top_b;
    }
    face->region_id = cell->region_id;
    face->type_id = cell->type_id;
    face->cell_flags = cell->flags;
    face->flags = NATIVE_COURSE_FACE_COLLIDABLE;
    return true;
}

static bool wall_column_face(const NativeCourseAsset *asset,
                             const NativeCoursePatch *patch,
                             uint32_t cell_index, uint16_t subindex,
                             NativeCourseFace *face)
{
    return wall_column_face_with_overlay_internal(
        asset, patch, cell_index, subindex, NULL, face);
}

static bool cell_is_collision_terrain(const NativeCourseAsset *asset,
                                      const NativeCoursePatch *patch,
                                      uint32_t cell_index)
{
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    if (asset == NULL ||
        (asset->required_features &
         NATIVE_COURSE_FEATURE_TERRAIN_RISERS) == 0 ||
        !patch_cell(asset, patch, cell_index, &cell) ||
        cell->type_id == 0 || cell->triangle_mask == 0) {
        return false;
    }
    type = find_type(asset, cell->type_id);
    return type != NULL &&
           (type->flags & NATIVE_COURSE_TYPE_TOP_COLLISION) != 0 &&
           (type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) == 0;
}

static bool cell_is_physical_zero_terrain(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, const NativeCourseCornerOverlay *overlay)
{
    const NativeCourseExtension *extension;
    const NativeCoursePatchExtension *patch_extension;
    size_t patch_index;

    if (!cell_is_collision_terrain(asset, patch, cell_index) ||
        (asset->required_features &
         NATIVE_COURSE_FEATURE_ZERO_SENTINEL) == 0 ||
        (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) == 0 ||
        find_patch(asset, patch->id, &patch_index) != patch) {
        return false;
    }
    extension = asset->extension;
    if (extension == NULL || extension->patch_extensions == NULL ||
        patch_index >= extension->patch_extension_count) {
        return false;
    }
    patch_extension = &extension->patch_extensions[patch_index];
    if ((patch_extension->flags &
         NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) == 0) {
        return false;
    }
    for (uint8_t corner = 0; corner < 4; ++corner) {
        int32_t delta_q;
        NativeCourseCornerOverlayResult overlay_result =
            overlay_corner_delta(overlay, patch->id, cell_index,
                                 corner, &delta_q);
        if (overlay_result == NATIVE_COURSE_CORNER_UNRESOLVED ||
            (overlay_result == NATIVE_COURSE_CORNER_UNBOUND &&
             !patch_corner_delta_i32(asset, patch, cell_index,
                                     corner, &delta_q)) ||
            delta_q != patch_extension->zero_sentinel_delta_q) {
            return false;
        }
    }
    return native_course_effective_render_mask_with_overlay(
               asset, patch, cell_index, overlay) == 0;
}

static bool terrain_riser_face_with_overlay_internal(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, uint16_t subindex,
    const NativeCourseCornerOverlay *overlay,
    bool allow_physical_zero_neighbor,
    bool *physical_zero_neighbor, NativeCourseFace *face)
{
    static const int dc[4] = {0, 1, 0, -1};
    static const int dr[4] = {-1, 0, 1, 0};
    static const int opposite[4] = {2, 3, 0, 1};
    static const int corner_a[4] = {0, 1, 3, 2};
    static const int corner_b[4] = {1, 3, 2, 0};
    static const int neighbor_a[4] = {2, 0, 1, 3};
    static const int neighbor_b[4] = {3, 2, 0, 1};
    NativeCoursePointQ base[4];
    NativeCoursePointQ top[4];
    NativeCoursePointQ neighbor_base[4];
    NativeCoursePointQ neighbor_top[4];
    NativeCoursePointQ top_a;
    NativeCoursePointQ top_b;
    NativeCoursePointQ bottom_a;
    NativeCoursePointQ bottom_b;
    const NativeCourseCell *cell;
    const NativeCourseCell *neighbor_cell;
    uint32_t column;
    uint32_t row;
    uint32_t neighbor_index;
    int side;
    int triangle;
    int ncolumn;
    int nrow;
    bool neighbor_visible;
    bool neighbor_zero;

    if (physical_zero_neighbor != NULL) *physical_zero_neighbor = false;
    if (asset == NULL || patch == NULL || face == NULL || subindex >= 8 ||
        !cell_is_collision_terrain(asset, patch, cell_index) ||
        !cell_corners_q_with_overlay(asset, patch, cell_index, overlay,
                                     base, top, &cell, NULL)) {
        return false;
    }
    side = subindex / 2;
    triangle = subindex & 1;
    if (!cell_has_collision_cardinal_edge(asset, cell, side) ||
        !cell_has_visible_cardinal_edge(asset, patch, cell_index, cell,
                                        overlay, side)) {
        return false;
    }
    column = cell_index % patch->columns;
    row = cell_index / patch->columns;
    if (row >= patch->rows) return false;
    ncolumn = (int)column + dc[side];
    nrow = (int)row + dr[side];
    if (ncolumn < 0 || ncolumn >= (int)patch->columns ||
        nrow < 0 || nrow >= (int)patch->rows) {
        return false;
    }
    neighbor_index =
        (uint32_t)nrow * patch->columns + (uint32_t)ncolumn;
    if (!cell_is_collision_terrain(asset, patch, neighbor_index) ||
        !cell_corners_q_with_overlay(asset, patch, neighbor_index, overlay,
                                     neighbor_base, neighbor_top,
                                     &neighbor_cell, NULL) ||
        !cell_has_collision_cardinal_edge(asset, neighbor_cell,
                                          opposite[side])) {
        return false;
    }
    neighbor_visible = cell_has_visible_cardinal_edge(
        asset, patch, neighbor_index, neighbor_cell, overlay,
        opposite[side]);
    neighbor_zero = !neighbor_visible && allow_physical_zero_neighbor &&
        cell_is_physical_zero_terrain(
            asset, patch, neighbor_index, overlay);
    if (!neighbor_visible && !neighbor_zero) return false;
    if (physical_zero_neighbor != NULL) {
        *physical_zero_neighbor = neighbor_zero;
    }

    top_a = top[corner_a[side]];
    top_b = top[corner_b[side]];
    bottom_a = top_a;
    bottom_b = top_b;
    bottom_a.z = neighbor_top[neighbor_a[side]].z;
    bottom_b.z = neighbor_top[neighbor_b[side]].z;
    if ((int64_t)top_a.z - bottom_a.z <
            NATIVE_COURSE_ARCADE_RISER_MIN_Q ||
        (int64_t)top_b.z - bottom_b.z <
            NATIVE_COURSE_ARCADE_RISER_MIN_Q) {
        return false;
    }

    memset(face, 0, sizeof(*face));
    face->ref = (NativeFaceRef){patch->id, cell_index,
                                NATIVE_COURSE_FACE_TERRAIN_RISER,
                                subindex};
    if (triangle == 0) {
        face->vertices_q[0] = top_a;
        face->vertices_q[1] = bottom_a;
        face->vertices_q[2] = bottom_b;
    } else {
        face->vertices_q[0] = top_a;
        face->vertices_q[1] = bottom_b;
        face->vertices_q[2] = top_b;
    }
    face->region_id = cell->region_id;
    face->type_id = cell->type_id;
    face->cell_flags = cell->flags;
    face->flags = NATIVE_COURSE_FACE_COLLIDABLE;
    return true;
}

bool native_course_terrain_riser_face_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    uint32_t patch_id, uint32_t cell_index, uint16_t subindex,
    NativeCourseFace *face)
{
    const NativeCoursePatch *patch = find_patch(asset, patch_id, NULL);
    return patch != NULL && terrain_riser_face_with_overlay_internal(
                                asset, patch, cell_index, subindex, overlay,
                                false, NULL, face);
}

bool native_course_terrain_riser_face(const NativeCourseAsset *asset,
                                      uint32_t patch_id,
                                      uint32_t cell_index,
                                      uint16_t subindex,
                                      NativeCourseFace *face)
{
    return native_course_terrain_riser_face_with_overlay(
        asset, NULL, patch_id, cell_index, subindex, face);
}

bool native_course_wall_column_face(const NativeCourseAsset *asset,
                                    uint32_t patch_id,
                                    uint32_t cell_index,
                                    uint16_t subindex,
                                    NativeCourseFace *face)
{
    const NativeCoursePatch *patch = find_patch(asset, patch_id, NULL);
    return patch != NULL &&
           wall_column_face(asset, patch, cell_index, subindex, face);
}

bool native_course_wall_column_face_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    uint32_t patch_id, uint32_t cell_index, uint16_t subindex,
    NativeCourseFace *face)
{
    const NativeCoursePatch *patch = find_patch(asset, patch_id, NULL);
    return patch != NULL && wall_column_face_with_overlay_internal(
                                asset, patch, cell_index, subindex, overlay,
                                face);
}

static bool wall_face(const NativeCourseAsset *asset, size_t wall_index,
                      uint16_t subindex, NativeCourseFace *face)
{
    const NativeCourseWall *wall;
    const NativeCourseType *type;
    NativeCoursePointQ a;
    NativeCoursePointQ b;
    NativeCoursePointQ c;
    NativeCoursePointQ d;
    NativeCoursePointQ vertices[3];
    if (asset == NULL || face == NULL || asset->walls == NULL ||
        wall_index >= asset->wall_count || subindex > 1) {
        return false;
    }
    wall = &asset->walls[wall_index];
    type = find_type(asset, wall->type_id);
    if (type == NULL) return false;
    a = (NativeCoursePointQ){wall->x0_q, wall->y0_q, wall->bottom0_q};
    b = (NativeCoursePointQ){wall->x1_q, wall->y1_q, wall->bottom1_q};
    c = (NativeCoursePointQ){wall->x1_q, wall->y1_q, wall->top1_q};
    d = (NativeCoursePointQ){wall->x0_q, wall->y0_q, wall->top0_q};
    if (wall->winding == 0) {
        if (subindex == 0) {
            vertices[0] = a; vertices[1] = b; vertices[2] = c;
        } else {
            vertices[0] = a; vertices[1] = c; vertices[2] = d;
        }
    } else {
        if (subindex == 0) {
            vertices[0] = a; vertices[1] = d; vertices[2] = c;
        } else {
            vertices[0] = a; vertices[1] = c; vertices[2] = b;
        }
    }
    memset(face, 0, sizeof(*face));
    face->ref = (NativeFaceRef){wall->patch_id, (uint32_t)wall_index,
                                NATIVE_COURSE_FACE_EXPLICIT_WALL, subindex};
    face->ref.cell_index = wall->id;
    memcpy(face->vertices_q, vertices, sizeof(vertices));
    face->region_id = wall->region_id;
    face->type_id = wall->type_id;
    if ((wall->flags & NATIVE_COURSE_WALL_COLLIDABLE) != 0 ||
        (type->flags & NATIVE_COURSE_TYPE_WALL_COLLISION) != 0) {
        face->flags |= NATIVE_COURSE_FACE_COLLIDABLE;
    }
    if ((wall->flags & NATIVE_COURSE_WALL_TWO_SIDED) != 0) {
        face->flags |= NATIVE_COURSE_FACE_TWO_SIDED;
    }
    return true;
}

bool native_course_face_from_ref_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeFaceRef ref, NativeCourseFace *face)
{
    const NativeCoursePatch *patch;
    if (asset == NULL || face == NULL || !native_course_face_ref_valid(ref)) {
        return false;
    }
    if (ref.face_kind == NATIVE_COURSE_FACE_EXPLICIT_WALL) {
        size_t wall_index;
        const NativeCourseWall *wall =
            find_wall(asset, ref.cell_index, &wall_index);
        if (wall == NULL || wall->patch_id != ref.patch_id) {
            return false;
        }
        return wall_face(asset, wall_index, ref.subindex, face);
    }
    patch = find_patch(asset, ref.patch_id, NULL);
    if (patch == NULL) return false;
    if (ref.face_kind == NATIVE_COURSE_FACE_TOP) {
        return top_face_with_overlay(asset, patch, ref.cell_index,
                                     ref.subindex, overlay, face);
    }
    if (ref.face_kind == NATIVE_COURSE_FACE_UNDERSIDE) {
        return underside_face_with_overlay(asset, patch, ref.cell_index,
                                           ref.subindex, overlay, face);
    }
    if (ref.face_kind == NATIVE_COURSE_FACE_WALL_COLUMN) {
        return wall_column_face_with_overlay_internal(
            asset, patch, ref.cell_index, ref.subindex, overlay, face);
    }
    if (ref.face_kind == NATIVE_COURSE_FACE_TERRAIN_RISER) {
        return terrain_riser_face_with_overlay_internal(
            asset, patch, ref.cell_index, ref.subindex, overlay,
            false, NULL, face);
    }
    return false;
}

bool native_course_face_from_ref(const NativeCourseAsset *asset,
                                 NativeFaceRef ref,
                                 NativeCourseFace *face)
{
    return native_course_face_from_ref_with_overlay(asset, NULL, ref, face);
}

void native_course_face_iterator_init(NativeCourseFaceIterator *iterator)
{
    if (iterator != NULL) memset(iterator, 0, sizeof(*iterator));
}

bool native_course_face_next_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeCourseFaceIterator *iterator, NativeCourseFace *face)
{
    if (asset == NULL || iterator == NULL || face == NULL) return false;
    while (iterator->phase < 3) {
        while (iterator->patch_index < asset->patch_count) {
            const NativeCoursePatch *patch =
                &asset->patches[iterator->patch_index];
            if (iterator->phase == 1 &&
                (patch->deck_thickness_q == 0 ||
                 (patch->flags & NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) == 0)) {
                iterator->cell_index = 0;
                iterator->subindex = 0;
                ++iterator->patch_index;
                continue;
            }
            while (iterator->cell_index < patch->cell_count) {
                uint8_t subindex_count = iterator->phase == 2 ? 8 : 2;
                if (iterator->phase == 2 && iterator->subindex == 0 &&
                    !cell_is_collision_wall_column(
                        asset, patch, iterator->cell_index)) {
                    ++iterator->cell_index;
                    continue;
                }
                while (iterator->subindex < subindex_count) {
                    uint16_t subindex = iterator->subindex++;
                    bool found;
                    if (iterator->phase == 0) {
                        found = top_face_with_overlay(
                            asset, patch, iterator->cell_index, subindex,
                            overlay, face);
                    } else if (iterator->phase == 1) {
                        found = underside_face_with_overlay(
                            asset, patch, iterator->cell_index, subindex,
                            overlay, face);
                    } else {
                        found = wall_column_face_with_overlay_internal(
                            asset, patch, iterator->cell_index, subindex,
                            overlay, face);
                    }
                    if (found) return true;
                }
                iterator->subindex = 0;
                ++iterator->cell_index;
            }
            iterator->cell_index = 0;
            iterator->subindex = 0;
            ++iterator->patch_index;
        }
        iterator->patch_index = 0;
        iterator->cell_index = 0;
        iterator->subindex = 0;
        ++iterator->phase;
    }
    while (iterator->wall_index < asset->wall_count) {
        while (iterator->subindex < 2) {
            uint16_t subindex = iterator->subindex++;
            if (wall_face(asset, iterator->wall_index, subindex, face)) {
                return true;
            }
        }
        iterator->subindex = 0;
        ++iterator->wall_index;
    }
    return false;
}

bool native_course_face_next(const NativeCourseAsset *asset,
                             NativeCourseFaceIterator *iterator,
                             NativeCourseFace *face)
{
    return native_course_face_next_with_overlay(asset, NULL, iterator, face);
}

static NativeCourseVec3 normalized_cross(const NativeCourseFace *face)
{
    double ax = native_course_q_to_double(face->vertices_q[1].x) -
                native_course_q_to_double(face->vertices_q[0].x);
    double ay = native_course_q_to_double(face->vertices_q[1].y) -
                native_course_q_to_double(face->vertices_q[0].y);
    double az = native_course_q_to_double(face->vertices_q[1].z) -
                native_course_q_to_double(face->vertices_q[0].z);
    double bx = native_course_q_to_double(face->vertices_q[2].x) -
                native_course_q_to_double(face->vertices_q[0].x);
    double by = native_course_q_to_double(face->vertices_q[2].y) -
                native_course_q_to_double(face->vertices_q[0].y);
    double bz = native_course_q_to_double(face->vertices_q[2].z) -
                native_course_q_to_double(face->vertices_q[0].z);
    double nx = ay * bz - az * by;
    double ny = az * bx - ax * bz;
    double nz = ax * by - ay * bx;
    double length = sqrt(nx * nx + ny * ny + nz * nz);
    if (!(length > DBL_MIN) || !isfinite(length)) {
        return (NativeCourseVec3){0, 0, 0};
    }
    return (NativeCourseVec3){(float)(nx / length), (float)(ny / length),
                              (float)(nz / length)};
}

bool native_course_sample_top_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeFaceRef ref, double x, double y, NativeCourseTopSample *sample)
{
    NativeCourseFace face;
    const NativeCourseType *type;
    double x0;
    double y0;
    double x1;
    double y1;
    double x2;
    double y2;
    double denominator;
    double w0;
    double w1;
    double w2;
    double height;
    NativeCourseVec3 normal;
    if (sample == NULL || !isfinite(x) || !isfinite(y) ||
        ref.face_kind != NATIVE_COURSE_FACE_TOP ||
        !native_course_face_from_ref_with_overlay(asset, overlay, ref,
                                                  &face)) {
        return false;
    }
    type = find_type(asset, face.type_id);
    if (type == NULL) return false;
    x0 = native_course_q_to_double(face.vertices_q[0].x);
    y0 = native_course_q_to_double(face.vertices_q[0].y);
    x1 = native_course_q_to_double(face.vertices_q[1].x);
    y1 = native_course_q_to_double(face.vertices_q[1].y);
    x2 = native_course_q_to_double(face.vertices_q[2].x);
    y2 = native_course_q_to_double(face.vertices_q[2].y);
    denominator = (y1 - y2) * (x0 - x2) +
                  (x2 - x1) * (y0 - y2);
    if (!(fabs(denominator) > DBL_MIN)) return false;
    w0 = ((y1 - y2) * (x - x2) + (x2 - x1) * (y - y2)) /
         denominator;
    w1 = ((y2 - y0) * (x - x2) + (x0 - x2) * (y - y2)) /
         denominator;
    w2 = 1.0 - w0 - w1;
    if (w0 < -support_epsilon || w1 < -support_epsilon ||
        w2 < -support_epsilon) {
        return false;
    }
    height = w0 * native_course_q_to_double(face.vertices_q[0].z) +
             w1 * native_course_q_to_double(face.vertices_q[1].z) +
             w2 * native_course_q_to_double(face.vertices_q[2].z);
    normal = normalized_cross(&face);
    if (!(normal.z > 0)) return false;
    memset(sample, 0, sizeof(*sample));
    sample->ref = ref;
    sample->position = (NativeCourseVec3){(float)x, (float)y, (float)height};
    sample->normal = normal;
    sample->height = height;
    sample->region_id = face.region_id;
    sample->type_id = face.type_id;
    sample->cell_flags = face.cell_flags;
    sample->type_flags = type->flags;
    return true;
}

bool native_course_sample_top(const NativeCourseAsset *asset,
                              NativeFaceRef ref, double x, double y,
                              NativeCourseTopSample *sample)
{
    return native_course_sample_top_with_overlay(asset, NULL, ref, x, y,
                                                 sample);
}

bool native_course_find_visible_top_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    double x, double y, NativeCourseTopSample *sample)
{
    NativeCourseTopSample best;
    bool found = false;
    double best_height = -DBL_MAX;
    size_t patch_index;

    if (asset == NULL || sample == NULL || !isfinite(x) || !isfinite(y)) {
        return false;
    }
    for (patch_index = 0; patch_index < asset->patch_count; ++patch_index) {
        const NativeCoursePatch *patch = &asset->patches[patch_index];
        double pitch;
        double local_x;
        double local_y;
        int first_column;
        int last_column;
        int first_row;
        int last_row;
        int row;
        int column;

        if (patch->columns == 0 || patch->rows == 0 ||
            patch->cell_size_q == 0) {
            continue;
        }
        pitch = native_course_q_to_double(patch->cell_size_q);
        local_x = (x - native_course_q_to_double(patch->origin_x_q)) /
                  pitch;
        local_y = (y - native_course_q_to_double(patch->origin_y_q)) /
                  pitch;
        if (local_x < -support_epsilon || local_y < -support_epsilon ||
            local_x > (double)patch->columns + support_epsilon ||
            local_y > (double)patch->rows + support_epsilon) {
            continue;
        }
        first_column = (int)ceil(local_x - 1.0 - support_epsilon);
        last_column = (int)floor(local_x + support_epsilon);
        first_row = (int)ceil(local_y - 1.0 - support_epsilon);
        last_row = (int)floor(local_y + support_epsilon);
        if (first_column < 0) first_column = 0;
        if (first_row < 0) first_row = 0;
        if (last_column >= (int)patch->columns) {
            last_column = (int)patch->columns - 1;
        }
        if (last_row >= (int)patch->rows) {
            last_row = (int)patch->rows - 1;
        }
        for (row = first_row; row <= last_row; ++row) {
            for (column = first_column; column <= last_column; ++column) {
                uint64_t cell_index =
                    (uint64_t)(unsigned)row * patch->columns +
                    (unsigned)column;
                uint16_t subindex;
                if (cell_index > UINT32_MAX) continue;
                for (subindex = 0; subindex < 2; ++subindex) {
                    NativeCourseTopSample candidate;
                    NativeFaceRef ref = {
                        patch->id,
                        (uint32_t)cell_index,
                        NATIVE_COURSE_FACE_TOP,
                        subindex,
                    };
                    double height;
                    if (!native_course_face_is_visible_with_overlay(
                            asset, overlay, ref) ||
                        !native_course_sample_top_with_overlay(
                            asset, overlay, ref, x, y, &candidate)) {
                        continue;
                    }
                    height = candidate.height;
                    if (!found || height > best_height + support_epsilon ||
                        (fabs(height - best_height) <= support_epsilon &&
                         native_course_face_ref_compare(candidate.ref,
                                                        best.ref) < 0)) {
                        best = candidate;
                        best_height = height;
                        found = true;
                    }
                }
            }
        }
    }
    if (!found) return false;
    *sample = best;
    return true;
}

bool native_course_find_visible_top(
    const NativeCourseAsset *asset, double x, double y,
    NativeCourseTopSample *sample)
{
    return native_course_find_visible_top_with_overlay(
        asset, NULL, x, y, sample);
}

static int32_t arcade_position_word(float value)
{
    double word = floor((double)value * 32.0);
    double wrapped;
    int32_t bits;
    if (word >= -32768.0 && word <= 32767.0) return (int32_t)word;
    wrapped = fmod(word, 65536.0);
    if (wrapped < 0.0) wrapped += 65536.0;
    bits = (int32_t)wrapped;
    return bits >= 32768 ? bits - 65536 : bits;
}

/*
 * The arcade terrain edge rule. Everything below reads effective corners and
 * the marble's state; there is no per-edge data. The arcade contract needs one
 * patch whose cells are the ROM's: 64 Q square, at the origin in X and Y.
 */
enum {
    STEP_WORDS_PER_CELL_LOG2 = 3,
    STEP_Z_ORIGIN_WORD = 0x4000,
    STEP_MAX_CELL = 0x7FFF >> STEP_WORDS_PER_CELL_LOG2,
};

static const int8_t step_lip_table[5] = {0, 0, 1, 2, 4}; /* ROM 0x2398C */

/* 68010 word arithmetic: modulo 2^16, read back as signed. */
static int16_t step_word_bits(uint32_t value)
{
    uint16_t bits = (uint16_t)value;
    return bits >= 0x8000u ? (int16_t)((int32_t)bits - 0x10000) : (int16_t)bits;
}

static int16_t step_s16(int32_t value)
{
    return step_word_bits((uint32_t)value);
}

static int16_t step_word_add(int32_t a, int32_t b)
{
    return step_word_bits((uint32_t)a + (uint32_t)b);
}

static int16_t step_word_sub(int32_t a, int32_t b)
{
    return step_word_bits((uint32_t)a - (uint32_t)b);
}

/* A world coordinate's position word; false where no 68010 word exists for it. */
static bool step_position_word(double value, int32_t *word)
{
    double scaled = floor(value * 32.0);
    if (!(scaled >= -32768.0 && scaled <= 32767.0)) return false;
    *word = (int32_t)scaled;
    return true;
}

static int32_t step_asr(int32_t value, unsigned shift)
{
    /* An arithmetic shift, spelled out so it does not rely on C's choice. */
    return value >= 0 ? value >> shift
                      : -(int32_t)(((uint32_t)-(value + 1)) >> shift) - 1;
}

static const NativeCoursePatch *step_patch(
    const NativeCourseAsset *asset,
    const NativeCoursePatchExtension **patch_extension)
{
    const NativeCoursePatch *patch;
    if (asset == NULL || asset->patch_count != 1 || asset->patches == NULL ||
        asset->extension == NULL ||
        asset->extension->patch_extensions == NULL ||
        asset->extension->patch_extension_count != 1) {
        return NULL;
    }
    patch = &asset->patches[0];
    *patch_extension = &asset->extension->patch_extensions[0];
    if (patch->cell_size_q != 64 || patch->origin_x_q != 0 ||
        patch->origin_y_q != 0 ||
        (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) == 0 ||
        ((*patch_extension)->flags &
         NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) == 0) {
        return NULL;
    }
    return patch;
}

bool native_course_arcade_support_available(const NativeCourseAsset *asset)
{
    const NativeCoursePatchExtension *extension = NULL;
    return step_patch(asset, &extension) != NULL;
}

/* Corner words in course order P00,P10,P01,P11; 0 means no floor. */
static void step_cell_corners(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    const NativeCoursePatchExtension *patch_extension,
    const NativeCourseCornerOverlay *overlay, int32_t a, int32_t b,
    int32_t corners[4])
{
    uint32_t cell_index;
    corners[0] = corners[1] = corners[2] = corners[3] = 0;
    if (a < 0 || b < 0 || a >= (int32_t)patch->columns ||
        b >= (int32_t)patch->rows) {
        return;
    }
    cell_index = (uint32_t)b * patch->columns + (uint32_t)a;
    for (uint8_t corner = 0; corner < 4; ++corner) {
        int32_t delta_q;
        NativeCourseCornerOverlayResult result = overlay_corner_delta(
            overlay, patch->id, cell_index, corner, &delta_q);
        if (result == NATIVE_COURSE_CORNER_UNRESOLVED ||
            (result == NATIVE_COURSE_CORNER_UNBOUND &&
             !patch_corner_delta_i32(asset, patch, cell_index, corner,
                                     &delta_q)) ||
            delta_q == patch_extension->zero_sentinel_delta_q) {
            continue;
        }
        /*
         * Q/8 of a 33-bit sum fits int32, even for an extreme overlay value.
         * The 68010 compares only the low word, so reduce before any test. A
         * low word of 0 is then the same number as the no-floor sentinel.
         */
        corners[corner] = step_s16((int32_t)(
            (double)STEP_Z_ORIGIN_WORD +
            floor(((double)patch->origin_z_q + (double)delta_q) / 8.0)));
    }
}

/* Strict sibling used by support-state authority; unresolved is not void. */
static bool step_cell_corners_exact(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    const NativeCoursePatchExtension *patch_extension,
    const NativeCourseCornerOverlay *overlay, int32_t a, int32_t b,
    int32_t corners[4])
{
    uint32_t cell_index;
    corners[0] = corners[1] = corners[2] = corners[3] = 0;
    if (a < 0 || b < 0 || a >= (int32_t)patch->columns ||
        b >= (int32_t)patch->rows) {
        return true;
    }
    cell_index = (uint32_t)b * patch->columns + (uint32_t)a;
    for (uint8_t corner = 0; corner < 4; ++corner) {
        int32_t delta_q;
        NativeCourseCornerOverlayResult result = overlay_corner_delta(
            overlay, patch->id, cell_index, corner, &delta_q);
        if (result == NATIVE_COURSE_CORNER_UNRESOLVED ||
            (result == NATIVE_COURSE_CORNER_UNBOUND &&
             !patch_corner_delta_i32(asset, patch, cell_index, corner,
                                     &delta_q))) {
            return false;
        }
        if (delta_q == patch_extension->zero_sentinel_delta_q) continue;
        corners[corner] = step_s16((int32_t)(
            (double)STEP_Z_ORIGIN_WORD +
            floor(((double)patch->origin_z_q + (double)delta_q) / 8.0)));
    }
    return true;
}

/* One edge of 0x1C676. East and South start from the far corner (ROM quirk). */
static void step_edge(int32_t self0, int32_t self1,
                      int32_t neighbor0, int32_t neighbor1,
                      int32_t fraction, bool far_base, int32_t z_word,
                      uint8_t *flag, int16_t *height)
{
    bool neighbor_high;
    bool neighbor_flat;
    int32_t start;
    int32_t end;
    int32_t edge;
    *flag = 0;
    *height = 0;
    if (self0 == neighbor0 && self1 == neighbor1) return;
    neighbor_high = self1 < neighbor1 || self0 < neighbor0;
    neighbor_flat = neighbor0 == neighbor1;
    start = neighbor_high ? neighbor0 : self0;
    end = neighbor_high ? neighbor1 : self1;
    edge = far_base ? end : start;
    if (!neighbor_flat) {
        edge = step_word_add(
            edge, step_asr(step_word_sub(end, start) * fraction + 4, 3));
    }
    *flag = (uint8_t)((neighbor_high ? 1 : 3) + (neighbor_flat ? 1 : 0));
    *height = step_word_sub(edge, z_word);
}

static bool step_highest(int32_t corner, int32_t other0, int32_t other1,
                         int32_t other2)
{
    return other0 < corner && other1 < corner && other2 < corner;
}

bool native_course_terrain_step_eval(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    int32_t x_word, int32_t y_word,
    int32_t previous_x_word, int32_t previous_y_word,
    int32_t z_word, NativeCourseTerrainStepEval *eval)
{
    const NativeCoursePatchExtension *extension = NULL;
    const NativeCoursePatch *patch = step_patch(asset, &extension);
    int32_t here[4], west[4], north[4], east[4], south[4];
    int32_t north_west[4], north_east[4], south_east[4], south_west[4];
    int32_t a, b, fa, fb, d5, d6;
    const uint8_t *flag;
    const int16_t *height;
    const int16_t *corner;
    uint8_t bits;
    int table_entry;

    if (patch == NULL || eval == NULL) return false;
    memset(eval, 0, sizeof(*eval));
    /* The 68010 sees only the low 16 bits of each input word. */
    x_word = step_s16(x_word);
    y_word = step_s16(y_word);
    previous_x_word = step_s16(previous_x_word);
    previous_y_word = step_s16(previous_y_word);
    z_word = step_s16(z_word);
    a = step_asr(x_word, STEP_WORDS_PER_CELL_LOG2);
    b = step_asr(y_word, STEP_WORDS_PER_CELL_LOG2);
    fa = x_word & 7;
    fb = y_word & 7;
    d5 = step_asr(previous_x_word, STEP_WORDS_PER_CELL_LOG2) - a;
    d6 = step_asr(previous_y_word, STEP_WORDS_PER_CELL_LOG2) - b;

    step_cell_corners(asset, patch, extension, overlay, a, b, here);
    step_cell_corners(asset, patch, extension, overlay, a - 1, b, west);
    step_cell_corners(asset, patch, extension, overlay, a, b + 1, north);
    step_cell_corners(asset, patch, extension, overlay, a + 1, b, east);
    step_cell_corners(asset, patch, extension, overlay, a, b - 1, south);
    step_cell_corners(asset, patch, extension, overlay, a - 1, b + 1, north_west);
    step_cell_corners(asset, patch, extension, overlay, a + 1, b + 1, north_east);
    step_cell_corners(asset, patch, extension, overlay, a + 1, b - 1, south_east);
    step_cell_corners(asset, patch, extension, overlay, a - 1, b - 1, south_west);

    step_edge(here[0], here[2], west[1], west[3], fb, false, z_word,
              &eval->edge_flag[NATIVE_COURSE_STEP_WEST],
              &eval->edge_height[NATIVE_COURSE_STEP_WEST]);
    step_edge(here[2], here[3], north[0], north[1], fa, false, z_word,
              &eval->edge_flag[NATIVE_COURSE_STEP_NORTH],
              &eval->edge_height[NATIVE_COURSE_STEP_NORTH]);
    step_edge(here[1], here[3], east[0], east[2], fb, true, z_word,
              &eval->edge_flag[NATIVE_COURSE_STEP_EAST],
              &eval->edge_height[NATIVE_COURSE_STEP_EAST]);
    step_edge(here[0], here[1], south[2], south[3], fa, true, z_word,
              &eval->edge_flag[NATIVE_COURSE_STEP_SOUTH],
              &eval->edge_height[NATIVE_COURSE_STEP_SOUTH]);

    /* Vertices (a,b+1), (a+1,b+1), (a+1,b), (a,b): diagonal bit, then own. */
    bits = 0;
    if (step_highest(north_west[1], here[2], west[3], north[0])) {
        bits |= 0x01;
        eval->corner_height[0] = step_word_sub(north_west[1], z_word);
    }
    if (step_highest(north_east[0], here[3], north[1], east[2])) {
        bits |= 0x02;
        eval->corner_height[1] = step_word_sub(north_east[0], z_word);
    }
    if (step_highest(south_east[2], here[1], east[0], south[3])) {
        bits |= 0x04;
        eval->corner_height[2] = step_word_sub(south_east[2], z_word);
    }
    if (step_highest(south_west[3], here[0], south[2], west[1])) {
        bits |= 0x08;
        eval->corner_height[3] = step_word_sub(south_west[3], z_word);
    }
    if (step_highest(here[2], north_west[1], west[3], north[0])) {
        bits |= 0x10;
        eval->corner_height[0] = step_word_sub(here[2], z_word);
    }
    if (step_highest(here[3], north_east[0], north[1], east[2])) {
        bits |= 0x20;
        eval->corner_height[1] = step_word_sub(here[3], z_word);
    }
    if (step_highest(here[1], south_east[2], east[0], south[3])) {
        bits |= 0x40;
        eval->corner_height[2] = step_word_sub(here[1], z_word);
    }
    if (step_highest(here[0], south_west[3], south[2], west[1])) {
        bits |= 0x80;
        eval->corner_height[3] = step_word_sub(here[0], z_word);
    }
    eval->corner_bits = bits;

    /* 0x1B612..0x1B8B2: the rules run in this order; later rules override. */
    flag = eval->edge_flag;
    height = eval->edge_height;
    corner = eval->corner_height;
    if ((flag[NATIVE_COURSE_STEP_WEST] >= 1 &&
         flag[NATIVE_COURSE_STEP_WEST] <= 2 && fa < 4 &&
         height[NATIVE_COURSE_STEP_WEST] >= 4) ||
        (flag[NATIVE_COURSE_STEP_EAST] > 2 && d5 == 1 &&
         height[NATIVE_COURSE_STEP_EAST] >= 4)) {
        eval->x_rule = 1;
    }
    if ((flag[NATIVE_COURSE_STEP_NORTH] >= 1 &&
         flag[NATIVE_COURSE_STEP_NORTH] <= 2 && fb > 4 &&
         height[NATIVE_COURSE_STEP_NORTH] >= 4) ||
        (flag[NATIVE_COURSE_STEP_SOUTH] > 2 && d6 == -1 &&
         height[NATIVE_COURSE_STEP_SOUTH] >= 4)) {
        eval->y_rule = -1;
    }
    if ((flag[NATIVE_COURSE_STEP_EAST] >= 1 &&
         flag[NATIVE_COURSE_STEP_EAST] <= 2 && fa > 4 &&
         height[NATIVE_COURSE_STEP_EAST] >= 4) ||
        (flag[NATIVE_COURSE_STEP_WEST] > 2 && d5 == -1 &&
         height[NATIVE_COURSE_STEP_WEST] >= 4)) {
        eval->x_rule = -1;
    }
    if ((flag[NATIVE_COURSE_STEP_SOUTH] >= 1 &&
         flag[NATIVE_COURSE_STEP_SOUTH] <= 2 && fb < 4 &&
         height[NATIVE_COURSE_STEP_SOUTH] >= 4) ||
        (flag[NATIVE_COURSE_STEP_NORTH] > 2 && d6 == 1 &&
         height[NATIVE_COURSE_STEP_NORTH] >= 4)) {
        eval->y_rule = 1;
    }
    if (((bits & 0x01) != 0 && d5 != -1 && d6 != 1 && fa < 4 && fb > 4 &&
         corner[0] >= 4) ||
        ((bits & 0x40) != 0 && d5 != 0 && d6 != 0 && corner[2] >= 4)) {
        eval->x_rule = 1;
        eval->y_rule = -1;
    }
    if (((bits & 0x02) != 0 && d5 != 1 && d6 != 1 && fa > 4 && fb > 4 &&
         corner[1] >= 4) ||
        ((bits & 0x80) != 0 && d5 != 0 && d6 != 0 && corner[3] >= 4)) {
        eval->x_rule = -1;
        eval->y_rule = -1;
    }
    if (((bits & 0x04) != 0 && d5 != 1 && d6 != -1 && fa > 4 && fb < 4 &&
         corner[2] >= 4) ||
        ((bits & 0x10) != 0 && d5 != 0 && d6 != 0 && corner[0] >= 4)) {
        eval->x_rule = -1;
        eval->y_rule = 1;
    }
    if (((bits & 0x08) != 0 && d5 != -1 && d6 != -1 && fa < 4 && fb < 4 &&
         corner[3] >= 4) ||
        ((bits & 0x20) != 0 && d5 != 0 && d6 != 0 && corner[1] >= 4)) {
        eval->x_rule = 1;
        eval->y_rule = 1;
    }

    /*
     * 0x16150..0x16224: a lip bit needs a higher neighbour 0..3 above Z, in the
     * half cell beside it, unless the marble just arrived from the opposite
     * side. The lowest table entry over the active bits sets the hold height.
     */
    table_entry = -1;
    for (int side = 0; side < 4; ++side) {
        static const uint8_t lip_bit[4] = {1, 2, 4, 8};
        int distance;
        bool inside;
        bool opposite_arrival;
        if (flag[side] < 1 || flag[side] > 2 || height[side] < 0 ||
            height[side] > 3) {
            continue;
        }
        if (side == NATIVE_COURSE_STEP_WEST) {
            inside = fa < 4;
            opposite_arrival = d5 == 1;
            distance = fa;
        } else if (side == NATIVE_COURSE_STEP_NORTH) {
            inside = fb > 4;
            opposite_arrival = d6 == -1;
            distance = 7 - fb;
        } else if (side == NATIVE_COURSE_STEP_EAST) {
            inside = fa > 4;
            opposite_arrival = d5 == -1;
            distance = 7 - fa;
        } else {
            inside = fb < 4;
            opposite_arrival = d6 == 1;
            distance = fb;
        }
        if (!inside || opposite_arrival) continue;
        eval->lip_bits |= lip_bit[side];
        if (table_entry < 0 || step_lip_table[distance] < table_entry) {
            table_entry = step_lip_table[distance];
            eval->lip_z_word = step_word_sub(
                step_word_add(z_word, height[side]), table_entry);
        }
    }
    return true;
}

/* 0x1CC62: the floor as 16.16 at an eighth; fb >= fa picks P00,P11,P01. */
static int32_t step_floor_long(const int32_t corners[4], int32_t fa, int32_t fb,
                               int32_t *slope_a, int32_t *slope_b)
{
    int64_t value;
    uint32_t bits;
    int32_t ga;
    int32_t gb;
    if (fb >= fa) {
        ga = step_word_sub(corners[3], corners[2]);
        gb = step_word_sub(corners[2], corners[0]);
    } else {
        ga = step_word_sub(corners[1], corners[0]);
        gb = step_word_sub(corners[3], corners[1]);
    }
    if (slope_a != NULL) *slope_a = ga;
    if (slope_b != NULL) *slope_b = gb;
    value = (int64_t)step_s16(corners[0]) * 65536 +
            (int64_t)(ga * fa + gb * fb) * 8192;
    /* Modulo 2^32, as the 68010's long add. */
    bits = (uint32_t)value;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

bool native_course_arcade_floor_z(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    int16_t x_word, int16_t y_word, int32_t *floor_z_q16)
{
    const NativeCoursePatchExtension *extension = NULL;
    const NativeCoursePatch *patch = step_patch(asset, &extension);
    int32_t corners[4];
    int32_t x = x_word;
    int32_t y = y_word;
    int32_t a;
    int32_t b;
    int32_t floor_z;

    if (patch == NULL || floor_z_q16 == NULL ||
        (overlay != NULL &&
         (overlay->validate_current == NULL ||
          !overlay->validate_current(overlay, asset)))) {
        return false;
    }
    a = step_asr(x, STEP_WORDS_PER_CELL_LOG2);
    b = step_asr(y, STEP_WORDS_PER_CELL_LOG2);
    if (a < 0 || b < 0 || a >= (int32_t)patch->columns ||
        b >= (int32_t)patch->rows ||
        !step_cell_corners_exact(
            asset, patch, extension, overlay, a, b, corners)) {
        return false;
    }
    floor_z = step_floor_long(corners, x & 7, y & 7, NULL, NULL);
    *floor_z_q16 = floor_z;
    return true;
}

bool native_course_arcade_support_evidence(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    int32_t x_word, int32_t y_word,
    int32_t body_start_x_word, int32_t body_start_y_word,
    int32_t z_word, NativeCourseArcadeSupportEvidence *evidence)
{
    const NativeCoursePatchExtension *extension = NULL;
    const NativeCoursePatch *patch = step_patch(asset, &extension);
    int32_t cells[9][4];
    int32_t a;
    int32_t b;
    int32_t fa;
    int32_t fb;
    static const int8_t offset[9][2] = {
        {0, 0}, {-1, 0}, {0, 1}, {1, 0}, {0, -1},
        {-1, 1}, {1, 1}, {1, -1}, {-1, -1},
    };

    if (patch == NULL || evidence == NULL) return false;
    memset(evidence, 0, sizeof(*evidence));
    x_word = step_s16(x_word);
    y_word = step_s16(y_word);
    a = step_asr(x_word, STEP_WORDS_PER_CELL_LOG2);
    b = step_asr(y_word, STEP_WORDS_PER_CELL_LOG2);
    fa = x_word & 7;
    fb = y_word & 7;
    for (size_t i = 0; i < 9; ++i) {
        if (!step_cell_corners_exact(
                asset, patch, extension, overlay,
                a + offset[i][0], b + offset[i][1], cells[i])) {
            memset(evidence, 0, sizeof(*evidence));
            return false;
        }
    }
    evidence->floor_z = step_floor_long(
        cells[0], fa, fb, &a, &b);
    evidence->gradient_x = step_s16(a);
    evidence->gradient_y = step_s16(b);
    if (!native_course_terrain_step_eval(
            asset, overlay, x_word, y_word,
            body_start_x_word, body_start_y_word, z_word,
            &evidence->terrain)) {
        memset(evidence, 0, sizeof(*evidence));
        return false;
    }
    return true;
}

/*
 * The marble's Z word. A marble resting on the floor has exactly the ROM's
 * snapped floor at the earlier eighth, which is what makes endpoint eighths
 * exact; any other marble uses its own contact height.
 */
static bool step_marble_z_word(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    const NativeCoursePatchExtension *extension,
    const NativeCourseCornerOverlay *overlay,
    int32_t reference_x_word, int32_t reference_y_word,
    double contact_z, double slope_radius, double tolerance_raw,
    int32_t *z_word)
{
    int32_t corners[4];
    double contact_word;
    step_cell_corners(asset, patch, extension, overlay,
                      step_asr(reference_x_word, STEP_WORDS_PER_CELL_LOG2),
                      step_asr(reference_y_word, STEP_WORDS_PER_CELL_LOG2),
                      corners);
    if (corners[0] != 0 && corners[1] != 0 && corners[2] != 0 &&
        corners[3] != 0) {
        int32_t slope_a;
        int32_t slope_b;
        int32_t floor_long = step_floor_long(
            corners, reference_x_word & 7, reference_y_word & 7,
            &slope_a, &slope_b);
        /* One raw per cell is a world slope of 1/8. */
        double slope = sqrt(1.0 + ((double)slope_a * slope_a +
                                   (double)slope_b * slope_b) / 64.0);
        double contact_raw = (contact_z - slope_radius * (slope - 1.0)) * 32.0;
        double floor_raw = (double)floor_long / 65536.0 -
                           (double)STEP_Z_ORIGIN_WORD;
        if (fabs(contact_raw - floor_raw) <= tolerance_raw) {
            *z_word = step_asr(floor_long, 16);
            return true;
        }
    }
    /* A Z with no 68010 word has no edge height, so the rule does not act. */
    contact_word = (double)STEP_Z_ORIGIN_WORD + floor(contact_z * 32.0);
    if (!(contact_word >= -32768.0 && contact_word <= 32767.0)) return false;
    *z_word = (int32_t)contact_word;
    return true;
}

/* Hold a marble on a lip: only on a real floor, and only ever upward. */
static void apply_terrain_step_lip(const NativeCourseAsset *asset,
                                   const NativeCourseCornerOverlay *overlay,
                                   const NativeCourseSupportQuery *query,
                                   NativeCourseTopSample *sample)
{
    const NativeCoursePatchExtension *extension = NULL;
    const NativeCoursePatch *patch;
    NativeCourseTerrainStepEval eval;
    int32_t x_word;
    int32_t y_word;
    int32_t previous_x_word;
    int32_t previous_y_word;
    int32_t z_word;
    double lip_height;
    if (asset == NULL ||
        (asset->required_features &
         NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) == 0) {
        return;
    }
    patch = step_patch(asset, &extension);
    if (patch == NULL) return;
    if (!step_position_word(query->x, &x_word) ||
        !step_position_word(query->y, &y_word)) {
        return;
    }
    /*
     * The arrival exclusion needs only the previous cell. The caller's
     * preferred face is where the marble last stood, so it supplies that cell.
     * With no such face, the marble is taken to be in the same cell. A face
     * more than one cell away was left behind by a flight, not by the last
     * tick, and a cell beyond the 16-bit word range cannot be an arrival cell.
     */
    previous_x_word = x_word;
    previous_y_word = y_word;
    if (native_course_face_ref_valid(query->preferred) &&
        query->preferred.patch_id == patch->id &&
        patch->columns != 0 &&
        query->preferred.cell_index / patch->columns < patch->rows) {
        uint32_t column = query->preferred.cell_index % patch->columns;
        uint32_t row = query->preferred.cell_index / patch->columns;
        int32_t a = step_asr(x_word, STEP_WORDS_PER_CELL_LOG2);
        int32_t b = step_asr(y_word, STEP_WORDS_PER_CELL_LOG2);
        if (column <= STEP_MAX_CELL && row <= STEP_MAX_CELL &&
            (int32_t)column - a >= -1 && (int32_t)column - a <= 1 &&
            (int32_t)row - b >= -1 && (int32_t)row - b <= 1) {
            previous_x_word = (int32_t)(column << STEP_WORDS_PER_CELL_LOG2);
            previous_y_word = (int32_t)(row << STEP_WORDS_PER_CELL_LOG2);
        }
    }
    /* The query has no radius, so allow for the ramp contact offset here. */
    if (!step_marble_z_word(asset, patch, extension, overlay,
                            x_word, y_word, query->probe_z, 0.0, 1.25,
                            &z_word) ||
        !native_course_terrain_step_eval(asset, overlay, x_word, y_word,
                                         previous_x_word, previous_y_word,
                                         z_word, &eval) ||
        eval.lip_bits == 0) {
        return;
    }
    lip_height = (double)(eval.lip_z_word - STEP_Z_ORIGIN_WORD) / 32.0;
    if (lip_height > sample->height) sample->height = lip_height;
}

static uint8_t resolve_arcade_terrain_steps(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius, bool terrain_step_authority,
    bool exact_contact_z_valid, int16_t exact_contact_z_word)
{
    const NativeCoursePatchExtension *extension = NULL;
    const NativeCoursePatch *patch;
    NativeCourseTerrainStepEval eval;
    float previous_x;
    float previous_y;
    int32_t x_word;
    int32_t y_word;
    int32_t previous_x_word;
    int32_t previous_y_word;
    int32_t z_word;
    uint8_t stopped_axes = 0;

    if (!terrain_step_authority) {
        return 0;
    }
    patch = step_patch(asset, &extension);
    if (patch == NULL) return 0;
    previous_x = previous_position != NULL
                     ? previous_position->x
                     : position->x - velocity->x * (1.0f / 120.0f);
    previous_y = previous_position != NULL
                     ? previous_position->y
                     : position->y - velocity->y * (1.0f / 120.0f);
    if (!step_position_word(position->x, &x_word) ||
        !step_position_word(position->y, &y_word) ||
        !step_position_word(previous_x, &previous_x_word) ||
        !step_position_word(previous_y, &previous_y_word)) {
        return 0;
    }
    if (exact_contact_z_valid) {
        z_word = exact_contact_z_word;
    } else if (!step_marble_z_word(
                   asset, patch, extension, overlay,
                   previous_x_word, previous_y_word,
                   (double)position->z - radius, radius, 1.0, &z_word)) {
        return 0;
    }
    if (!native_course_terrain_step_eval(
            asset, overlay, x_word, y_word, previous_x_word,
            previous_y_word, z_word, &eval)) {
        return 0;
    }
    if ((eval.x_rule > 0 && velocity->x < 0.0f) ||
        (eval.x_rule < 0 && velocity->x > 0.0f)) {
        position->x = previous_x;
        velocity->x = -velocity->x;
        stopped_axes |= NATIVE_COURSE_BARRIER_AXIS_X;
    }
    if ((eval.y_rule > 0 && velocity->y < 0.0f) ||
        (eval.y_rule < 0 && velocity->y > 0.0f)) {
        position->y = previous_y;
        velocity->y = -velocity->y;
        stopped_axes |= NATIVE_COURSE_BARRIER_AXIS_Y;
    }
    return stopped_axes;
}

bool native_course_find_support_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseSupportQuery *query, NativeCourseTopSample *sample)
{
    NativeCourseTopSample preferred;
    NativeCourseTopSample best;
    bool found = false;
    double best_height = -DBL_MAX;
    if (asset == NULL || query == NULL || sample == NULL ||
        !isfinite(query->x) || !isfinite(query->y) ||
        !isfinite(query->probe_z) || !isfinite(query->max_above) ||
        !isfinite(query->max_below) || !isfinite(query->preferred_skin) ||
        query->max_above < 0 || query->max_below < 0 ||
        query->preferred_skin < 0) {
        return false;
    }
    if (native_course_face_ref_valid(query->preferred) &&
        native_course_sample_top_with_overlay(
            asset, overlay, query->preferred, query->x, query->y,
            &preferred) &&
        (preferred.type_flags & NATIVE_COURSE_TYPE_TOP_COLLISION) != 0 &&
        (preferred.type_flags & query->forbidden_type_flags) == 0 &&
        fabs(query->probe_z - preferred.height) <= query->preferred_skin) {
        *sample = preferred;
        apply_terrain_step_lip(asset, overlay, query, sample);
        return true;
    }

    /*
     * Patches are regular grids, so a point can touch at most four cells in
     * each patch (only exact grid boundaries need more than one).  Enumerate
     * those cells directly instead of walking every top, underside and wall
     * face in the course.  The epsilon range exactly covers the barycentric
     * tolerance used by native_course_sample_top().
     */
    for (size_t patch_index = 0; patch_index < asset->patch_count;
         ++patch_index) {
        const NativeCoursePatch *patch = &asset->patches[patch_index];
        double pitch;
        double local_x;
        double local_y;
        int first_column;
        int last_column;
        int first_row;
        int last_row;
        if (patch->columns == 0 || patch->rows == 0 ||
            patch->cell_size_q == 0) {
            continue;
        }
        pitch = native_course_q_to_double(patch->cell_size_q);
        local_x = (query->x -
                   native_course_q_to_double(patch->origin_x_q)) / pitch;
        local_y = (query->y -
                   native_course_q_to_double(patch->origin_y_q)) / pitch;
        if (local_x < -support_epsilon ||
            local_y < -support_epsilon ||
            local_x > (double)patch->columns + support_epsilon ||
            local_y > (double)patch->rows + support_epsilon) {
            continue;
        }
        first_column = (int)ceil(local_x - 1.0 - support_epsilon);
        last_column = (int)floor(local_x + support_epsilon);
        first_row = (int)ceil(local_y - 1.0 - support_epsilon);
        last_row = (int)floor(local_y + support_epsilon);
        if (first_column < 0) first_column = 0;
        if (first_row < 0) first_row = 0;
        if (last_column >= (int)patch->columns) {
            last_column = (int)patch->columns - 1;
        }
        if (last_row >= (int)patch->rows) {
            last_row = (int)patch->rows - 1;
        }
        for (int row = first_row; row <= last_row; ++row) {
            for (int column = first_column; column <= last_column; ++column) {
                uint64_t cell_index =
                    (uint64_t)(unsigned)row * patch->columns +
                    (unsigned)column;
                if (cell_index > UINT32_MAX) continue;
                for (uint16_t subindex = 0; subindex < 2; ++subindex) {
                    NativeCourseTopSample candidate;
                    NativeFaceRef ref = {
                        patch->id,
                        (uint32_t)cell_index,
                        NATIVE_COURSE_FACE_TOP,
                        subindex,
                    };
                    double height;
                    if (!native_course_sample_top_with_overlay(
                            asset, overlay, ref, query->x, query->y,
                            &candidate) ||
                        (candidate.type_flags &
                         NATIVE_COURSE_TYPE_TOP_COLLISION) == 0 ||
                        (candidate.type_flags &
                         query->forbidden_type_flags) != 0) {
                        continue;
                    }
                    height = candidate.height;
                    if (height > query->probe_z + query->max_above +
                                     support_epsilon ||
                        height < query->probe_z - query->max_below -
                                     support_epsilon) {
                        continue;
                    }
                    if (!found || height > best_height + support_epsilon ||
                        (fabs(height - best_height) <= support_epsilon &&
                         native_course_face_ref_compare(candidate.ref,
                                                        best.ref) < 0)) {
                        best = candidate;
                        best_height = height;
                        found = true;
                    }
                }
            }
        }
    }
    if (!found) return false;
    *sample = best;
    apply_terrain_step_lip(asset, overlay, query, sample);
    return true;
}

bool native_course_find_support(const NativeCourseAsset *asset,
                                const NativeCourseSupportQuery *query,
                                NativeCourseTopSample *sample)
{
    return native_course_find_support_with_overlay(asset, NULL, query,
                                                   sample);
}

static int32_t arcade_course_q_position_word(int32_t value_q)
{
    /* Course Q24.8 world units map to the arcade's 1/8-cell position word. */
    return (int32_t)floor((double)value_q / 8.0);
}

enum {
    ARCADE_WALL_AXIS_X = 1u << 0,
    ARCADE_WALL_AXIS_Y = 1u << 1,
};

static unsigned arcade_wall_box_axes(
    const NativeCourseWall *wall, const NativeCourseWallCollisionBox *box,
    const NativeCourseVec3 *attempted_position,
    const NativeCourseVec3 *velocity)
{
    int32_t min_x = arcade_course_q_position_word(box->min_x_q);
    int32_t min_y = arcade_course_q_position_word(box->min_y_q);
    int32_t max_x = arcade_course_q_position_word(box->max_x_q);
    int32_t max_y = arcade_course_q_position_word(box->max_y_q);
    int32_t cap_width = arcade_course_q_position_word(
        NATIVE_COURSE_V1_CELL_SIZE_Q);
    int32_t current_x = arcade_position_word(attempted_position->x);
    int32_t current_y = arcade_position_word(attempted_position->y);
    bool current_inside_x = current_x > min_x && current_x < max_x;
    bool current_inside_y = current_y > min_y && current_y < max_y;
    bool primary_x;
    unsigned axes;

    if (!current_inside_x || !current_inside_y) return 0;
    primary_x = wall->x0_q == wall->x1_q;

    /*
     * Decoded arcade handlers always raise the authored normal-axis flag.
     * They additionally raise the tangent flag only in the first or last
     * eight-position-word cap (one raw course cell) and only while moving
     * from beyond that endpoint into the rail footprint.  Motion leaving the
     * rail through an endpoint keeps its tangent component.  Wall winding and
     * TWO_SIDED do not participate in this exact-box path.
     */
    axes = primary_x ? ARCADE_WALL_AXIS_X : ARCADE_WALL_AXIS_Y;
    if (primary_x) {
        if ((current_y < min_y + cap_width && velocity->y > 0.0f) ||
            (current_y > max_y - cap_width && velocity->y < 0.0f)) {
            axes |= ARCADE_WALL_AXIS_Y;
        }
    } else if ((current_x < min_x + cap_width &&
                velocity->x > 0.0f) ||
               (current_x > max_x - cap_width &&
                velocity->x < 0.0f)) {
        axes |= ARCADE_WALL_AXIS_X;
    }
    return axes;
}

static bool resolve_sphere_walls_response(const NativeCourseAsset *asset,
                                          const NativeCourseVec3 *previous_position,
                                          NativeCourseVec3 *position,
                                          NativeCourseVec3 *velocity,
                                          float radius,
                                          float restitution,
                                          bool ignore_z)
{
    bool collided = false;
    NativeCourseVec3 attempted_position;
    unsigned arcade_axis_mask = 0;
    size_t i;
    if (asset == NULL || position == NULL || velocity == NULL ||
        !isfinite(position->x) || !isfinite(position->y) ||
        !isfinite(position->z) || !isfinite(velocity->x) ||
        !isfinite(velocity->y) || !isfinite(velocity->z) ||
        !isfinite(radius) || radius <= 0.0f) {
        return false;
    }
    attempted_position = *position;
    for (i = 0; i < asset->wall_count; ++i) {
        const NativeCourseWall *wall = &asset->walls[i];
        const NativeCourseWallCollisionBox *box =
            restitution > 0.0f && ignore_z && previous_position != NULL &&
                    (asset->required_features &
                     NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES) != 0 &&
                    asset->extension != NULL &&
                    i < asset->extension->wall_collision_box_count
                ? &asset->extension->wall_collision_boxes[i]
                : NULL;
        float x0, y0, x1, y1, dx, dy, length_sq, t;
        float bottom0, bottom1, top0, top1;
        float min_x, max_x, min_y, max_y, min_z, max_z;
        float closest_x, closest_y, bottom, top, closest_z;
        float nx, ny, nz, distance_sq, distance, penetration;
        float plane_nx, plane_ny, plane_length, side, inward_speed;
        bool two_sided;
        if ((wall->flags & NATIVE_COURSE_WALL_COLLIDABLE) == 0) continue;
        if (box != NULL) {
            arcade_axis_mask |= arcade_wall_box_axes(
                wall, box, &attempted_position, velocity);
            continue;
        }
        x0 = native_course_q_to_float(wall->x0_q);
        y0 = native_course_q_to_float(wall->y0_q);
        x1 = native_course_q_to_float(wall->x1_q);
        y1 = native_course_q_to_float(wall->y1_q);
        bottom0 = native_course_q_to_float(wall->bottom0_q);
        bottom1 = native_course_q_to_float(wall->bottom1_q);
        top0 = native_course_q_to_float(wall->top0_q);
        top1 = native_course_q_to_float(wall->top1_q);

        /*
         * Most authored barriers are far from the marble.  Reject them with
         * a conservative wall-envelope test before paying for segment
         * projection, division and square roots.  Include all four vertical
         * endpoints so this remains conservative even for malformed/crossed
         * height ranges; the narrow phase below retains the exact semantics.
         */
        min_x = fminf(x0, x1);
        max_x = fmaxf(x0, x1);
        min_y = fminf(y0, y1);
        max_y = fmaxf(y0, y1);
        min_z = fminf(fminf(bottom0, bottom1), fminf(top0, top1));
        max_z = fmaxf(fmaxf(bottom0, bottom1), fmaxf(top0, top1));
        if (position->x + radius < min_x ||
            position->x - radius > max_x ||
            position->y + radius < min_y ||
            position->y - radius > max_y ||
            (!ignore_z &&
             (position->z + radius < min_z ||
              position->z - radius > max_z))) {
            continue;
        }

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
        bottom = bottom0 + (bottom1 - bottom0) * t;
        top = top0 + (top1 - top0) * t;
        if (top < bottom) {
            float swap = top;
            top = bottom;
            bottom = swap;
        }
        closest_z = ignore_z
                        ? position->z
                        : fminf(fmaxf(position->z, bottom), top);
        nx = position->x - closest_x;
        ny = position->y - closest_y;
        nz = position->z - closest_z;

        plane_length = sqrtf(length_sq);
        /* Match wall_face winding: a->b->top has horizontal normal (dy,-dx). */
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
        inward_speed = velocity->x * nx + velocity->y * ny + velocity->z * nz;
        if (inward_speed < 0.0f) {
            float impulse = (1.0f + restitution) * inward_speed;
            velocity->x -= nx * impulse;
            velocity->y -= ny * impulse;
            velocity->z -= nz * impulse;
        }
        collided = true;
    }
    if ((arcade_axis_mask & ARCADE_WALL_AXIS_X) != 0) {
        position->x = previous_position->x;
        velocity->x = -velocity->x;
        collided = true;
    }
    if ((arcade_axis_mask & ARCADE_WALL_AXIS_Y) != 0) {
        position->y = previous_position->y;
        velocity->y = -velocity->y;
        collided = true;
    }
    return collided;
}

bool native_course_resolve_sphere_walls(const NativeCourseAsset *asset,
                                        NativeCourseVec3 *position,
                                        NativeCourseVec3 *velocity,
                                        float radius)
{
    return resolve_sphere_walls_response(asset, NULL, position, velocity,
                                         radius, 0.0f, false);
}

static NativeCourseVec3 course_vec3_sub(NativeCourseVec3 a,
                                        NativeCourseVec3 b)
{
    return (NativeCourseVec3){a.x - b.x, a.y - b.y, a.z - b.z};
}

static NativeCourseVec3 course_vec3_add_scaled(NativeCourseVec3 a,
                                               NativeCourseVec3 b,
                                               float scale)
{
    return (NativeCourseVec3){a.x + b.x * scale,
                              a.y + b.y * scale,
                              a.z + b.z * scale};
}

static float course_vec3_dot(NativeCourseVec3 a, NativeCourseVec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static NativeCourseVec3 face_vertex(const NativeCourseFace *face, int index)
{
    return (NativeCourseVec3){
        native_course_q_to_float(face->vertices_q[index].x),
        native_course_q_to_float(face->vertices_q[index].y),
        native_course_q_to_float(face->vertices_q[index].z),
    };
}

/* Ericson's region tests, with no allocation and stable branch order. */
static bool closest_point_on_triangle(NativeCourseVec3 point,
                                      NativeCourseVec3 a,
                                      NativeCourseVec3 b,
                                      NativeCourseVec3 c,
                                      NativeCourseVec3 *closest)
{
    NativeCourseVec3 ab = course_vec3_sub(b, a);
    NativeCourseVec3 ac = course_vec3_sub(c, a);
    NativeCourseVec3 ap = course_vec3_sub(point, a);
    float d1 = course_vec3_dot(ab, ap);
    float d2 = course_vec3_dot(ac, ap);
    NativeCourseVec3 bp;
    NativeCourseVec3 cp;
    float d3;
    float d4;
    float d5;
    float d6;
    float va;
    float vb;
    float vc;
    if (closest == NULL) return false;
    if (d1 <= 0.0f && d2 <= 0.0f) {
        *closest = a;
        return true;
    }
    bp = course_vec3_sub(point, b);
    d3 = course_vec3_dot(ab, bp);
    d4 = course_vec3_dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) {
        *closest = b;
        return true;
    }
    vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        float v = d1 / (d1 - d3);
        *closest = course_vec3_add_scaled(a, ab, v);
        return true;
    }
    cp = course_vec3_sub(point, c);
    d5 = course_vec3_dot(ab, cp);
    d6 = course_vec3_dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) {
        *closest = c;
        return true;
    }
    vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        float w = d2 / (d2 - d6);
        *closest = course_vec3_add_scaled(a, ac, w);
        return true;
    }
    va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) {
        NativeCourseVec3 bc = course_vec3_sub(c, b);
        float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        *closest = course_vec3_add_scaled(b, bc, w);
        return true;
    }
    {
        float sum = va + vb + vc;
        float inverse;
        float v;
        float w;
        if (!(fabsf(sum) > FLT_MIN) || !isfinite(sum)) return false;
        inverse = 1.0f / sum;
        v = vb * inverse;
        w = vc * inverse;
        *closest = course_vec3_add_scaled(
            course_vec3_add_scaled(a, ab, v), ac, w);
    }
    return true;
}

static bool resolve_sphere_face(const NativeCourseFace *face,
                                NativeCourseVec3 *position,
                                NativeCourseVec3 *velocity,
                                float radius,
                                float restitution)
{
    NativeCourseVec3 a;
    NativeCourseVec3 b;
    NativeCourseVec3 c;
    NativeCourseVec3 normal;
    NativeCourseVec3 response_normal;
    NativeCourseVec3 closest;
    NativeCourseVec3 delta;
    float min_x;
    float max_x;
    float min_y;
    float max_y;
    float min_z;
    float max_z;
    float side;
    float distance_sq;
    float distance;
    float inward_speed;
    if (face == NULL || position == NULL || velocity == NULL ||
        (face->flags & NATIVE_COURSE_FACE_COLLIDABLE) == 0) {
        return false;
    }
    a = face_vertex(face, 0);
    b = face_vertex(face, 1);
    c = face_vertex(face, 2);
    min_x = fminf(a.x, fminf(b.x, c.x));
    max_x = fmaxf(a.x, fmaxf(b.x, c.x));
    min_y = fminf(a.y, fminf(b.y, c.y));
    max_y = fmaxf(a.y, fmaxf(b.y, c.y));
    min_z = fminf(a.z, fminf(b.z, c.z));
    max_z = fmaxf(a.z, fmaxf(b.z, c.z));
    if (position->x + radius < min_x || position->x - radius > max_x ||
        position->y + radius < min_y || position->y - radius > max_y ||
        position->z + radius < min_z || position->z - radius > max_z) {
        return false;
    }
    normal = normalized_cross(face);
    if (normal.x == 0.0f && normal.y == 0.0f && normal.z == 0.0f) {
        return false;
    }
    side = (position->x - a.x) * normal.x +
           (position->y - a.y) * normal.y +
           (position->z - a.z) * normal.z;
    if ((face->flags & NATIVE_COURSE_FACE_TWO_SIDED) == 0 && side < 0.0f) {
        return false;
    }
    response_normal = normal;
    if ((face->flags & NATIVE_COURSE_FACE_TWO_SIDED) != 0 && side < 0.0f) {
        response_normal.x = -response_normal.x;
        response_normal.y = -response_normal.y;
        response_normal.z = -response_normal.z;
    }
    if (!closest_point_on_triangle(*position, a, b, c, &closest)) {
        return false;
    }
    delta = course_vec3_sub(*position, closest);
    distance_sq = course_vec3_dot(delta, delta);
    if (!(distance_sq < radius * radius)) return false;
    distance = sqrtf(fmaxf(distance_sq, 0.0f));
    if (distance > 0.00001f) {
        float inverse = 1.0f / distance;
        normal.x = delta.x * inverse;
        normal.y = delta.y * inverse;
        normal.z = delta.z * inverse;
    } else if ((face->flags & NATIVE_COURSE_FACE_TWO_SIDED) != 0 &&
               side < 0.0f) {
        normal.x = -normal.x;
        normal.y = -normal.y;
        normal.z = -normal.z;
    }
    if (restitution > 0.0f) {
        *position = course_vec3_add_scaled(
            *position, response_normal, radius - fabsf(side));
        normal = response_normal;
    } else {
        *position = course_vec3_add_scaled(*position, normal,
                                           radius - distance);
    }
    inward_speed = course_vec3_dot(*velocity, normal);
    if (inward_speed < 0.0f) {
        *velocity = course_vec3_add_scaled(*velocity, normal,
                                           -(1.0f + restitution) *
                                               inward_speed);
    }
    return true;
}

static bool resolve_arcade_terrain_riser_face(
    const NativeCourseFace *face,
    const NativeCourseVec3 *previous_position,
    bool restore_previous_normal,
    float high_edge_z,
    NativeCourseVec3 *position, NativeCourseVec3 *velocity, float radius)
{
    NativeCourseVec3 a;
    NativeCourseVec3 b;
    NativeCourseVec3 c;
    NativeCourseVec3 normal;
    float min_x;
    float max_x;
    float min_y;
    float max_y;
    float min_z;
    float max_z;
    float side;
    float tangent;
    float tangent_min;
    float tangent_max;
    float xy_extent;
    float inward_speed;
    if (face == NULL || position == NULL || velocity == NULL ||
        (face->flags & NATIVE_COURSE_FACE_COLLIDABLE) == 0) {
        return false;
    }
    a = face_vertex(face, 0);
    b = face_vertex(face, 1);
    c = face_vertex(face, 2);
    normal = normalized_cross(face);
    if (fabsf(normal.z) > 0.0001f ||
        (fabsf(normal.x) < 0.9999f && fabsf(normal.y) < 0.9999f)) {
        return false;
    }
    xy_extent = restore_previous_normal ? 4.0f / 32.0f : radius;
    side = (position->x - a.x) * normal.x +
           (position->y - a.y) * normal.y +
           (position->z - a.z) * normal.z;
    if (side < 0.0f || !(side < xy_extent)) return false;

    min_x = fminf(a.x, fminf(b.x, c.x));
    max_x = fmaxf(a.x, fmaxf(b.x, c.x));
    min_y = fminf(a.y, fminf(b.y, c.y));
    max_y = fmaxf(a.y, fmaxf(b.y, c.y));
    min_z = fminf(a.z, fminf(b.z, c.z));
    max_z = fmaxf(a.z, fmaxf(b.z, c.z));
    if (position->z + radius <= min_z ||
        position->z - radius >= max_z) {
        return false;
    }
    if (fabsf(normal.x) > 0.9999f) {
        tangent = position->y;
        tangent_min = min_y;
        tangent_max = max_y;
    } else {
        tangent = position->x;
        tangent_min = min_x;
        tangent_max = max_x;
    }
    if (tangent <= tangent_min - xy_extent ||
        tangent >= tangent_max + xy_extent) {
        return false;
    }

    inward_speed = course_vec3_dot(*velocity, normal);
    if (restore_previous_normal) {
        const float minimum_edge_clearance = 4.0f / 32.0f;
        if (previous_position == NULL || inward_speed >= 0.0f ||
            high_edge_z - (position->z - radius) <
                minimum_edge_clearance) {
            return false;
        }
        if (fabsf(normal.x) > 0.9999f) {
            position->x = previous_position->x;
        } else {
            position->y = previous_position->y;
        }
        *velocity = course_vec3_add_scaled(
            *velocity, normal, -2.0f * inward_speed);
        return true;
    }

    *position = course_vec3_add_scaled(*position, normal, radius - side);
    if (inward_speed < 0.0f) {
        *velocity = course_vec3_add_scaled(
            *velocity, normal, -2.0f * inward_speed);
    }
    return true;
}

static bool terrain_riser_high_edge_z(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, int side,
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *position, float *edge_z)
{
    static const int corner_a[4] = {0, 1, 3, 2};
    static const int corner_b[4] = {1, 3, 2, 0};
    NativeCoursePointQ base[4];
    NativeCoursePointQ top[4];
    float tangent;
    float tangent_a;
    float tangent_b;
    float fraction;

    if (position == NULL || edge_z == NULL || side < 0 || side > 3 ||
        !cell_corners_q_with_overlay(asset, patch, cell_index, overlay,
                                     base, top, NULL, NULL)) {
        return false;
    }
    if (side == 1 || side == 3) {
        tangent = position->y;
        tangent_a = native_course_q_to_float(top[corner_a[side]].y);
        tangent_b = native_course_q_to_float(top[corner_b[side]].y);
    } else {
        tangent = position->x;
        tangent_a = native_course_q_to_float(top[corner_a[side]].x);
        tangent_b = native_course_q_to_float(top[corner_b[side]].x);
    }
    if (fabsf(tangent_b - tangent_a) <= 0.000001f) return false;
    fraction = (tangent - tangent_a) / (tangent_b - tangent_a);
    fraction = fminf(fmaxf(fraction, 0.0f), 1.0f);
    *edge_z = native_course_q_to_float(top[corner_a[side]].z) +
        (native_course_q_to_float(top[corner_b[side]].z) -
         native_course_q_to_float(top[corner_a[side]].z)) * fraction;
    return isfinite(*edge_z);
}

static bool resolve_grid_barrier_kind(const NativeCourseAsset *asset,
                                      const NativeCourseCornerOverlay *overlay,
                                      const NativeCourseVec3 *previous_position,
                                      NativeCourseVec3 *position,
                                      NativeCourseVec3 *velocity,
                                      float radius,
                                      uint16_t face_kind,
                                      float restitution,
                                      bool terrain_step_authority)
{
    bool collided = false;
    for (size_t patch_index = 0; patch_index < asset->patch_count;
         ++patch_index) {
        const NativeCoursePatch *patch = &asset->patches[patch_index];
        double pitch;
        double local_min_x;
        double local_max_x;
        double local_min_y;
        double local_max_y;
        int first_column;
        int last_column;
        int first_row;
        int last_row;
        uint16_t face_count;
        if (patch->columns == 0 || patch->rows == 0 ||
            patch->cell_size_q == 0 ||
            (face_kind == NATIVE_COURSE_FACE_UNDERSIDE &&
             ((patch->flags & NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) == 0 ||
              patch->deck_thickness_q == 0))) {
            continue;
        }
        pitch = native_course_q_to_double(patch->cell_size_q);
        local_min_x = ((double)position->x - radius -
                       native_course_q_to_double(patch->origin_x_q)) / pitch;
        local_max_x = ((double)position->x + radius -
                       native_course_q_to_double(patch->origin_x_q)) / pitch;
        local_min_y = ((double)position->y - radius -
                       native_course_q_to_double(patch->origin_y_q)) / pitch;
        local_max_y = ((double)position->y + radius -
                       native_course_q_to_double(patch->origin_y_q)) / pitch;
        if (local_max_x < 0.0 || local_max_y < 0.0 ||
            local_min_x > patch->columns || local_min_y > patch->rows) {
            continue;
        }
        first_column = local_min_x <= 0.0
                           ? 0 : (int)floor(local_min_x);
        last_column = local_max_x >= patch->columns
                          ? (int)patch->columns - 1
                          : (int)floor(local_max_x);
        first_row = local_min_y <= 0.0 ? 0 : (int)floor(local_min_y);
        last_row = local_max_y >= patch->rows
                       ? (int)patch->rows - 1
                       : (int)floor(local_max_y);
        face_count = face_kind == NATIVE_COURSE_FACE_UNDERSIDE ? 2 : 8;
        for (int row = first_row; row <= last_row; ++row) {
            for (int column = first_column; column <= last_column; ++column) {
                uint32_t cell_index =
                    (uint32_t)row * patch->columns + (uint32_t)column;
                if ((face_kind == NATIVE_COURSE_FACE_WALL_COLUMN &&
                     !cell_is_collision_wall_column(asset, patch,
                                                    cell_index)) ||
                    (face_kind == NATIVE_COURSE_FACE_TERRAIN_RISER &&
                     !cell_is_collision_terrain(asset, patch, cell_index))) {
                    continue;
                }
                for (uint16_t subindex = 0; subindex < face_count;
                     ++subindex) {
                    NativeCourseFace face;
                    bool physical_zero_neighbor = false;
                    float high_edge_z = 0.0f;
                    bool exists;
                    if (face_kind == NATIVE_COURSE_FACE_UNDERSIDE) {
                        exists = underside_face_with_overlay(
                            asset, patch, cell_index, subindex, overlay,
                            &face);
                    } else if (face_kind == NATIVE_COURSE_FACE_WALL_COLUMN) {
                        exists = wall_column_face_with_overlay_internal(
                            asset, patch, cell_index, subindex, overlay,
                            &face);
                    } else {
                        exists = terrain_riser_face_with_overlay_internal(
                            asset, patch, cell_index, subindex, overlay,
                            restitution > 0.0f,
                            &physical_zero_neighbor, &face);
                    }
                    /*
                     * Exact terrain-step evaluation is the sole authority for
                     * visible-neighbour height changes.  A raw-zero neighbour
                     * has no ROM floor word, so retain its separate physical
                     * confinement face on the arcade response path.
                     */
                    if (exists && terrain_step_authority &&
                        face_kind == NATIVE_COURSE_FACE_TERRAIN_RISER &&
                        !physical_zero_neighbor) {
                        continue;
                    }
                    if (exists) {
                        bool hit;
                        if (face_kind == NATIVE_COURSE_FACE_TERRAIN_RISER &&
                            restitution > 0.0f) {
                            bool edge_known = !physical_zero_neighbor ||
                                terrain_riser_high_edge_z(
                                    asset, patch, cell_index,
                                    subindex / 2, overlay,
                                    position, &high_edge_z);
                            hit = edge_known &&
                                resolve_arcade_terrain_riser_face(
                                    &face, previous_position,
                                    physical_zero_neighbor, high_edge_z,
                                    position, velocity, radius);
                        } else {
                            hit = resolve_sphere_face(
                                &face, position, velocity, radius,
                                restitution);
                        }
                        if (hit) collided = true;
                    }
                }
            }
        }
    }
    return collided;
}

static bool resolve_sphere_barriers_response(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius, bool arcade_response,
    bool exact_support_authority, bool exact_contact_z_valid,
    int16_t exact_contact_z_word, NativeCourseBarrierResult *result)
{
    uint8_t terrain_step_axes;
    bool terrain_step_authority;
    bool collided = false;
    if (result != NULL) memset(result, 0, sizeof(*result));
    if (asset == NULL || position == NULL || velocity == NULL ||
        !isfinite(position->x) || !isfinite(position->y) ||
        !isfinite(position->z) || !isfinite(velocity->x) ||
        !isfinite(velocity->y) || !isfinite(velocity->z) ||
        (arcade_response &&
         (previous_position == NULL ||
          !isfinite(previous_position->x) ||
          !isfinite(previous_position->y) ||
          !isfinite(previous_position->z))) ||
        !isfinite(radius) || radius <= 0.0f) {
        return false;
    }
    terrain_step_authority = native_course_arcade_support_available(asset) &&
        ((asset->required_features &
          NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) != 0 ||
         exact_support_authority);
    terrain_step_axes = resolve_arcade_terrain_steps(
        asset, overlay, previous_position, position, velocity, radius,
        terrain_step_authority, exact_contact_z_valid,
        exact_contact_z_word);
    if (terrain_step_axes != 0) {
        collided = true;
        if (result != NULL) {
            result->terrain_step_axes = terrain_step_axes;
            result->terrain_step_position = *position;
        }
    }
    /*
     * Three bounded derived-face passes settle edge/corner projections while
     * keeping iteration deterministic.  Each call recomputes its direct-grid
     * candidate bounds from the position produced by the preceding pass.
     */
    for (int pass = 0; pass < 3; ++pass) {
        if (resolve_grid_barrier_kind(asset, overlay, previous_position,
                                      position, velocity, radius,
                                      NATIVE_COURSE_FACE_UNDERSIDE, 0.0f,
                                      terrain_step_authority)) {
            collided = true;
        }
        if (resolve_grid_barrier_kind(asset, overlay, previous_position,
                                      position, velocity, radius,
                                      NATIVE_COURSE_FACE_WALL_COLUMN,
                                      arcade_response ? 1.0f : 0.0f,
                                      terrain_step_authority)) {
            collided = true;
        }
        if (resolve_grid_barrier_kind(asset, overlay, previous_position,
                                      position, velocity, radius,
                                      NATIVE_COURSE_FACE_TERRAIN_RISER,
                                      arcade_response ? 1.0f : 0.0f,
                                      terrain_step_authority)) {
            collided = true;
        }
    }
    /* Resolve authored walls exactly once after the derived-face passes. */
    if (resolve_sphere_walls_response(
            asset, previous_position, position, velocity, radius,
            arcade_response ? 1.0f : 0.0f, arcade_response)) {
        collided = true;
    }
    return collided;
}

bool native_course_resolve_sphere_barriers_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeCourseVec3 *position, NativeCourseVec3 *velocity, float radius)
{
    return resolve_sphere_barriers_response(
        asset, overlay, NULL, position, velocity, radius, false, false, false,
        0, NULL);
}

bool native_course_resolve_sphere_barriers_with_overlay_result(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeCourseVec3 *position, NativeCourseVec3 *velocity, float radius,
    NativeCourseBarrierResult *result)
{
    return resolve_sphere_barriers_response(
        asset, overlay, NULL, position, velocity, radius, false, false, false,
        0, result);
}

bool native_course_resolve_arcade_sphere_barriers_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius)
{
    return resolve_sphere_barriers_response(
        asset, overlay, previous_position, position, velocity, radius, true,
        false, false, 0, NULL);
}

bool native_course_resolve_arcade_sphere_barriers_with_overlay_result(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius,
    NativeCourseBarrierResult *result)
{
    return resolve_sphere_barriers_response(
        asset, overlay, previous_position, position, velocity, radius, true,
        false, false, 0, result);
}

bool native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius, int16_t exact_contact_z_word,
    NativeCourseBarrierResult *result)
{
    bool exact_support_authority =
        native_course_arcade_support_available(asset);
    return resolve_sphere_barriers_response(
        asset, overlay, previous_position, position, velocity, radius, true,
        exact_support_authority, true, exact_contact_z_word, result);
}

bool native_course_resolve_sphere_barriers(const NativeCourseAsset *asset,
                                           NativeCourseVec3 *position,
                                           NativeCourseVec3 *velocity,
                                           float radius)
{
    return native_course_resolve_sphere_barriers_with_overlay(
        asset, NULL, position, velocity, radius);
}

static void hash_byte(uint64_t *hash, uint8_t value)
{
    *hash ^= value;
    *hash *= UINT64_C(1099511628211);
}

static void hash_u16(uint64_t *hash, uint16_t value)
{
    hash_byte(hash, (uint8_t)value);
    hash_byte(hash, (uint8_t)(value >> 8));
}

static void hash_u32(uint64_t *hash, uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8) {
        hash_byte(hash, (uint8_t)(value >> shift));
    }
}

static void hash_u64(uint64_t *hash, uint64_t value)
{
    for (unsigned shift = 0; shift < 64; shift += 8) {
        hash_byte(hash, (uint8_t)(value >> shift));
    }
}

static void hash_count(uint64_t *hash, size_t value)
{
    hash_u64(hash, (uint64_t)value);
}

uint64_t native_course_content_hash(const NativeCourseAsset *asset)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    if (asset == NULL) return 0;
    hash_u32(&hash, asset->magic);
    hash_u16(&hash, asset->version_major);
    hash_u16(&hash, asset->version_minor);
    hash_u16(&hash, asset->q_shift);
    hash_u16(&hash, asset->region_count);
    hash_u32(&hash, asset->required_features);
    hash_u32(&hash, asset->course_id);
    hash_count(&hash, asset->name_length);
    if (asset->name != NULL) {
        for (size_t i = 0; i < asset->name_length; ++i) {
            hash_byte(&hash, (uint8_t)asset->name[i]);
        }
    }
    hash_u32(&hash, (uint32_t)asset->bounds_min_x_q);
    hash_u32(&hash, (uint32_t)asset->bounds_min_y_q);
    hash_u32(&hash, (uint32_t)asset->bounds_min_z_q);
    hash_u32(&hash, (uint32_t)asset->bounds_max_x_q);
    hash_u32(&hash, (uint32_t)asset->bounds_max_y_q);
    hash_u32(&hash, (uint32_t)asset->bounds_max_z_q);
    hash_count(&hash, asset->type_count);
    hash_count(&hash, asset->patch_count);
    hash_count(&hash, asset->height_delta_count);
    hash_count(&hash, asset->cell_count);
    hash_count(&hash, asset->wall_count);
    hash_count(&hash, asset->anchor_count);
    hash_count(&hash, asset->route_count);
    if ((asset->required_features & NATIVE_COURSE_FEATURE_CELL_CORNERS) != 0) {
        hash_count(&hash, asset->cell_corner_delta_count);
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_CELL_CORNERS_I32) != 0) {
        hash_count(&hash, asset->extension != NULL
                              ? asset->extension->cell_corner_delta_q32_count
                              : 0);
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_RENDER_MASKS) != 0) {
        hash_count(&hash, asset->extension != NULL
                              ? asset->extension->render_triangle_mask_count
                              : 0);
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0) {
        hash_count(&hash, asset->extension != NULL
                              ? asset->extension->patch_extension_count
                              : 0);
    }
    if ((asset->required_features &
         NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES) != 0) {
        hash_count(&hash, asset->extension != NULL
                              ? asset->extension->wall_collision_box_count
                              : 0);
    }
    for (size_t i = 0; i < asset->type_count; ++i) {
        const NativeCourseType *value = &asset->types[i];
        hash_u16(&hash, value->id);
        hash_u16(&hash, value->material_id);
        hash_u16(&hash, value->render_style_id);
        hash_u16(&hash, (uint16_t)value->wall_height_q);
        hash_u32(&hash, value->flags);
    }
    for (size_t i = 0; i < asset->patch_count; ++i) {
        const NativeCoursePatch *value = &asset->patches[i];
        hash_u32(&hash, value->id);
        hash_u16(&hash, (uint16_t)value->layer);
        hash_u16(&hash, value->columns);
        hash_u16(&hash, value->rows);
        hash_u16(&hash, value->cell_size_q);
        hash_u16(&hash, value->deck_thickness_q);
        hash_u16(&hash, value->style_id);
        hash_u16(&hash, value->flags);
        hash_u32(&hash, (uint32_t)value->origin_x_q);
        hash_u32(&hash, (uint32_t)value->origin_y_q);
        hash_u32(&hash, (uint32_t)value->origin_z_q);
        hash_u32(&hash, value->height_offset);
        hash_u32(&hash, value->height_count);
        if ((asset->required_features &
             (NATIVE_COURSE_FEATURE_CELL_CORNERS |
              NATIVE_COURSE_FEATURE_CELL_CORNERS_I32)) != 0) {
            hash_u32(&hash, value->corner_height_offset);
            hash_u32(&hash, value->corner_height_count);
        }
        hash_u32(&hash, value->cell_offset);
        hash_u32(&hash, value->cell_count);
    }
    for (size_t i = 0; i < asset->height_delta_count; ++i) {
        hash_u16(&hash, (uint16_t)asset->height_deltas_q[i]);
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_CELL_CORNERS) != 0) {
        for (size_t i = 0; i < asset->cell_corner_delta_count; ++i) {
            hash_u16(&hash, (uint16_t)asset->cell_corner_deltas_q[i]);
        }
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_CELL_CORNERS_I32) != 0 &&
        asset->extension != NULL) {
        for (size_t i = 0;
             i < asset->extension->cell_corner_delta_q32_count; ++i) {
            hash_u32(&hash,
                     (uint32_t)asset->extension->cell_corner_deltas_q32[i]);
        }
    }
    for (size_t i = 0; i < asset->cell_count; ++i) {
        const NativeCourseCell *value = &asset->cells[i];
        hash_u16(&hash, value->region_id);
        hash_u16(&hash, value->type_id);
        hash_u16(&hash, value->flags);
        hash_byte(&hash, value->triangle_mask);
        hash_byte(&hash, value->diagonal);
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_RENDER_MASKS) != 0 &&
        asset->extension != NULL) {
        for (size_t i = 0;
             i < asset->extension->render_triangle_mask_count; ++i) {
            hash_byte(&hash, asset->extension->render_triangle_masks[i]);
        }
    }
    if ((asset->required_features & NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0 &&
        asset->extension != NULL) {
        for (size_t i = 0;
             i < asset->extension->patch_extension_count; ++i) {
            const NativeCoursePatchExtension *value =
                &asset->extension->patch_extensions[i];
            hash_u32(&hash, (uint32_t)value->zero_sentinel_delta_q);
            hash_u16(&hash, value->flags);
        }
    }
    for (size_t i = 0; i < asset->wall_count; ++i) {
        const NativeCourseWall *value = &asset->walls[i];
        hash_u32(&hash, value->id);
        hash_u32(&hash, value->patch_id);
        hash_u16(&hash, value->type_id);
        hash_u16(&hash, value->region_id);
        hash_u16(&hash, value->flags);
        hash_byte(&hash, value->winding);
        hash_u32(&hash, (uint32_t)value->x0_q);
        hash_u32(&hash, (uint32_t)value->y0_q);
        hash_u32(&hash, (uint32_t)value->x1_q);
        hash_u32(&hash, (uint32_t)value->y1_q);
        hash_u32(&hash, (uint32_t)value->bottom0_q);
        hash_u32(&hash, (uint32_t)value->bottom1_q);
        hash_u32(&hash, (uint32_t)value->top0_q);
        hash_u32(&hash, (uint32_t)value->top1_q);
    }
    if ((asset->required_features &
         NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES) != 0 &&
        asset->extension != NULL) {
        for (size_t i = 0;
             i < asset->extension->wall_collision_box_count; ++i) {
            const NativeCourseWallCollisionBox *value =
                &asset->extension->wall_collision_boxes[i];
            hash_u32(&hash, (uint32_t)value->min_x_q);
            hash_u32(&hash, (uint32_t)value->min_y_q);
            hash_u32(&hash, (uint32_t)value->max_x_q);
            hash_u32(&hash, (uint32_t)value->max_y_q);
        }
    }
    for (size_t i = 0; i < asset->anchor_count; ++i) {
        const NativeCourseAnchor *value = &asset->anchors[i];
        hash_u32(&hash, value->id);
        hash_u32(&hash, value->patch_id);
        hash_u16(&hash, value->source_type);
        hash_u16(&hash, value->kind);
        hash_u16(&hash, value->region_id);
        hash_u16(&hash, value->yaw_turn_q);
        hash_u16(&hash, value->flags);
        hash_u32(&hash, (uint32_t)value->x_q);
        hash_u32(&hash, (uint32_t)value->y_q);
        hash_u32(&hash, (uint32_t)value->z_q);
        for (int p = 0; p < 4; ++p) {
            hash_u32(&hash, (uint32_t)value->parameters[p]);
        }
    }
    for (size_t i = 0; i < asset->route_count; ++i) {
        const NativeCourseRouteNode *value = &asset->route[i];
        hash_u32(&hash, value->patch_id);
        hash_u16(&hash, value->region_id);
        hash_u16(&hash, value->radius_q);
        hash_u16(&hash, value->flags);
        hash_u32(&hash, (uint32_t)value->x_q);
        hash_u32(&hash, (uint32_t)value->y_q);
        hash_u32(&hash, (uint32_t)value->z_q);
    }
    return hash;
}

static bool patch_bounds(const NativeCoursePatch *patch,
                         int32_t *max_x, int32_t *max_y)
{
    return add_i32_u32(patch->origin_x_q,
                       (uint64_t)patch->columns * patch->cell_size_q, max_x) &&
           add_i32_u32(patch->origin_y_q,
                       (uint64_t)patch->rows * patch->cell_size_q, max_y);
}

static bool rectangles_overlap(int32_t a0x, int32_t a0y,
                               int32_t a1x, int32_t a1y,
                               int32_t b0x, int32_t b0y,
                               int32_t b1x, int32_t b1y)
{
    return a0x < b1x && b0x < a1x && a0y < b1y && b0y < a1y;
}

static bool patches_have_ambiguous_overlap(const NativeCourseAsset *asset,
                                           const NativeCoursePatch *a,
                                           const NativeCoursePatch *b)
{
    int32_t a_max_x;
    int32_t a_max_y;
    int32_t b_max_x;
    int32_t b_max_y;
    int32_t min_x;
    int32_t min_y;
    int32_t max_x;
    int32_t max_y;
    if (!patch_bounds(a, &a_max_x, &a_max_y) ||
        !patch_bounds(b, &b_max_x, &b_max_y) ||
        !rectangles_overlap(a->origin_x_q, a->origin_y_q, a_max_x, a_max_y,
                            b->origin_x_q, b->origin_y_q, b_max_x, b_max_y)) {
        return false;
    }
    min_x = a->origin_x_q > b->origin_x_q ? a->origin_x_q : b->origin_x_q;
    min_y = a->origin_y_q > b->origin_y_q ? a->origin_y_q : b->origin_y_q;
    max_x = a_max_x < b_max_x ? a_max_x : b_max_x;
    max_y = a_max_y < b_max_y ? a_max_y : b_max_y;
    for (int32_t y = min_y; y < max_y; y += NATIVE_COURSE_V1_CELL_SIZE_Q) {
        for (int32_t x = min_x; x < max_x; x += NATIVE_COURSE_V1_CELL_SIZE_Q) {
            uint32_t a_column = (uint32_t)((x - a->origin_x_q) /
                                           a->cell_size_q);
            uint32_t a_row = (uint32_t)((y - a->origin_y_q) /
                                        a->cell_size_q);
            uint32_t b_column = (uint32_t)((x - b->origin_x_q) /
                                           b->cell_size_q);
            uint32_t b_row = (uint32_t)((y - b->origin_y_q) /
                                        b->cell_size_q);
            const NativeCourseCell *a_cell;
            const NativeCourseCell *b_cell;
            uint32_t a_index = a_row * a->columns + a_column;
            uint32_t b_index = b_row * b->columns + b_column;
            if (patch_cell(asset, a, a_index, &a_cell) &&
                patch_cell(asset, b, b_index, &b_cell) &&
                a_cell->triangle_mask != 0 && b_cell->triangle_mask != 0) {
                return true;
            }
        }
    }
    return false;
}

static bool cell_height_range(const NativeCourseAsset *asset,
                              const NativeCoursePatch *patch,
                              uint32_t cell_index,
                              int32_t *minimum, int32_t *maximum)
{
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    int32_t heights_q[4];
    int32_t low = INT32_MAX;
    int32_t high = INT32_MIN;
    int32_t raise = 0;
    if (!patch_cell(asset, patch, cell_index, &cell) ||
        cell->triangle_mask == 0) {
        return false;
    }
    type = find_type(asset, cell->type_id);
    if (type == NULL) return false;
    if ((type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0) {
        raise = type->wall_height_q;
    }
    if (!patch_cell_heights(asset, patch, cell_index, heights_q)) return false;
    for (int i = 0; i < 4; ++i) {
        int32_t value;
        int64_t raised = (int64_t)heights_q[i] + raise;
        if (raised < INT32_MIN || raised > INT32_MAX) return false;
        value = (int32_t)raised;
        if (value < low) low = value;
        if (value > high) high = value;
    }
    *minimum = low;
    *maximum = high;
    return true;
}

static bool patches_have_clearance(const NativeCourseAsset *asset,
                                   const NativeCoursePatch *a,
                                   const NativeCoursePatch *b)
{
    const NativeCoursePatch *lower = a->layer < b->layer ? a : b;
    const NativeCoursePatch *upper = a->layer < b->layer ? b : a;
    int32_t lower_max_x;
    int32_t lower_max_y;
    int32_t upper_max_x;
    int32_t upper_max_y;
    int32_t min_x;
    int32_t min_y;
    int32_t max_x;
    int32_t max_y;
    if (!patch_bounds(lower, &lower_max_x, &lower_max_y) ||
        !patch_bounds(upper, &upper_max_x, &upper_max_y) ||
        !rectangles_overlap(lower->origin_x_q, lower->origin_y_q,
                            lower_max_x, lower_max_y,
                            upper->origin_x_q, upper->origin_y_q,
                            upper_max_x, upper_max_y)) {
        return true;
    }
    min_x = lower->origin_x_q > upper->origin_x_q
                ? lower->origin_x_q : upper->origin_x_q;
    min_y = lower->origin_y_q > upper->origin_y_q
                ? lower->origin_y_q : upper->origin_y_q;
    max_x = lower_max_x < upper_max_x ? lower_max_x : upper_max_x;
    max_y = lower_max_y < upper_max_y ? lower_max_y : upper_max_y;
    for (int32_t y = min_y; y < max_y; y += NATIVE_COURSE_V1_CELL_SIZE_Q) {
        for (int32_t x = min_x; x < max_x; x += NATIVE_COURSE_V1_CELL_SIZE_Q) {
            uint32_t lower_column = (uint32_t)((x - lower->origin_x_q) /
                                               lower->cell_size_q);
            uint32_t lower_row = (uint32_t)((y - lower->origin_y_q) /
                                            lower->cell_size_q);
            uint32_t upper_column = (uint32_t)((x - upper->origin_x_q) /
                                               upper->cell_size_q);
            uint32_t upper_row = (uint32_t)((y - upper->origin_y_q) /
                                            upper->cell_size_q);
            uint32_t lower_index = lower_row * lower->columns + lower_column;
            uint32_t upper_index = upper_row * upper->columns + upper_column;
            int32_t lower_min;
            int32_t lower_max;
            int32_t upper_min;
            int32_t upper_max;
            int64_t underside;
            (void)lower_min;
            (void)upper_max;
            if (!cell_height_range(asset, lower, lower_index,
                                   &lower_min, &lower_max) ||
                !cell_height_range(asset, upper, upper_index,
                                   &upper_min, &upper_max)) {
                continue;
            }
            underside = (int64_t)upper_min - upper->deck_thickness_q;
            if (underside - lower_max <
                NATIVE_COURSE_MIN_UNDERPASS_CLEARANCE_Q) {
                return false;
            }
        }
    }
    return true;
}

static bool validate_face_slope(const NativeCourseAsset *asset,
                                const NativeCoursePatch *patch,
                                uint32_t cell_index, uint16_t subindex)
{
    NativeCourseFace face;
    NativeCourseVec3 normal;
    if (!top_face(asset, patch, cell_index, subindex, &face)) return true;
    normal = normalized_cross(&face);
    if (!(normal.z > 0)) return false;
    if ((patch->flags & (NATIVE_COURSE_PATCH_CELL_CORNERS |
                         NATIVE_COURSE_PATCH_CELL_CORNERS_I32)) != 0) {
        /* Arcade FUN_1CC62 accepts both fixed-diagonal planes at any slope. */
        return true;
    }
    return hypot((double)normal.x, (double)normal.y) /
               (double)normal.z <= maximum_walkable_slope;
}

bool native_course_validate(const NativeCourseAsset *asset,
                            NativeCourseValidationResult *result)
{
    bool found_goal = false;
    bool found_cell_corners = false;
    bool found_cell_corners_i32 = false;
    if (result != NULL) *result = (NativeCourseValidationResult){0, 0, 0};
    if (asset == NULL) {
        validation_result(result, NATIVE_COURSE_INVALID_NULL, 0, 0);
        return false;
    }
    if (asset->magic != NATIVE_COURSE_MAGIC ||
        asset->version_major != NATIVE_COURSE_VERSION_MAJOR ||
        asset->version_minor > NATIVE_COURSE_VERSION_MINOR_EXTENDED) {
        validation_result(result, NATIVE_COURSE_INVALID_VERSION,
                          asset->version_major, asset->version_minor);
        return false;
    }
    if ((asset->required_features &
         ~(uint32_t)NATIVE_COURSE_SUPPORTED_FEATURES) != 0) {
        validation_result(result, NATIVE_COURSE_INVALID_FEATURES, 0,
                          asset->required_features &
                              ~(uint32_t)NATIVE_COURSE_SUPPORTED_FEATURES);
        return false;
    }
    if ((((asset->required_features &
           NATIVE_COURSE_FEATURE_CELL_CORNERS_I32) != 0) !=
         ((asset->required_features &
           NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0)) ||
        ((asset->required_features &
          NATIVE_COURSE_FEATURE_CELL_CORNERS_I32) != 0 &&
         (asset->required_features &
          NATIVE_COURSE_FEATURE_RENDER_MASKS) == 0)) {
        validation_result(result, NATIVE_COURSE_INVALID_FEATURES, 0,
                          asset->required_features);
        return false;
    }
    if ((asset->version_minor == NATIVE_COURSE_VERSION_MINOR &&
         (asset->extension != NULL ||
          (asset->required_features &
           (NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
            NATIVE_COURSE_FEATURE_RENDER_MASKS |
            NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
            NATIVE_COURSE_FEATURE_TERRAIN_RISERS |
            NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES |
            NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS)) != 0)) ||
        (asset->version_minor == NATIVE_COURSE_VERSION_MINOR_EXTENDED &&
         asset->extension == NULL)) {
        validation_result(result, NATIVE_COURSE_INVALID_FEATURES, 0,
                          asset->required_features);
        return false;
    }
    if (asset->q_shift != NATIVE_COURSE_Q_SHIFT ||
        asset->course_id < NATIVE_COURSE_ID_PRACTICE ||
        asset->course_id > NATIVE_COURSE_ID_ULTIMATE ||
        asset->name == NULL || asset->name_length == 0 ||
        asset->name_length > 127 ||
        asset->bounds_min_x_q >= asset->bounds_max_x_q ||
        asset->bounds_min_y_q >= asset->bounds_max_y_q ||
        asset->bounds_min_z_q >= asset->bounds_max_z_q ||
        asset->region_count == 0) {
        validation_result(result, NATIVE_COURSE_INVALID_BOUNDS, 0, 0);
        return false;
    }
    for (size_t i = 0; i < asset->name_length; ++i) {
        if (asset->name[i] == '\0') {
            validation_result(result, NATIVE_COURSE_INVALID_BOUNDS, i, 0);
            return false;
        }
    }
    if (!array_present(asset->types, asset->type_count) ||
        !array_present(asset->patches, asset->patch_count) ||
        !array_present(asset->height_deltas_q, asset->height_delta_count) ||
        !array_present(asset->cell_corner_deltas_q,
                       asset->cell_corner_delta_count) ||
        !array_present(asset->cells, asset->cell_count) ||
        !array_present(asset->walls, asset->wall_count) ||
        !array_present(asset->anchors, asset->anchor_count) ||
        !array_present(asset->route, asset->route_count) ||
        asset->type_count == 0 || asset->type_count > UINT16_MAX ||
        asset->patch_count == 0 ||
        asset->patch_count > NATIVE_COURSE_MAX_PATCHES ||
        asset->cell_count > NATIVE_COURSE_MAX_CELLS ||
        asset->anchor_count > NATIVE_COURSE_MAX_ANCHORS ||
        asset->route_count < 2 ||
        (((asset->required_features & NATIVE_COURSE_FEATURE_CELL_CORNERS) != 0) !=
         (asset->cell_corner_delta_count != 0))) {
        validation_result(result, NATIVE_COURSE_INVALID_ARRAY, 0, 0);
        return false;
    }
    if (asset->extension != NULL) {
        const NativeCourseExtension *extension = asset->extension;
        if (extension->byte_size != sizeof(*extension) ||
            extension->reserved != 0 ||
            !array_present(extension->cell_corner_deltas_q32,
                           extension->cell_corner_delta_q32_count) ||
            !array_present(extension->render_triangle_masks,
                           extension->render_triangle_mask_count) ||
            !array_present(extension->patch_extensions,
                           extension->patch_extension_count) ||
            !array_present(extension->wall_collision_boxes,
                           extension->wall_collision_box_count) ||
            (((asset->required_features &
               NATIVE_COURSE_FEATURE_CELL_CORNERS_I32) != 0) !=
             (extension->cell_corner_delta_q32_count != 0)) ||
            (((asset->required_features &
               NATIVE_COURSE_FEATURE_RENDER_MASKS) != 0) !=
             (extension->render_triangle_mask_count != 0)) ||
            (((asset->required_features &
               NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0) !=
             (extension->patch_extension_count != 0)) ||
            (((asset->required_features &
               NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES) != 0) !=
             (extension->wall_collision_box_count != 0)) ||
            (((asset->required_features &
               NATIVE_COURSE_FEATURE_RENDER_MASKS) != 0) &&
             extension->render_triangle_mask_count != asset->cell_count) ||
            (((asset->required_features &
               NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0) &&
             extension->patch_extension_count != asset->patch_count) ||
            (((asset->required_features &
               NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES) != 0) &&
             extension->wall_collision_box_count != asset->wall_count)) {
            validation_result(result, NATIVE_COURSE_INVALID_ARRAY, 0, 1);
            return false;
        }
    }
    if ((asset->required_features &
         NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) != 0) {
        const NativeCoursePatchExtension *step_extension = NULL;
        if ((asset->required_features &
             NATIVE_COURSE_FEATURE_TERRAIN_RISERS) != 0 ||
            step_patch(asset, &step_extension) == NULL) {
            validation_result(result, NATIVE_COURSE_INVALID_FEATURES, 0,
                              NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS);
            return false;
        }
    }
    for (size_t i = 0; i < asset->type_count; ++i) {
        const NativeCourseType *type = &asset->types[i];
        if (type->id != i ||
            (type->flags & ~(uint32_t)NATIVE_COURSE_TYPE_FLAG_MASK) != 0 ||
            (i == 0 && (type->flags != 0 || type->wall_height_q != 0)) ||
            ((type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0 &&
             (type->wall_height_q <= 0 ||
              (type->flags & (NATIVE_COURSE_TYPE_WALL_COLLISION |
                              NATIVE_COURSE_TYPE_RENDER_TOP |
                              NATIVE_COURSE_TYPE_TOP_COLLISION)) !=
                  (NATIVE_COURSE_TYPE_WALL_COLLISION |
                   NATIVE_COURSE_TYPE_RENDER_TOP |
                   NATIVE_COURSE_TYPE_TOP_COLLISION))) ||
            ((type->flags & NATIVE_COURSE_TYPE_GOAL) != 0 &&
             (type->flags & NATIVE_COURSE_TYPE_TOP_COLLISION) == 0)) {
            validation_result(result, NATIVE_COURSE_INVALID_TYPE, i, 0);
            return false;
        }
    }
    for (size_t i = 0; i < asset->patch_count; ++i) {
        const NativeCoursePatch *patch = &asset->patches[i];
        uint64_t expected_heights =
            ((uint64_t)patch->columns + 1) * ((uint64_t)patch->rows + 1);
        uint64_t expected_cells = (uint64_t)patch->columns * patch->rows;
        bool corners_i16 =
            (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS) != 0;
        bool corners_i32 =
            (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0;
        uint64_t expected_corner_heights =
            (corners_i16 || corners_i32)
                ? expected_cells * 4
                : 0;
        int32_t max_x;
        int32_t max_y;
        if (patch->id == NATIVE_COURSE_INVALID_ID ||
            patch->columns == 0 || patch->rows == 0 ||
            patch->columns > NATIVE_COURSE_MAX_PATCH_DIMENSION ||
            patch->rows > NATIVE_COURSE_MAX_PATCH_DIMENSION ||
            patch->cell_size_q != NATIVE_COURSE_V1_CELL_SIZE_Q ||
            (patch->origin_x_q % patch->cell_size_q) != 0 ||
            (patch->origin_y_q % patch->cell_size_q) != 0 ||
            (patch->flags & ~NATIVE_COURSE_PATCH_FLAG_MASK) != 0 ||
            expected_heights > UINT32_MAX || expected_cells > UINT32_MAX ||
            expected_corner_heights > UINT32_MAX ||
            (corners_i16 && corners_i32) ||
            patch->height_count != expected_heights ||
            patch->corner_height_count != expected_corner_heights ||
            patch->cell_count != expected_cells ||
            !range_present(patch->height_offset, patch->height_count,
                           asset->height_delta_count) ||
            (corners_i16 &&
             !range_present(patch->corner_height_offset,
                            patch->corner_height_count,
                            asset->cell_corner_delta_count)) ||
            (corners_i32 &&
             (asset->extension == NULL ||
              !range_present(
                  patch->corner_height_offset,
                  patch->corner_height_count,
                  asset->extension->cell_corner_delta_q32_count))) ||
            !range_present(patch->cell_offset, patch->cell_count,
                           asset->cell_count) ||
            !patch_bounds(patch, &max_x, &max_y) ||
            patch->origin_x_q < asset->bounds_min_x_q ||
            patch->origin_y_q < asset->bounds_min_y_q ||
            max_x > asset->bounds_max_x_q || max_y > asset->bounds_max_y_q ||
            ((patch->flags & NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) != 0 &&
             patch->deck_thickness_q == 0)) {
            validation_result(result, NATIVE_COURSE_INVALID_PATCH, i, 0);
            return false;
        }
        if ((patch->layer != 0 &&
             (asset->required_features &
              NATIVE_COURSE_FEATURE_LAYERED_PATCHES) == 0) ||
            ((patch->flags & NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) != 0 &&
             (asset->required_features &
              NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE) == 0) ||
            ((patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS) != 0 &&
             (asset->required_features &
              NATIVE_COURSE_FEATURE_CELL_CORNERS) == 0) ||
            ((patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0 &&
             (asset->required_features &
              NATIVE_COURSE_FEATURE_CELL_CORNERS_I32) == 0)) {
            validation_result(result, NATIVE_COURSE_INVALID_FEATURES, i, 0);
            return false;
        }
        found_cell_corners = found_cell_corners ||
            (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS) != 0;
        found_cell_corners_i32 = found_cell_corners_i32 ||
            (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0;
        if ((asset->required_features &
             NATIVE_COURSE_FEATURE_ZERO_SENTINEL) != 0) {
            const NativeCoursePatchExtension *patch_extension =
                &asset->extension->patch_extensions[i];
            if (patch_extension->reserved != 0 ||
                (patch_extension->flags &
                 ~NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) != 0 ||
                (((patch_extension->flags &
                   NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) != 0) !=
                 corners_i32)) {
                validation_result(result, NATIVE_COURSE_INVALID_FEATURES,
                                  i, patch_extension->flags);
                return false;
            }
        }
        for (size_t j = 0; j < i; ++j) {
            int32_t other_max_x;
            int32_t other_max_y;
            const NativeCoursePatch *other = &asset->patches[j];
            if (patch->id == other->id ||
                (!patch_bounds(other, &other_max_x, &other_max_y)) ||
                ranges_overlap(patch->height_offset, patch->height_count,
                               other->height_offset, other->height_count) ||
                (patch->corner_height_count != 0 &&
                 other->corner_height_count != 0 &&
                 (((patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS) != 0 &&
                   (other->flags & NATIVE_COURSE_PATCH_CELL_CORNERS) != 0) ||
                  ((patch->flags &
                    NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0 &&
                   (other->flags &
                    NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0)) &&
                 ranges_overlap(patch->corner_height_offset,
                                patch->corner_height_count,
                                other->corner_height_offset,
                                other->corner_height_count)) ||
                ranges_overlap(patch->cell_offset, patch->cell_count,
                               other->cell_offset, other->cell_count)) {
                validation_result(result, NATIVE_COURSE_INVALID_PATCH, i, j);
                return false;
            }
            if (patch->layer == other->layer &&
                patches_have_ambiguous_overlap(asset, patch, other)) {
                validation_result(result, NATIVE_COURSE_INVALID_OVERLAP, i, j);
                return false;
            }
            if (patch->layer != other->layer &&
                !patches_have_clearance(asset, patch, other)) {
                validation_result(result, NATIVE_COURSE_INVALID_OVERLAP, i, j);
                return false;
            }
        }
        for (uint32_t h = 0; h < patch->height_count; ++h) {
            int32_t height;
            if ((patch->flags &
                 NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0) {
                break;
            }
            if (!patch_height(asset, patch, h, &height) ||
                height < asset->bounds_min_z_q ||
                height > asset->bounds_max_z_q ||
                ((patch->flags & NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) != 0 &&
                 (int64_t)height - patch->deck_thickness_q <
                     asset->bounds_min_z_q)) {
                validation_result(result, NATIVE_COURSE_INVALID_HEIGHT, i, h);
                return false;
            }
        }
        for (uint32_t c = 0; c < patch->cell_count; ++c) {
            const NativeCourseCell *cell;
            const NativeCourseType *type;
            int32_t corner_heights[4];
            uint8_t authored_render_mask;
            uint8_t render_mask;
            if (!patch_cell(asset, patch, c, &cell) ||
                !patch_cell_heights(asset, patch, c, corner_heights) ||
                cell->region_id >= asset->region_count ||
                cell->type_id >= asset->type_count ||
                (cell->flags & ~NATIVE_COURSE_CELL_FLAG_MASK) != 0 ||
                (cell->triangle_mask & ~UINT8_C(3)) != 0 ||
                cell->diagonal > 1) {
                validation_result(result, NATIVE_COURSE_INVALID_CELL, i, c);
                return false;
            }
            authored_render_mask = cell->triangle_mask;
            if ((asset->required_features &
                 NATIVE_COURSE_FEATURE_RENDER_MASKS) != 0) {
                authored_render_mask = asset->extension->render_triangle_masks[
                    (uint64_t)patch->cell_offset + c];
            }
            if ((authored_render_mask & ~UINT8_C(3)) != 0 ||
                (authored_render_mask & ~cell->triangle_mask) != 0) {
                validation_result(result, NATIVE_COURSE_INVALID_CELL,
                                  i, c);
                return false;
            }
            render_mask = native_course_effective_render_mask(asset, patch, c);
            for (int corner = 0; corner < 4; ++corner) {
                if (corner_heights[corner] < asset->bounds_min_z_q ||
                    corner_heights[corner] > asset->bounds_max_z_q ||
                    ((patch->flags &
                      NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) != 0 &&
                     (int64_t)corner_heights[corner] -
                         patch->deck_thickness_q < asset->bounds_min_z_q)) {
                    validation_result(result, NATIVE_COURSE_INVALID_HEIGHT,
                                      i, c);
                    return false;
                }
            }
            type = &asset->types[cell->type_id];
            if ((cell->type_id == 0 &&
                 (cell->triangle_mask != 0 || cell->flags != 0)) ||
                (cell->type_id != 0 &&
                 (type->flags & (NATIVE_COURSE_TYPE_RENDER_TOP |
                                 NATIVE_COURSE_TYPE_TOP_COLLISION)) != 0 &&
                 cell->triangle_mask == 0) ||
                ((type->flags & (NATIVE_COURSE_TYPE_RENDER_TOP |
                                 NATIVE_COURSE_TYPE_TOP_COLLISION)) == 0 &&
                 cell->triangle_mask != 0) ||
                ((type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0 &&
                 cell->triangle_mask != 3) ||
                ((cell->flags & (NATIVE_COURSE_CELL_CHECKPOINT_SAFE |
                                 NATIVE_COURSE_CELL_RESPAWN_SAFE)) != 0 &&
                 ((type->flags & NATIVE_COURSE_TYPE_TOP_COLLISION) == 0 ||
                  (type->flags & (NATIVE_COURSE_TYPE_LETHAL_ACID |
                                  NATIVE_COURSE_TYPE_FALL_RESET |
                                  NATIVE_COURSE_TYPE_WALL_COLUMN)) != 0))) {
                validation_result(result, NATIVE_COURSE_INVALID_CELL, i, c);
                return false;
            }
            if ((type->flags & NATIVE_COURSE_TYPE_GOAL) != 0 &&
                render_mask != 0) {
                found_goal = true;
            }
            for (uint16_t sub = 0; sub < 2; ++sub) {
                if ((cell->triangle_mask & (uint8_t)(1u << sub)) != 0 &&
                    !validate_face_slope(asset, patch, c, sub)) {
                    validation_result(result, NATIVE_COURSE_INVALID_SLOPE,
                                      i, c);
                    return false;
                }
            }
        }
    }
    if (found_cell_corners !=
        ((asset->required_features & NATIVE_COURSE_FEATURE_CELL_CORNERS) != 0)) {
        validation_result(result, NATIVE_COURSE_INVALID_FEATURES, 0,
                          NATIVE_COURSE_FEATURE_CELL_CORNERS);
        return false;
    }
    if (found_cell_corners_i32 !=
        ((asset->required_features &
          NATIVE_COURSE_FEATURE_CELL_CORNERS_I32) != 0)) {
        validation_result(result, NATIVE_COURSE_INVALID_FEATURES, 0,
                          NATIVE_COURSE_FEATURE_CELL_CORNERS_I32);
        return false;
    }
    for (size_t i = 0; i < asset->wall_count; ++i) {
        const NativeCourseWall *wall = &asset->walls[i];
        const NativeCoursePatch *patch = find_patch(asset, wall->patch_id, NULL);
        const NativeCourseWallCollisionBox *box =
            (asset->required_features &
             NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES) != 0
                ? &asset->extension->wall_collision_boxes[i]
                : NULL;
        int32_t max_x;
        int32_t max_y;
        if (wall->id == NATIVE_COURSE_INVALID_ID ||
            (asset->required_features &
             NATIVE_COURSE_FEATURE_EXPLICIT_WALLS) == 0 ||
            patch == NULL || wall->type_id >= asset->type_count ||
            wall->region_id >= asset->region_count || wall->winding > 1 ||
            wall->reserved != 0 ||
            (wall->flags & ~NATIVE_COURSE_WALL_FLAG_MASK) != 0 ||
            (asset->types[wall->type_id].flags &
             NATIVE_COURSE_TYPE_WALL_COLLISION) == 0 ||
            (wall->x0_q == wall->x1_q && wall->y0_q == wall->y1_q) ||
            wall->top0_q <= wall->bottom0_q ||
            wall->top1_q <= wall->bottom1_q ||
            !patch_bounds(patch, &max_x, &max_y) ||
            wall->x0_q < patch->origin_x_q || wall->x0_q > max_x ||
            wall->x1_q < patch->origin_x_q || wall->x1_q > max_x ||
            wall->y0_q < patch->origin_y_q || wall->y0_q > max_y ||
            wall->y1_q < patch->origin_y_q || wall->y1_q > max_y ||
            wall->bottom0_q < asset->bounds_min_z_q ||
            wall->bottom1_q < asset->bounds_min_z_q ||
            wall->top0_q > asset->bounds_max_z_q ||
            wall->top1_q > asset->bounds_max_z_q ||
            (box != NULL &&
             (((wall->x0_q == wall->x1_q) ==
               (wall->y0_q == wall->y1_q)) ||
              box->min_x_q >= box->max_x_q ||
              box->min_y_q >= box->max_y_q ||
              box->min_x_q < patch->origin_x_q ||
              box->max_x_q > max_x ||
              box->min_y_q < patch->origin_y_q ||
              box->max_y_q > max_y))) {
            validation_result(result, NATIVE_COURSE_INVALID_WALL, i, 0);
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (wall->id == asset->walls[j].id) {
                validation_result(result, NATIVE_COURSE_INVALID_WALL, i, j);
                return false;
            }
        }
    }
    for (size_t i = 0; i < asset->anchor_count; ++i) {
        const NativeCourseAnchor *anchor = &asset->anchors[i];
        const NativeCoursePatch *patch =
            find_patch(asset, anchor->patch_id, NULL);
        int32_t patch_max_x = 0;
        int32_t patch_max_y = 0;
        if (anchor->id == NATIVE_COURSE_INVALID_ID ||
            patch == NULL || !patch_bounds(patch, &patch_max_x, &patch_max_y) ||
            anchor->kind >= NATIVE_COURSE_ANCHOR_KIND_COUNT ||
            (anchor->kind == NATIVE_COURSE_ANCHOR_UNKNOWN &&
             (anchor->flags & NATIVE_COURSE_ANCHOR_INACTIVE) == 0) ||
            anchor->region_id >= asset->region_count ||
            anchor->reserved != 0 ||
            (anchor->flags & ~NATIVE_COURSE_ANCHOR_FLAG_MASK) != 0 ||
            anchor->x_q < asset->bounds_min_x_q ||
            anchor->x_q > asset->bounds_max_x_q ||
            anchor->y_q < asset->bounds_min_y_q ||
            anchor->y_q > asset->bounds_max_y_q ||
            anchor->z_q < asset->bounds_min_z_q ||
            anchor->z_q > asset->bounds_max_z_q ||
            anchor->x_q < patch->origin_x_q || anchor->x_q > patch_max_x ||
            anchor->y_q < patch->origin_y_q || anchor->y_q > patch_max_y) {
            validation_result(result, NATIVE_COURSE_INVALID_ANCHOR, i, 0);
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (anchor->id == asset->anchors[j].id) {
                validation_result(result, NATIVE_COURSE_INVALID_ANCHOR, i, j);
                return false;
            }
        }
    }
    for (size_t i = 0; i < asset->route_count; ++i) {
        const NativeCourseRouteNode *node = &asset->route[i];
        NativeCourseSupportQuery query;
        NativeCourseTopSample route_sample;
        if (find_patch(asset, node->patch_id, NULL) == NULL ||
            node->region_id >= asset->region_count || node->radius_q == 0 ||
            node->reserved != 0 ||
            (node->flags & ~NATIVE_COURSE_ROUTE_FLAG_MASK) != 0 ||
            node->x_q < asset->bounds_min_x_q ||
            node->x_q > asset->bounds_max_x_q ||
            node->y_q < asset->bounds_min_y_q ||
            node->y_q > asset->bounds_max_y_q ||
            node->z_q < asset->bounds_min_z_q ||
            node->z_q > asset->bounds_max_z_q ||
            (i == 0 && (node->flags & NATIVE_COURSE_ROUTE_START) == 0) ||
            (i + 1 == asset->route_count &&
             (node->flags & NATIVE_COURSE_ROUTE_GOAL) == 0)) {
            validation_result(result, NATIVE_COURSE_INVALID_ROUTE, i, 0);
            return false;
        }
        memset(&query, 0, sizeof(query));
        query.x = native_course_q_to_double(node->x_q);
        query.y = native_course_q_to_double(node->y_q);
        query.probe_z = native_course_q_to_double(node->z_q);
        query.max_above = 1.0 / (double)NATIVE_COURSE_Q_ONE;
        query.max_below = 1.0 / (double)NATIVE_COURSE_Q_ONE;
        query.preferred_skin = 0;
        query.preferred = native_course_invalid_face_ref();
        query.forbidden_type_flags =
            NATIVE_COURSE_TYPE_LETHAL_ACID |
            NATIVE_COURSE_TYPE_FALL_RESET |
            NATIVE_COURSE_TYPE_WALL_COLUMN;
        if (!native_course_find_support(asset, &query, &route_sample) ||
            route_sample.ref.patch_id != node->patch_id ||
            route_sample.region_id != node->region_id ||
            (native_course_effective_render_mask(
                 asset, find_patch(asset, route_sample.ref.patch_id, NULL),
                 route_sample.ref.cell_index) &
             (uint8_t)(1u << route_sample.ref.subindex)) == 0 ||
            (i + 1 == asset->route_count &&
             (route_sample.type_flags & NATIVE_COURSE_TYPE_GOAL) == 0)) {
            validation_result(result, NATIVE_COURSE_INVALID_ROUTE, i, 1);
            return false;
        }
    }
    if (!found_goal) {
        validation_result(result, NATIVE_COURSE_INVALID_GOAL, 0, 0);
        return false;
    }
    if (asset->content_hash == 0 ||
        native_course_content_hash(asset) != asset->content_hash) {
        validation_result(result, NATIVE_COURSE_INVALID_HASH, 0, 0);
        return false;
    }
    validation_result(result, NATIVE_COURSE_VALID, 0, 0);
    return true;
}
