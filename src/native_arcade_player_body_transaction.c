#include "native_arcade_player_body_transaction.h"

#include <limits.h>
#include <string.h>

enum {
    EXTERNAL_CONTEXT_MAX_BYTES = 65536,
};

static int16_t signed_word(uint16_t bits)
{
    return bits <= (uint16_t)INT16_MAX
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int16_t signed_high_word(int32_t value)
{
    return signed_word((uint16_t)((uint32_t)value >> 16));
}

static int16_t wrap_add_word(int32_t left, int32_t right)
{
    return signed_word((uint16_t)((uint32_t)left + (uint32_t)right));
}

static int16_t wrap_sub_word(int32_t left, int32_t right)
{
    return signed_word((uint16_t)((uint32_t)left - (uint32_t)right));
}

static int32_t wrap_add_long(int32_t left, int32_t right)
{
    uint32_t bits = (uint32_t)left + (uint32_t)right;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static int32_t wrapped_negate(int32_t value)
{
    uint32_t bits = UINT32_C(0) - (uint32_t)value;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

static int32_t arithmetic_shift_right(int32_t value, unsigned shift)
{
    if (value >= 0) return value >> shift;
    return -(int32_t)(((uint32_t)-(value + 1) >> shift) + UINT32_C(1));
}

static int16_t cell_from_word(int16_t word)
{
    return (int16_t)arithmetic_shift_right(word, 3);
}

static int64_t floor_divide_i64(int64_t value, int64_t divisor)
{
    if (value >= 0) return value / divisor;
    return -(((-value) + divisor - 1) / divisor);
}

static bool snapshot_equal(const NativeCourseDynamicSnapshot *left,
                           const NativeCourseDynamicSnapshot *right)
{
    size_t index;
    if (left->sidecar != right->sidecar ||
        left->sidecar_identity != right->sidecar_identity ||
        left->generation != right->generation ||
        left->previous_generation != right->previous_generation ||
        left->geometry_epoch != right->geometry_epoch ||
        left->previous_geometry_epoch != right->previous_geometry_epoch) {
        return false;
    }
    for (index = 0; index < NATIVE_COURSE_DYNAMIC_WORD_COUNT; ++index) {
        if (left->words[index] != right->words[index] ||
            left->previous_words[index] != right->previous_words[index]) {
            return false;
        }
    }
    return true;
}

static bool storage_ranges_overlap(const void *left, size_t left_size,
                                   const void *right, size_t right_size)
{
    const unsigned char *left_bytes = left;
    const unsigned char *right_bytes = right;
    size_t index;
    if (left_size == 0 || right_size == 0) return false;
    for (index = 0; index < left_size; ++index) {
        if (&left_bytes[index] == right_bytes) return true;
    }
    for (index = 0; index < right_size; ++index) {
        if (&right_bytes[index] == left_bytes) return true;
    }
    return false;
}

static bool storage_is_disjoint(
    const NativeArcadePlayerBodyState *input,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    const void *context, size_t context_size,
    const NativeArcadePlayerBodyResult *result)
{
    const void *pointers[6] = {
        input, course, runtime, dynamic_runtime, result, context,
    };
    const size_t sizes[6] = {
        sizeof(*input), sizeof(*course), sizeof(*runtime),
        sizeof(*dynamic_runtime), sizeof(*result), context_size,
    };
    const size_t count = context != NULL ? 6u : 5u;
    size_t left;
    size_t right;

    if ((context == NULL) != (context_size == 0) ||
        context_size > EXTERNAL_CONTEXT_MAX_BYTES) {
        return false;
    }
    for (left = 0; left < count; ++left) {
        for (right = left + 1; right < count; ++right) {
            if (storage_ranges_overlap(pointers[left], sizes[left],
                                       pointers[right], sizes[right])) {
                return false;
            }
        }
    }
    return true;
}

static bool player_state_valid(const NativeArcadePlayerBodyState *state)
{
    if (state == NULL || state->support.state > ARCADE_SUPPORT_AIRBORNE) {
        return false;
    }
    return true;
}

static bool bind_transaction(
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    NativeCourseDynamicSnapshot *snapshot,
    const NativeArcadeRegionTable **region)
{
    NativeCourseDynamicSnapshot next;
    if (snapshot == NULL || region == NULL ||
        !native_arcade_runtime_validate(
            runtime, course,
            NATIVE_ARCADE_RUNTIME_DYNAMIC | NATIVE_ARCADE_RUNTIME_REGION) ||
        runtime->dynamic == NULL || runtime->tables == NULL ||
        runtime->tables->region == NULL || dynamic_runtime == NULL ||
        dynamic_runtime->sidecar != runtime->dynamic ||
        dynamic_runtime->sidecar_identity != runtime->dynamic_identity ||
        !native_course_dynamic_snapshot(dynamic_runtime, &next) ||
        next.sidecar != runtime->dynamic ||
        next.sidecar_identity != runtime->dynamic_identity ||
        !native_course_dynamic_sidecar_targets_course(next.sidecar, course) ||
        !native_course_arcade_support_available(course) ||
        !native_arcade_region_descriptor_valid(runtime->tables->region)) {
        return false;
    }
    *snapshot = next;
    *region = runtime->tables->region;
    return true;
}

static bool sampler_valid(const NativeArcadePlayerBodySampler *sampler)
{
    NativeCourseCornerOverlay overlay;
    if (sampler == NULL || sampler->course == NULL ||
        sampler->snapshot == NULL ||
        sampler->course->course_id != sampler->course_id ||
        sampler->course->version_major != sampler->course_version_major ||
        sampler->course->version_minor != sampler->course_version_minor ||
        sampler->course->content_hash != sampler->course_content_hash ||
        !native_course_dynamic_snapshot_valid(sampler->snapshot) ||
        sampler->snapshot->sidecar_identity != sampler->dynamic_identity ||
        !native_course_dynamic_sidecar_targets_course(
            sampler->snapshot->sidecar, sampler->course) ||
        !native_course_arcade_support_available(sampler->course)) {
        return false;
    }
    overlay = native_course_dynamic_snapshot_overlay_current(
        sampler->snapshot);
    return overlay.context == sampler->snapshot && overlay.lookup != NULL &&
           overlay.validate_current != NULL &&
           overlay.identity == sampler->dynamic_identity &&
           overlay.validate_current(&overlay, sampler->course);
}

static bool sampler_equal(const NativeArcadePlayerBodySampler *left,
                          const NativeArcadePlayerBodySampler *right)
{
    return left->course == right->course &&
           left->snapshot == right->snapshot &&
           left->course_id == right->course_id &&
           left->course_version_major == right->course_version_major &&
           left->course_version_minor == right->course_version_minor &&
           left->course_content_hash == right->course_content_hash &&
           left->dynamic_identity == right->dynamic_identity;
}

static bool cell_corner_words(
    const NativeArcadePlayerBodySampler *sampler,
    int32_t cell_a, int32_t cell_b, int16_t corners[4])
{
    const NativeCourseAsset *course = sampler->course;
    const NativeCoursePatch *patch;
    const NativeCoursePatchExtension *patch_extension;
    NativeCourseCornerOverlay overlay;
    uint32_t cell_index;
    uint8_t corner;

    corners[0] = corners[1] = corners[2] = corners[3] = 0;
    if (!sampler_valid(sampler) || course->patch_count != 1 ||
        course->patches == NULL || course->extension == NULL ||
        course->extension->patch_extensions == NULL ||
        course->extension->patch_extension_count != 1) {
        return false;
    }
    patch = &course->patches[0];
    patch_extension = &course->extension->patch_extensions[0];
    if (patch->cell_size_q != NATIVE_COURSE_V1_CELL_SIZE_Q ||
        patch->origin_x_q != 0 || patch->origin_y_q != 0 ||
        (patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) == 0 ||
        (patch_extension->flags &
         NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL) == 0) {
        return false;
    }
    if (cell_a < 0 || cell_b < 0 ||
        cell_a >= (int32_t)patch->columns ||
        cell_b >= (int32_t)patch->rows) {
        return true;
    }
    cell_index = (uint32_t)cell_b * patch->columns + (uint32_t)cell_a;
    overlay = native_course_dynamic_snapshot_overlay_current(
        sampler->snapshot);
    for (corner = 0; corner < 4; ++corner) {
        NativeCourseCornerOverlayResult overlay_result;
        int32_t delta_q = 0;
        overlay_result = overlay.lookup(
            overlay.context, patch->id, cell_index, corner, &delta_q);
        if (overlay_result == NATIVE_COURSE_CORNER_UNRESOLVED) {
            return false;
        }
        if (overlay_result == NATIVE_COURSE_CORNER_UNBOUND) {
            uint64_t local_index =
                (uint64_t)patch->corner_height_offset +
                (uint64_t)cell_index * UINT64_C(4) + corner;
            if (course->extension->cell_corner_deltas_q32 == NULL ||
                local_index >=
                    course->extension->cell_corner_delta_q32_count ||
                local_index >= (uint64_t)patch->corner_height_offset +
                                   patch->corner_height_count) {
                return false;
            }
            delta_q = course->extension->cell_corner_deltas_q32[
                (size_t)local_index];
        }
        if (delta_q != patch_extension->zero_sentinel_delta_q) {
            int64_t raw = INT64_C(0x4000) +
                floor_divide_i64((int64_t)patch->origin_z_q + delta_q, 8);
            corners[corner] = signed_word((uint16_t)raw);
        }
    }
    return true;
}

static bool reload_cache(const NativeArcadePlayerBodySampler *sampler,
                         int16_t cell_a, int16_t cell_b,
                         int16_t cache[NATIVE_ARCADE_PLAYER_GRID_CACHE_WORDS])
{
    int16_t here[4];
    int16_t west[4];
    int16_t north[4];
    int16_t east[4];
    int16_t south[4];
    int16_t north_west[4];
    int16_t north_east[4];
    int16_t south_east[4];
    int16_t south_west[4];

    if (!cell_corner_words(sampler, cell_a, cell_b, here) ||
        !cell_corner_words(sampler, cell_a - 1, cell_b, west) ||
        !cell_corner_words(sampler, cell_a, cell_b + 1, north) ||
        !cell_corner_words(sampler, cell_a + 1, cell_b, east) ||
        !cell_corner_words(sampler, cell_a, cell_b - 1, south) ||
        !cell_corner_words(sampler, cell_a - 1, cell_b + 1, north_west) ||
        !cell_corner_words(sampler, cell_a + 1, cell_b + 1, north_east) ||
        !cell_corner_words(sampler, cell_a + 1, cell_b - 1, south_east) ||
        !cell_corner_words(sampler, cell_a - 1, cell_b - 1, south_west)) {
        return false;
    }
    cache[NATIVE_ARCADE_GRID_NW_P10] = north_west[1];
    cache[NATIVE_ARCADE_GRID_N_P00] = north[0];
    cache[NATIVE_ARCADE_GRID_HERE_P01] = here[2];
    cache[NATIVE_ARCADE_GRID_W_P11] = west[3];
    cache[NATIVE_ARCADE_GRID_N_P10] = north[1];
    cache[NATIVE_ARCADE_GRID_NE_P00] = north_east[0];
    cache[NATIVE_ARCADE_GRID_E_P01] = east[2];
    cache[NATIVE_ARCADE_GRID_HERE_P11] = here[3];
    cache[NATIVE_ARCADE_GRID_HERE_P10] = here[1];
    cache[NATIVE_ARCADE_GRID_E_P00] = east[0];
    cache[NATIVE_ARCADE_GRID_SE_P01] = south_east[2];
    cache[NATIVE_ARCADE_GRID_S_P11] = south[3];
    cache[NATIVE_ARCADE_GRID_W_P10] = west[1];
    cache[NATIVE_ARCADE_GRID_HERE_P00] = here[0];
    cache[NATIVE_ARCADE_GRID_S_P01] = south[2];
    cache[NATIVE_ARCADE_GRID_SW_P11] = south_west[3];
    return true;
}

static bool resample_grid(const NativeArcadePlayerBodySampler *sampler,
                          const NativeArcadeBarrierBody *body,
                          NativeArcadePlayerGridScratch *grid)
{
    NativeArcadePlayerGridScratch next;
    int16_t next_a;
    int16_t next_b;
    bool reload;
    if (!sampler_valid(sampler) || body == NULL || grid == NULL) {
        return false;
    }
    next = *grid;
    next.x_word = signed_high_word(body->x);
    next.y_word = signed_high_word(body->y);
    next.z_word = signed_high_word(body->z);
    next_a = cell_from_word(next.x_word);
    next_b = cell_from_word(next.y_word);
    reload = !next.valid || next.cell_a != next_a || next.cell_b != next_b;
    if (reload && !reload_cache(sampler, next_a, next_b, next.cache)) {
        return false;
    }
    next.cell_a = next_a;
    next.cell_b = next_b;
    next.fraction_a = (uint8_t)((uint16_t)next.x_word & UINT16_C(7));
    next.fraction_b = (uint8_t)((uint16_t)next.y_word & UINT16_C(7));
    next.triangle = next.fraction_b >= next.fraction_a ? 1 : 0;
    next.valid = true;
    ++next.sample_count;
    if (reload) ++next.cache_reload_count;
    *grid = next;
    return true;
}

bool native_arcade_player_body_external_resample(
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    if (scratch == NULL) return false;
    return resample_grid(sampler, &scratch->body, &scratch->grid);
}

static void classify_edge(int16_t self0, int16_t self1,
                          int16_t neighbor0, int16_t neighbor1,
                          int fraction, bool far_base,
                          uint8_t *flag, int16_t *height)
{
    bool neighbor_high;
    bool neighbor_flat;
    int16_t start;
    int16_t end;
    int16_t edge;
    *flag = 0;
    if (self0 == neighbor0 && self1 == neighbor1) return;
    neighbor_high = self1 < neighbor1 || self0 < neighbor0;
    neighbor_flat = neighbor0 == neighbor1;
    start = neighbor_high ? neighbor0 : self0;
    end = neighbor_high ? neighbor1 : self1;
    edge = far_base ? end : start;
    if (!neighbor_flat) {
        int32_t numerator = (int32_t)wrap_sub_word(end, start) * fraction + 4;
        edge = wrap_add_word(edge, arithmetic_shift_right(numerator, 3));
    }
    *flag = (uint8_t)((neighbor_high ? 1 : 3) +
                      (neighbor_flat ? 1 : 0));
    *height = edge;
}

static bool strictly_highest(int16_t value, int16_t other0,
                             int16_t other1, int16_t other2)
{
    return other0 < value && other1 < value && other2 < value;
}

static void classify_terrain(const NativeArcadePlayerGridScratch *grid,
                             NativeArcadePlayerTerrainMemory *terrain)
{
    const int16_t *cache = grid->cache;
    size_t index;
    terrain->edge_flag[0] = terrain->edge_flag[1] = 0;
    terrain->edge_flag[2] = terrain->edge_flag[3] = 0;
    terrain->corner_bits = 0;

    classify_edge(cache[NATIVE_ARCADE_GRID_HERE_P00],
                  cache[NATIVE_ARCADE_GRID_HERE_P01],
                  cache[NATIVE_ARCADE_GRID_W_P10],
                  cache[NATIVE_ARCADE_GRID_W_P11], grid->fraction_b, false,
                  &terrain->edge_flag[NATIVE_COURSE_STEP_WEST],
                  &terrain->edge_height[NATIVE_COURSE_STEP_WEST]);
    classify_edge(cache[NATIVE_ARCADE_GRID_HERE_P01],
                  cache[NATIVE_ARCADE_GRID_HERE_P11],
                  cache[NATIVE_ARCADE_GRID_N_P00],
                  cache[NATIVE_ARCADE_GRID_N_P10], grid->fraction_a, false,
                  &terrain->edge_flag[NATIVE_COURSE_STEP_NORTH],
                  &terrain->edge_height[NATIVE_COURSE_STEP_NORTH]);
    classify_edge(cache[NATIVE_ARCADE_GRID_HERE_P10],
                  cache[NATIVE_ARCADE_GRID_HERE_P11],
                  cache[NATIVE_ARCADE_GRID_E_P00],
                  cache[NATIVE_ARCADE_GRID_E_P01], grid->fraction_b, true,
                  &terrain->edge_flag[NATIVE_COURSE_STEP_EAST],
                  &terrain->edge_height[NATIVE_COURSE_STEP_EAST]);
    classify_edge(cache[NATIVE_ARCADE_GRID_HERE_P00],
                  cache[NATIVE_ARCADE_GRID_HERE_P10],
                  cache[NATIVE_ARCADE_GRID_S_P01],
                  cache[NATIVE_ARCADE_GRID_S_P11], grid->fraction_a, true,
                  &terrain->edge_flag[NATIVE_COURSE_STEP_SOUTH],
                  &terrain->edge_height[NATIVE_COURSE_STEP_SOUTH]);

    if (strictly_highest(cache[NATIVE_ARCADE_GRID_NW_P10],
                         cache[NATIVE_ARCADE_GRID_HERE_P01],
                         cache[NATIVE_ARCADE_GRID_W_P11],
                         cache[NATIVE_ARCADE_GRID_N_P00])) {
        terrain->corner_bits |= UINT8_C(1) << 0;
        terrain->corner_height[0] = cache[NATIVE_ARCADE_GRID_NW_P10];
    }
    if (strictly_highest(cache[NATIVE_ARCADE_GRID_NE_P00],
                         cache[NATIVE_ARCADE_GRID_HERE_P11],
                         cache[NATIVE_ARCADE_GRID_N_P10],
                         cache[NATIVE_ARCADE_GRID_E_P01])) {
        terrain->corner_bits |= UINT8_C(1) << 1;
        terrain->corner_height[1] = cache[NATIVE_ARCADE_GRID_NE_P00];
    }
    if (strictly_highest(cache[NATIVE_ARCADE_GRID_SE_P01],
                         cache[NATIVE_ARCADE_GRID_HERE_P10],
                         cache[NATIVE_ARCADE_GRID_E_P00],
                         cache[NATIVE_ARCADE_GRID_S_P11])) {
        terrain->corner_bits |= UINT8_C(1) << 2;
        terrain->corner_height[2] = cache[NATIVE_ARCADE_GRID_SE_P01];
    }
    if (strictly_highest(cache[NATIVE_ARCADE_GRID_SW_P11],
                         cache[NATIVE_ARCADE_GRID_HERE_P00],
                         cache[NATIVE_ARCADE_GRID_S_P01],
                         cache[NATIVE_ARCADE_GRID_W_P10])) {
        terrain->corner_bits |= UINT8_C(1) << 3;
        terrain->corner_height[3] = cache[NATIVE_ARCADE_GRID_SW_P11];
    }
    if (strictly_highest(cache[NATIVE_ARCADE_GRID_HERE_P01],
                         cache[NATIVE_ARCADE_GRID_NW_P10],
                         cache[NATIVE_ARCADE_GRID_W_P11],
                         cache[NATIVE_ARCADE_GRID_N_P00])) {
        terrain->corner_bits |= UINT8_C(1) << 4;
        terrain->corner_height[0] = cache[NATIVE_ARCADE_GRID_HERE_P01];
    }
    if (strictly_highest(cache[NATIVE_ARCADE_GRID_HERE_P11],
                         cache[NATIVE_ARCADE_GRID_NE_P00],
                         cache[NATIVE_ARCADE_GRID_N_P10],
                         cache[NATIVE_ARCADE_GRID_E_P01])) {
        terrain->corner_bits |= UINT8_C(1) << 5;
        terrain->corner_height[1] = cache[NATIVE_ARCADE_GRID_HERE_P11];
    }
    if (strictly_highest(cache[NATIVE_ARCADE_GRID_HERE_P10],
                         cache[NATIVE_ARCADE_GRID_SE_P01],
                         cache[NATIVE_ARCADE_GRID_E_P00],
                         cache[NATIVE_ARCADE_GRID_S_P11])) {
        terrain->corner_bits |= UINT8_C(1) << 6;
        terrain->corner_height[2] = cache[NATIVE_ARCADE_GRID_HERE_P10];
    }
    if (strictly_highest(cache[NATIVE_ARCADE_GRID_HERE_P00],
                         cache[NATIVE_ARCADE_GRID_SW_P11],
                         cache[NATIVE_ARCADE_GRID_S_P01],
                         cache[NATIVE_ARCADE_GRID_W_P10])) {
        terrain->corner_bits |= UINT8_C(1) << 7;
        terrain->corner_height[3] = cache[NATIVE_ARCADE_GRID_HERE_P00];
    }

    for (index = 0; index < 4; ++index) {
        terrain->edge_height[index] = wrap_sub_word(
            terrain->edge_height[index], grid->z_word);
        terrain->corner_height[index] = wrap_sub_word(
            terrain->corner_height[index], grid->z_word);
    }
}

static void terrain_rules(const NativeArcadePlayerGridScratch *grid,
                          const NativeArcadePlayerTerrainMemory *terrain,
                          int8_t *x_rule, int8_t *y_rule)
{
    const uint8_t *flag = terrain->edge_flag;
    const int16_t *height = terrain->edge_height;
    const int16_t *corner = terrain->corner_height;
    const int d5 = (int)grid->previous_cell_a - grid->cell_a;
    const int d6 = (int)grid->previous_cell_b - grid->cell_b;
    const int fa = grid->fraction_a;
    const int fb = grid->fraction_b;
    const uint8_t bits = terrain->corner_bits;
    *x_rule = 0;
    *y_rule = 0;

    if ((flag[0] >= 1 && flag[0] <= 2 && fa < 4 && height[0] >= 4) ||
        (flag[2] > 2 && d5 == 1 && height[2] >= 4)) {
        *x_rule = 1;
    }
    if ((flag[1] >= 1 && flag[1] <= 2 && fb > 4 && height[1] >= 4) ||
        (flag[3] > 2 && d6 == -1 && height[3] >= 4)) {
        *y_rule = -1;
    }
    if ((flag[2] >= 1 && flag[2] <= 2 && fa > 4 && height[2] >= 4) ||
        (flag[0] > 2 && d5 == -1 && height[0] >= 4)) {
        *x_rule = -1;
    }
    if ((flag[3] >= 1 && flag[3] <= 2 && fb < 4 && height[3] >= 4) ||
        (flag[1] > 2 && d6 == 1 && height[1] >= 4)) {
        *y_rule = 1;
    }
    if (((bits & UINT8_C(0x01)) != 0 && d5 != -1 && d6 != 1 &&
         fa < 4 && fb > 4 && corner[0] >= 4) ||
        ((bits & UINT8_C(0x40)) != 0 && d5 != 0 && d6 != 0 &&
         corner[2] >= 4)) {
        *x_rule = 1;
        *y_rule = -1;
    }
    if (((bits & UINT8_C(0x02)) != 0 && d5 != 1 && d6 != 1 &&
         fa > 4 && fb > 4 && corner[1] >= 4) ||
        ((bits & UINT8_C(0x80)) != 0 && d5 != 0 && d6 != 0 &&
         corner[3] >= 4)) {
        *x_rule = -1;
        *y_rule = -1;
    }
    if (((bits & UINT8_C(0x04)) != 0 && d5 != 1 && d6 != -1 &&
         fa > 4 && fb < 4 && corner[2] >= 4) ||
        ((bits & UINT8_C(0x10)) != 0 && d5 != 0 && d6 != 0 &&
         corner[0] >= 4)) {
        *x_rule = -1;
        *y_rule = 1;
    }
    if (((bits & UINT8_C(0x08)) != 0 && d5 != -1 && d6 != -1 &&
         fa < 4 && fb < 4 && corner[3] >= 4) ||
        ((bits & UINT8_C(0x20)) != 0 && d5 != 0 && d6 != 0 &&
         corner[1] >= 4)) {
        *x_rule = 1;
        *y_rule = 1;
    }
}

static uint8_t reflect_terrain(NativeArcadeBarrierBody *body,
                               const NativeArcadePlayerGridScratch *grid,
                               const NativeArcadePlayerTerrainMemory *terrain)
{
    int8_t x_rule;
    int8_t y_rule;
    uint8_t axes = 0;
    terrain_rules(grid, terrain, &x_rule, &y_rule);
    if ((x_rule > 0 && body->velocity_x < 0) ||
        (x_rule < 0 && body->velocity_x > 0)) {
        body->x = body->body_start_x;
        body->velocity_x = wrapped_negate(body->velocity_x);
        axes |= NATIVE_COURSE_BARRIER_AXIS_X;
    }
    if ((y_rule > 0 && body->velocity_y < 0) ||
        (y_rule < 0 && body->velocity_y > 0)) {
        body->y = body->body_start_y;
        body->velocity_y = wrapped_negate(body->velocity_y);
        axes |= NATIVE_COURSE_BARRIER_AXIS_Y;
    }
    return axes;
}

static bool grid_semantics_equal(const NativeArcadePlayerGridScratch *left,
                                 const NativeArcadePlayerGridScratch *right)
{
    size_t index;
    if (left->x_word != right->x_word || left->y_word != right->y_word ||
        left->z_word != right->z_word || left->cell_a != right->cell_a ||
        left->cell_b != right->cell_b ||
        left->previous_cell_a != right->previous_cell_a ||
        left->previous_cell_b != right->previous_cell_b ||
        left->fraction_a != right->fraction_a ||
        left->fraction_b != right->fraction_b ||
        left->triangle != right->triangle || left->valid != right->valid) {
        return false;
    }
    for (index = 0; index < NATIVE_ARCADE_PLAYER_GRID_CACHE_WORDS; ++index) {
        if (left->cache[index] != right->cache[index]) return false;
    }
    return true;
}

static bool floor_from_grid(const NativeArcadePlayerGridScratch *grid,
                            int32_t *floor_z, int16_t *gradient_x,
                            int16_t *gradient_y)
{
    int16_t p00;
    int16_t p10;
    int16_t p01;
    int16_t p11;
    int16_t ga;
    int16_t gb;
    int64_t value;
    uint32_t bits;
    if (grid == NULL || floor_z == NULL || gradient_x == NULL ||
        gradient_y == NULL || !grid->valid) {
        return false;
    }
    p00 = grid->cache[NATIVE_ARCADE_GRID_HERE_P00];
    p10 = grid->cache[NATIVE_ARCADE_GRID_HERE_P10];
    p01 = grid->cache[NATIVE_ARCADE_GRID_HERE_P01];
    p11 = grid->cache[NATIVE_ARCADE_GRID_HERE_P11];
    if (grid->triangle != 0) {
        ga = wrap_sub_word(p11, p01);
        gb = wrap_sub_word(p01, p00);
    } else {
        ga = wrap_sub_word(p10, p00);
        gb = wrap_sub_word(p11, p10);
    }
    value = (int64_t)p00 * INT64_C(65536) +
            (int64_t)((int32_t)ga * grid->fraction_a +
                      (int32_t)gb * grid->fraction_b) * INT64_C(8192);
    bits = (uint32_t)value;
    *floor_z = bits <= (uint32_t)INT32_MAX
                   ? (int32_t)bits
                   : -(int32_t)(UINT32_MAX - bits) - 1;
    *gradient_x = ga;
    *gradient_y = gb;
    return true;
}

static void terrain_to_support(
    const NativeArcadePlayerTerrainMemory *terrain,
    ArcadeSupportTerrain *support)
{
    memcpy(support->edge_flag, terrain->edge_flag,
           sizeof(support->edge_flag));
    memcpy(support->edge_height, terrain->edge_height,
           sizeof(support->edge_height));
    support->corner_bits = terrain->corner_bits;
    memcpy(support->corner_height, terrain->corner_height,
           sizeof(support->corner_height));
}

static bool integrate_body(NativeArcadeBarrierBody *body,
                           ArcadeSupportState support_state)
{
    ArcadePlanarBody planar;
    ArcadeVerticalBody vertical;
    bool confined;
    body->body_start_x = body->x;
    body->body_start_y = body->y;
    body->body_start_z = body->z;
    body->x = wrap_add_long(body->x, body->velocity_x);
    body->y = wrap_add_long(body->y, body->velocity_y);
    planar = (ArcadePlanarBody){
        body->x,
        body->y,
        body->velocity_x,
        body->velocity_y,
    };
    confined = arcade_physics_apply_confinement(
        &planar, body->body_start_x, body->body_start_y);
    body->x = planar.position_x;
    body->y = planar.position_y;
    body->velocity_x = planar.velocity_x;
    body->velocity_y = planar.velocity_y;
    vertical.position_z = body->z;
    vertical.velocity_z = body->velocity_z;
    if (support_state == ARCADE_SUPPORT_AIRBORNE) {
        arcade_physics_vertical_air_step(&vertical);
    } else if (support_state == ARCADE_SUPPORT_EDGE) {
        arcade_physics_vertical_edge_step(&vertical);
    }
    body->z = vertical.position_z;
    body->velocity_z = vertical.velocity_z;
    return confined;
}

NativeArcadePlayerBodyStatus native_arcade_player_body_transaction(
    const NativeArcadePlayerBodyState *input,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    NativeArcadePlayerBodyExternalStage external_stage,
    void *context,
    size_t context_size,
    NativeArcadePlayerBodyResult *result)
{
    NativeCourseDynamicSnapshot snapshot;
    NativeCourseDynamicSnapshot snapshot_seal;
    NativeCourseDynamicSnapshot fresh_snapshot;
    const NativeArcadeRegionTable *region_table;
    const NativeArcadeRegionTable *fresh_region;
    NativeArcadePlayerBodySampler sampler;
    NativeArcadePlayerBodySampler sampler_before;
    NativeArcadePlayerBodyExternalScratch external;
    NativeArcadePlayerGridScratch canonical_grid;
    NativeArcadePlayerBodyResult next;
    ArcadeSupportBodyInput support_input;
    ArcadePlanarBody planar;
    int32_t floor_z;
    int16_t gradient_x;
    int16_t gradient_y;

    if (input == NULL || course == NULL || runtime == NULL ||
        dynamic_runtime == NULL || external_stage == NULL || result == NULL) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_ARGUMENT;
    }
    if (!storage_is_disjoint(input, course, runtime, dynamic_runtime,
                             context, context_size, result)) {
        return NATIVE_ARCADE_PLAYER_BODY_STORAGE_OVERLAP;
    }
    if (!player_state_valid(input)) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_STATE;
    }
    if (!bind_transaction(course, runtime, dynamic_runtime,
                          &snapshot, &region_table)) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_RUNTIME;
    }

    memset(&next, 0, sizeof(next));
    next.state = *input;
    next.confinement_applied = integrate_body(
        &next.state.body, next.state.support.state);
    next.grid.previous_cell_a = cell_from_word(
        signed_high_word(next.state.body.body_start_x));
    next.grid.previous_cell_b = cell_from_word(
        signed_high_word(next.state.body.body_start_y));
    sampler = (NativeArcadePlayerBodySampler){
        course,
        &snapshot,
        course->course_id,
        course->version_major,
        course->version_minor,
        course->content_hash,
        snapshot.sidecar_identity,
    };
    if (!resample_grid(&sampler, &next.state.body, &next.grid)) {
        return NATIVE_ARCADE_PLAYER_BODY_UNRESOLVED_TERRAIN;
    }
    classify_terrain(&next.grid, &next.state.terrain);
    next.terrain_restore_axes = reflect_terrain(
        &next.state.body, &next.grid, &next.state.terrain);
    if (next.terrain_restore_axes != 0) {
        if (!resample_grid(&sampler, &next.state.body, &next.grid)) {
            return NATIVE_ARCADE_PLAYER_BODY_UNRESOLVED_TERRAIN;
        }
        next.post_restore_resamples = 1;
    }
    next.retained_terrain_provenance = true;

    external.body = next.state.body;
    external.grid = next.grid;
    external.halt = NATIVE_ARCADE_PLAYER_EXTERNAL_CONTINUE;
    external.stage_complete = false;
    sampler_before = sampler;
    snapshot_seal = snapshot;
    if (!external_stage(context, &sampler, &external)) {
        return NATIVE_ARCADE_PLAYER_BODY_CALLBACK_VETO;
    }
    if (!sampler_equal(&sampler, &sampler_before) ||
        !snapshot_equal(&snapshot, &snapshot_seal) ||
        !sampler_valid(&sampler) || !external.stage_complete ||
        external.halt > NATIVE_ARCADE_PLAYER_EXTERNAL_FINISHED ||
        external.body.body_start_x != next.state.body.body_start_x ||
        external.body.body_start_y != next.state.body.body_start_y ||
        external.body.body_start_z != next.state.body.body_start_z) {
        return NATIVE_ARCADE_PLAYER_BODY_CALLBACK_INVALID;
    }
    if (external.halt != NATIVE_ARCADE_PLAYER_EXTERNAL_CONTINUE) {
        return NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD;
    }
    canonical_grid = next.grid;
    if (signed_high_word(external.body.x) != canonical_grid.x_word ||
        signed_high_word(external.body.y) != canonical_grid.y_word ||
        signed_high_word(external.body.z) != canonical_grid.z_word) {
        if (!resample_grid(&sampler_before, &external.body,
                           &canonical_grid)) {
            return NATIVE_ARCADE_PLAYER_BODY_UNRESOLVED_TERRAIN;
        }
    }
    if (!grid_semantics_equal(&external.grid, &canonical_grid)) {
        return NATIVE_ARCADE_PLAYER_BODY_CALLBACK_INVALID;
    }
    next.state.body = external.body;
    next.grid = canonical_grid;

    if (!bind_transaction(course, runtime, dynamic_runtime,
                          &fresh_snapshot, &fresh_region) ||
        fresh_region != region_table ||
        fresh_region->identity != region_table->identity ||
        !snapshot_equal(&snapshot, &fresh_snapshot)) {
        return NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT;
    }
    if (!native_arcade_region_departure(
            region_table, next.state.progress.live_layer,
            next.grid.previous_cell_a, next.grid.previous_cell_b,
            next.grid.cell_a, next.grid.cell_b, &next.region)) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_RUNTIME;
    }
    if (next.region.event == NATIVE_ARCADE_REGION_EVENT_FINISH) {
        return NATIVE_ARCADE_PLAYER_BODY_FINISH_HOLD;
    }
    if (next.region.event == NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED) {
        next.state.progress.live_layer = next.region.new_layer;
    }

    if (!floor_from_grid(&next.grid, &floor_z,
                         &gradient_x, &gradient_y)) {
        return NATIVE_ARCADE_PLAYER_BODY_UNRESOLVED_TERRAIN;
    }
    memset(&support_input, 0, sizeof(support_input));
    support_input.memory = next.state.support;
    support_input.vertical = (ArcadeVerticalBody){
        next.state.body.z,
        next.state.body.velocity_z,
    };
    terrain_to_support(&next.state.terrain, &support_input.terrain);
    support_input.terrain.floor_z = floor_z;
    support_input.terrain.gradient_x = gradient_x;
    support_input.terrain.gradient_y = gradient_y;
    support_input.body_start_z = next.state.body.body_start_z;
    support_input.grounded_z = next.state.grounded_z;
    support_input.x_word = next.grid.x_word;
    support_input.y_word = next.grid.y_word;
    support_input.body_start_x_word = signed_high_word(
        next.state.body.body_start_x);
    support_input.body_start_y_word = signed_high_word(
        next.state.body.body_start_y);
    next.support_result = arcade_physics_resolve_support_body(&support_input);
    next.state.support = next.support_result.memory;
    next.state.body.z = next.support_result.vertical.position_z;
    next.state.body.velocity_z = next.support_result.vertical.velocity_z;

    planar = (ArcadePlanarBody){
        next.state.body.x,
        next.state.body.y,
        next.state.body.velocity_x,
        next.state.body.velocity_y,
    };
    arcade_physics_apply_terrain_push(
        &planar, &support_input.terrain,
        next.grid.x_word, next.grid.y_word);
    next.state.body.velocity_x = planar.velocity_x;
    next.state.body.velocity_y = planar.velocity_y;

    if (!bind_transaction(course, runtime, dynamic_runtime,
                          &fresh_snapshot, &fresh_region) ||
        fresh_region != region_table ||
        !snapshot_equal(&snapshot, &fresh_snapshot)) {
        return NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT;
    }
    *result = next;
    return NATIVE_ARCADE_PLAYER_BODY_OK;
}
