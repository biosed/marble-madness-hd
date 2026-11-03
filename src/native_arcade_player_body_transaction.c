#include "native_arcade_player_body_transaction_private.h"
#include "native_arcade_barrier_private.h"

#include <limits.h>
#include <string.h>

static const uint64_t player_body_binding_magic =
    UINT64_C(0x504c4159424f4459);
static _Thread_local const NativeArcadePlayerBodySampler
    *active_external_sampler;
static _Thread_local const NativeCourseDynamicSnapshot
    *active_external_snapshot;
static _Thread_local const NativeCourseDynamicSnapshot
    *active_external_snapshot_seal;

typedef struct NativeArcadePlayerPhysicalProvenance {
    const struct NativeArcadePlayerPhysicalProvenance *self;
    const NativeArcadePlayerBodySampler *sampler;
    const NativeArcadePlayerBodySampler *sealed_sampler;
    NativeArcadeBarrierBody retained_body;
    NativeArcadeBarrierBody sealed_retained_body;
    NativeArcadeRawZeroSuppression suppression;
    NativeArcadeRawZeroSuppression sealed_suppression;
} NativeArcadePlayerPhysicalProvenance;

static _Thread_local const NativeArcadePlayerPhysicalProvenance
    *active_external_physical_provenance;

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

static uint64_t seal_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
}

static uint64_t seal_u64(uint64_t hash, uint64_t value)
{
    unsigned byte;
    for (byte = 0; byte < 8; ++byte) {
        hash = seal_byte(hash, (uint8_t)(value >> (byte * 8u)));
    }
    return hash;
}

static bool course_descriptor_equal(const NativeCourseAsset *left,
                                    const NativeCourseAsset *right)
{
    return left->magic == right->magic &&
           left->version_major == right->version_major &&
           left->version_minor == right->version_minor &&
           left->q_shift == right->q_shift &&
           left->region_count == right->region_count &&
           left->required_features == right->required_features &&
           left->course_id == right->course_id &&
           left->content_hash == right->content_hash &&
           left->name == right->name &&
           left->name_length == right->name_length &&
           left->bounds_min_x_q == right->bounds_min_x_q &&
           left->bounds_min_y_q == right->bounds_min_y_q &&
           left->bounds_min_z_q == right->bounds_min_z_q &&
           left->bounds_max_x_q == right->bounds_max_x_q &&
           left->bounds_max_y_q == right->bounds_max_y_q &&
           left->bounds_max_z_q == right->bounds_max_z_q &&
           left->types == right->types &&
           left->type_count == right->type_count &&
           left->patches == right->patches &&
           left->patch_count == right->patch_count &&
           left->height_deltas_q == right->height_deltas_q &&
           left->height_delta_count == right->height_delta_count &&
           left->cell_corner_deltas_q == right->cell_corner_deltas_q &&
           left->cell_corner_delta_count == right->cell_corner_delta_count &&
           left->cells == right->cells &&
           left->cell_count == right->cell_count &&
           left->walls == right->walls &&
           left->wall_count == right->wall_count &&
           left->anchors == right->anchors &&
           left->anchor_count == right->anchor_count &&
           left->route == right->route &&
           left->route_count == right->route_count &&
           left->extension == right->extension;
}

static bool extension_descriptor_equal(
    const NativeCourseExtension *left,
    const NativeCourseExtension *right)
{
    return left->byte_size == right->byte_size &&
           left->reserved == right->reserved &&
           left->cell_corner_deltas_q32 ==
               right->cell_corner_deltas_q32 &&
           left->cell_corner_delta_q32_count ==
               right->cell_corner_delta_q32_count &&
           left->render_triangle_masks == right->render_triangle_masks &&
           left->render_triangle_mask_count ==
               right->render_triangle_mask_count &&
           left->patch_extensions == right->patch_extensions &&
           left->patch_extension_count == right->patch_extension_count &&
           left->wall_collision_boxes == right->wall_collision_boxes &&
           left->wall_collision_box_count ==
               right->wall_collision_box_count;
}

static bool runtime_descriptor_equal(const NativeArcadeRuntime *left,
                                     const NativeArcadeRuntime *right)
{
    return left->identity == right->identity &&
           left->schema_major == right->schema_major &&
           left->schema_minor == right->schema_minor &&
           left->components == right->components &&
           left->race == right->race &&
           left->reserved[0] == right->reserved[0] &&
           left->reserved[1] == right->reserved[1] &&
           left->reserved[2] == right->reserved[2] &&
           left->course_id == right->course_id &&
           left->course_version_major == right->course_version_major &&
           left->course_version_minor == right->course_version_minor &&
           left->course_content_hash == right->course_content_hash &&
           left->stream.axis_min == right->stream.axis_min &&
           left->stream.axis_span == right->stream.axis_span &&
           left->stream.z_origin_high == right->stream.z_origin_high &&
           left->stream.selector == right->stream.selector &&
           left->setup_previous_sector == right->setup_previous_sector &&
           left->setup_sector == right->setup_sector &&
           left->setup_reserved == right->setup_reserved &&
           left->dynamic == right->dynamic &&
           left->dynamic_identity == right->dynamic_identity &&
           left->tables == right->tables &&
           left->tables_identity == right->tables_identity &&
           left->actor_tables_identity == right->actor_tables_identity;
}

static bool tables_descriptor_equal(const NativeArcadeRaceTables *left,
                                    const NativeArcadeRaceTables *right)
{
    return left->identity == right->identity &&
           left->schema_major == right->schema_major &&
           left->schema_minor == right->schema_minor &&
           left->components == right->components &&
           left->race == right->race &&
           left->reserved[0] == right->reserved[0] &&
           left->reserved[1] == right->reserved[1] &&
           left->reserved[2] == right->reserved[2] &&
           left->region == right->region &&
           left->respawn == right->respawn &&
           left->dispatcher == right->dispatcher &&
           left->landing == right->landing;
}

static bool region_descriptor_equal(const NativeArcadeRegionTable *left,
                                    const NativeArcadeRegionTable *right)
{
    return left->bytes == right->bytes &&
           left->byte_count == right->byte_count &&
           left->identity == right->identity;
}

static bool respawn_descriptor_equal(const NativeArcadeRespawnTable *left,
                                     const NativeArcadeRespawnTable *right)
{
    return left->bytes == right->bytes &&
           left->byte_count == right->byte_count &&
           left->identity == right->identity;
}

static bool dispatcher_descriptor_equal(
    const NativeArcadeDispatcherTable *left,
    const NativeArcadeDispatcherTable *right)
{
    return left->identity == right->identity &&
           left->schema_major == right->schema_major &&
           left->schema_minor == right->schema_minor &&
           left->race == right->race &&
           left->reserved[0] == right->reserved[0] &&
           left->reserved[1] == right->reserved[1] &&
           left->reserved[2] == right->reserved[2] &&
           left->record_count == right->record_count &&
           left->records == right->records;
}

static bool sidecar_descriptor_equal(
    const NativeCourseDynamicSidecar *left,
    const NativeCourseDynamicSidecar *right)
{
    return left->identity == right->identity &&
           left->asset_content_hash == right->asset_content_hash &&
           left->course_id == right->course_id &&
           left->asset_version_major == right->asset_version_major &&
           left->asset_version_minor == right->asset_version_minor &&
           left->programs == right->programs &&
           left->program_count == right->program_count &&
           left->bindings == right->bindings &&
           left->binding_count == right->binding_count &&
           left->variants == right->variants &&
           left->variant_count == right->variant_count;
}

static bool barrier_seal_equal(
    const NativeArcadePlayerBodyBarrierSeal *left,
    const NativeArcadePlayerBodyBarrierSeal *right)
{
    return left->course == right->course &&
           left->content_hash == right->content_hash &&
           left->wall_count == right->wall_count &&
           left->required_features == right->required_features &&
           left->course_id == right->course_id &&
           left->proxy_walls <= UINT8_C(1) &&
           left->proxy_walls == right->proxy_walls;
}

typedef enum AuthorityAddStatus {
    AUTHORITY_ADD_OK = 0,
    AUTHORITY_ADD_INVALID,
    AUTHORITY_ADD_OVERFLOW,
} AuthorityAddStatus;

static AuthorityAddStatus authority_add(
    NativeArcadePlayerBodyBindingPrivate *binding,
    const void *pointer, size_t count, size_t element_size)
{
    size_t bytes;
    NativeArcadePlayerBodyAuthorityRange *range;
    if (count == 0) return AUTHORITY_ADD_OK;
    if (pointer == NULL || element_size == 0 ||
        count > SIZE_MAX / element_size) {
        return AUTHORITY_ADD_INVALID;
    }
    if (binding->authority_count >=
        NATIVE_ARCADE_PLAYER_BODY_AUTHORITY_RANGES) {
        return AUTHORITY_ADD_OVERFLOW;
    }
    bytes = count * element_size;
    range = &binding->authority[binding->authority_count++];
    range->start = pointer;
    range->size = bytes;
    return AUTHORITY_ADD_OK;
}

static AuthorityAddStatus authority_graph(
    NativeArcadePlayerBodyBindingPrivate *binding,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime)
{
    const NativeCourseExtension *extension = course->extension;
    const NativeCourseDynamicSidecar *sidecar = runtime->dynamic;
    const NativeArcadeRaceTables *tables = runtime->tables;
    AuthorityAddStatus status;
    size_t program_index;
#define ADD_AUTH(pointer, count)                                           \
    do {                                                                   \
        status = authority_add(binding, (pointer), (count),                \
                               sizeof(*(pointer)));                        \
        if (status != AUTHORITY_ADD_OK) return status;                     \
    } while (0)
    ADD_AUTH(course, 1);
    ADD_AUTH(course->name, course->name_length);
    ADD_AUTH(course->types, course->type_count);
    ADD_AUTH(course->patches, course->patch_count);
    ADD_AUTH(course->height_deltas_q, course->height_delta_count);
    ADD_AUTH(course->cell_corner_deltas_q,
             course->cell_corner_delta_count);
    ADD_AUTH(course->cells, course->cell_count);
    ADD_AUTH(course->walls, course->wall_count);
    ADD_AUTH(course->anchors, course->anchor_count);
    ADD_AUTH(course->route, course->route_count);
    if (extension != NULL) {
        ADD_AUTH(extension, 1);
        ADD_AUTH(extension->cell_corner_deltas_q32,
                 extension->cell_corner_delta_q32_count);
        ADD_AUTH(extension->render_triangle_masks,
                 extension->render_triangle_mask_count);
        ADD_AUTH(extension->patch_extensions,
                 extension->patch_extension_count);
        ADD_AUTH(extension->wall_collision_boxes,
                 extension->wall_collision_box_count);
    }
    ADD_AUTH(runtime, 1);
    ADD_AUTH(dynamic_runtime, 1);
    ADD_AUTH(sidecar, 1);
    ADD_AUTH(sidecar->programs, sidecar->program_count);
    for (program_index = 0; program_index < sidecar->program_count;
         ++program_index) {
        const NativeCourseDynamicProgram *program =
            &sidecar->programs[program_index];
        size_t state_index;
        ADD_AUTH(program->states, program->state_count);
        ADD_AUTH(program->steps, program->step_count);
        for (state_index = 0; state_index < program->state_count;
             ++state_index) {
            const NativeCourseDynamicStatePatch *state =
                &program->states[state_index];
            size_t span_index;
            ADD_AUTH(state->spans, state->span_count);
            for (span_index = 0; span_index < state->span_count;
                 ++span_index) {
                const NativeCourseDynamicWordSpan *span =
                    &state->spans[span_index];
                ADD_AUTH(span->words, span->word_count);
            }
        }
    }
    ADD_AUTH(sidecar->bindings, sidecar->binding_count);
    ADD_AUTH(sidecar->variants, sidecar->variant_count);
    ADD_AUTH(tables, 1);
    ADD_AUTH(tables->region, 1);
    ADD_AUTH(tables->region->bytes, tables->region->byte_count);
    ADD_AUTH(tables->respawn, 1);
    ADD_AUTH(tables->respawn->bytes, tables->respawn->byte_count);
    ADD_AUTH(tables->dispatcher, 1);
    ADD_AUTH(tables->dispatcher->records,
             tables->dispatcher->record_count);
#undef ADD_AUTH
    return AUTHORITY_ADD_OK;
}

static uint64_t binding_semantic_seal(
    const NativeArcadePlayerBodyBindingPrivate *binding)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    hash = seal_u64(hash, binding->magic);
    hash = seal_u64(hash, binding->course_descriptor.course_id);
    hash = seal_u64(hash, binding->course_descriptor.content_hash);
    hash = seal_u64(hash, binding->runtime_descriptor.identity);
    hash = seal_u64(hash, binding->tables_descriptor.identity);
    hash = seal_u64(hash, binding->region_descriptor.identity);
    hash = seal_u64(hash, binding->sidecar_descriptor.identity);
    hash = seal_u64(hash, binding->barrier.content_hash);
    hash = seal_u64(hash, binding->barrier.wall_count);
    hash = seal_u64(hash, binding->barrier.required_features);
    hash = seal_u64(hash, binding->barrier.course_id);
    hash = seal_u64(hash, binding->barrier.proxy_walls);
    hash = seal_u64(hash, binding->context_size);
    hash = seal_u64(hash, binding->dynamic_owner_count);
    hash = seal_u64(hash, binding->authority_count);
    for (index = 0; index < binding->authority_count; ++index) {
        hash = seal_u64(hash, binding->authority[index].size);
    }
    return hash;
}

/*
 * Replay the captured authority shape without following an unproved count.
 * Each pointer/count pair must match the next sealed byte range before that
 * count may control a nested loop.  Pointer equality is the only operation on
 * unrelated addresses.
 */
static bool authority_graph_matches(
    const NativeArcadePlayerBodyBindingPrivate *binding)
{
    const NativeCourseAsset *course = binding->course;
    const NativeCourseExtension *extension = course->extension;
    const NativeCourseDynamicSidecar *sidecar = binding->sidecar;
    const NativeArcadeRaceTables *tables = binding->runtime->tables;
    size_t cursor = 0;
    size_t program_index;
#define MATCH_AUTH(pointer, count)                                        \
    do {                                                                   \
        size_t match_count_ = (count);                                     \
        size_t match_size_;                                                \
        if (match_count_ != 0 &&                                           \
            ((pointer) == NULL ||                                          \
             match_count_ > SIZE_MAX / sizeof(*(pointer)))) {             \
            return false;                                                  \
        }                                                                  \
        if (match_count_ != 0) {                                           \
            match_size_ = match_count_ * sizeof(*(pointer));               \
            if (cursor >= binding->authority_count ||                      \
                binding->authority[cursor].start !=                        \
                    (const unsigned char *)(const void *)(pointer) ||       \
                binding->authority[cursor].size != match_size_) {          \
                return false;                                              \
            }                                                              \
            ++cursor;                                                      \
        }                                                                  \
    } while (0)
    MATCH_AUTH(course, 1);
    MATCH_AUTH(course->name, course->name_length);
    MATCH_AUTH(course->types, course->type_count);
    MATCH_AUTH(course->patches, course->patch_count);
    MATCH_AUTH(course->height_deltas_q, course->height_delta_count);
    MATCH_AUTH(course->cell_corner_deltas_q,
               course->cell_corner_delta_count);
    MATCH_AUTH(course->cells, course->cell_count);
    MATCH_AUTH(course->walls, course->wall_count);
    MATCH_AUTH(course->anchors, course->anchor_count);
    MATCH_AUTH(course->route, course->route_count);
    if (extension != NULL) {
        MATCH_AUTH(extension, 1);
        MATCH_AUTH(extension->cell_corner_deltas_q32,
                   extension->cell_corner_delta_q32_count);
        MATCH_AUTH(extension->render_triangle_masks,
                   extension->render_triangle_mask_count);
        MATCH_AUTH(extension->patch_extensions,
                   extension->patch_extension_count);
        MATCH_AUTH(extension->wall_collision_boxes,
                   extension->wall_collision_box_count);
    }
    MATCH_AUTH(binding->runtime, 1);
    MATCH_AUTH(binding->dynamic_runtime, 1);
    MATCH_AUTH(sidecar, 1);
    MATCH_AUTH(sidecar->programs, sidecar->program_count);
    for (program_index = 0; program_index < sidecar->program_count;
         ++program_index) {
        const NativeCourseDynamicProgram *program =
            &sidecar->programs[program_index];
        size_t state_index;
        MATCH_AUTH(program->states, program->state_count);
        MATCH_AUTH(program->steps, program->step_count);
        for (state_index = 0; state_index < program->state_count;
             ++state_index) {
            const NativeCourseDynamicStatePatch *state =
                &program->states[state_index];
            size_t span_index;
            MATCH_AUTH(state->spans, state->span_count);
            for (span_index = 0; span_index < state->span_count;
                 ++span_index) {
                const NativeCourseDynamicWordSpan *span =
                    &state->spans[span_index];
                MATCH_AUTH(span->words, span->word_count);
            }
        }
    }
    MATCH_AUTH(sidecar->bindings, sidecar->binding_count);
    MATCH_AUTH(sidecar->variants, sidecar->variant_count);
    MATCH_AUTH(tables, 1);
    MATCH_AUTH(tables->region, 1);
    MATCH_AUTH(tables->region->bytes, tables->region->byte_count);
    MATCH_AUTH(tables->respawn, 1);
    MATCH_AUTH(tables->respawn->bytes, tables->respawn->byte_count);
    MATCH_AUTH(tables->dispatcher, 1);
    MATCH_AUTH(tables->dispatcher->records,
               tables->dispatcher->record_count);
#undef MATCH_AUTH
    return cursor == binding->authority_count;
}

static bool binding_valid(
    const NativeArcadePlayerBodyBinding *binding,
    NativeArcadePlayerBodyBindingPrivate *loaded)
{
    NativeArcadePlayerBodyBindingPrivate next;
    size_t index;
    if (binding == NULL || loaded == NULL) return false;
    memcpy(&next, binding, sizeof(next));
    if (next.self != binding || next.sealed_self != binding ||
        next.magic != player_body_binding_magic ||
        next.sealed_magic != next.magic ||
        next.semantic_seal != next.sealed_semantic_seal ||
        next.course == NULL || next.course != next.sealed_course ||
        next.runtime == NULL || next.runtime != next.sealed_runtime ||
        next.dynamic_runtime == NULL ||
        next.dynamic_runtime != next.sealed_dynamic_runtime ||
        next.region == NULL || next.region != next.sealed_region ||
        next.sidecar == NULL || next.sidecar != next.sealed_sidecar ||
        next.input_slot == NULL ||
        next.input_slot != next.sealed_input_slot ||
        next.result_slot == NULL ||
        next.result_slot != next.sealed_result_slot ||
        next.context_slot != next.sealed_context_slot ||
        next.context_size != next.sealed_context_size ||
        next.dynamic_owner_count != next.sealed_dynamic_owner_count ||
        next.authority_count != next.sealed_authority_count ||
        next.authority_count == 0 ||
        next.authority_count >
            NATIVE_ARCADE_PLAYER_BODY_AUTHORITY_RANGES ||
        !course_descriptor_equal(next.course,
                                 &next.course_descriptor) ||
        !runtime_descriptor_equal(next.runtime,
                                  &next.runtime_descriptor) ||
        !tables_descriptor_equal(next.runtime->tables,
                                 &next.tables_descriptor) ||
        !region_descriptor_equal(next.region,
                                 &next.region_descriptor) ||
        !respawn_descriptor_equal(next.runtime->tables->respawn,
                                  &next.respawn_descriptor) ||
        !dispatcher_descriptor_equal(
            next.runtime->tables->dispatcher,
            &next.dispatcher_descriptor) ||
        !sidecar_descriptor_equal(next.sidecar,
                                  &next.sidecar_descriptor) ||
        !barrier_seal_equal(&next.barrier,
                            &next.sealed_barrier) ||
        next.barrier.course != next.course ||
        next.barrier.content_hash != next.course->content_hash ||
        next.barrier.wall_count != next.course->wall_count ||
        next.barrier.required_features !=
            next.course->required_features ||
        next.barrier.course_id != next.course->course_id ||
        next.barrier.proxy_walls !=
            (next.course->course_id == NATIVE_COURSE_ID_PRACTICE
                 ? UINT8_C(1)
                 : UINT8_C(0)) ||
        next.dynamic_runtime->sidecar != next.sidecar ||
        next.dynamic_runtime->sidecar_identity !=
            next.sidecar_descriptor.identity ||
        next.dynamic_runtime->owner_count != next.dynamic_owner_count ||
        next.dynamic_runtime->tick_phase >=
            NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY ||
        (next.course->extension != NULL &&
         !extension_descriptor_equal(
             next.course->extension,
             &next.extension_descriptor)) ||
        binding_semantic_seal(&next) != next.semantic_seal) {
        return false;
    }
    for (index = 0; index < next.authority_count; ++index) {
        if (next.authority[index].start !=
                next.sealed_authority[index].start ||
            next.authority[index].size !=
                next.sealed_authority[index].size) {
            return false;
        }
    }
    if (!authority_graph_matches(&next)) return false;
    *loaded = next;
    return true;
}

static bool snapshot_fast(const NativeArcadePlayerBodyBinding *binding,
                          NativeCourseDynamicSnapshot *snapshot)
{
    NativeArcadePlayerBodyBindingPrivate binding_private;
    const NativeCourseDynamicRuntime *runtime;
    NativeCourseDynamicSnapshot next = {0};
    if (snapshot == NULL ||
        !binding_valid(binding, &binding_private)) return false;
    runtime = binding_private.dynamic_runtime;
    next.sidecar = binding_private.sidecar;
    next.sidecar_identity = runtime->sidecar_identity;
    next.generation = runtime->generation;
    next.previous_generation = runtime->previous_generation;
    next.geometry_epoch = runtime->geometry_epoch;
    next.previous_geometry_epoch = runtime->previous_geometry_epoch;
    memcpy(next.words, runtime->words, sizeof(next.words));
    memcpy(next.previous_words, runtime->previous_words,
           sizeof(next.previous_words));
    *snapshot = next;
    return true;
}

NativeArcadePlayerBodyBindingStatus native_arcade_player_body_binding_init(
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    const NativeArcadePlayerBodyState *input_slot,
    void *context_slot,
    size_t context_size,
    NativeArcadePlayerBodyResult *result_slot,
    NativeArcadePlayerBodyBinding *binding)
{
    NativeArcadePlayerBodyBindingPrivate next;
    NativeArcadePlayerBodyBinding published = {0};
    NativeArcadeBarrierProvider barrier_provider;
    NativeCourseDynamicSnapshot snapshot;
    const void *slots[4];
    size_t slot_sizes[4];
    size_t slot_count;
    size_t left;
    size_t right;
    AuthorityAddStatus graph_status;
    if (course == NULL || runtime == NULL || dynamic_runtime == NULL ||
        input_slot == NULL || result_slot == NULL || binding == NULL ||
        (context_slot == NULL) != (context_size == 0) ||
        context_size > NATIVE_ARCADE_PLAYER_BODY_CONTEXT_MAX_BYTES) {
        return NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_ARGUMENT;
    }
    if (!native_arcade_runtime_validate(
            runtime, course,
            NATIVE_ARCADE_RUNTIME_DYNAMIC | NATIVE_ARCADE_RUNTIME_REGION) ||
        runtime->dynamic == NULL || runtime->tables == NULL ||
        runtime->tables->region == NULL ||
        runtime->tables->respawn == NULL ||
        runtime->tables->dispatcher == NULL ||
        dynamic_runtime->sidecar != runtime->dynamic ||
        dynamic_runtime->sidecar_identity != runtime->dynamic_identity ||
        !native_course_dynamic_snapshot(dynamic_runtime, &snapshot) ||
        snapshot.sidecar != runtime->dynamic ||
        snapshot.sidecar_identity != runtime->dynamic_identity ||
        !native_course_dynamic_sidecar_targets_course(
            snapshot.sidecar, course) ||
        !native_course_arcade_support_available(course) ||
        !native_arcade_region_descriptor_valid(runtime->tables->region)) {
        return NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_RUNTIME;
    }
    if (native_arcade_barrier_provider_init(course, &barrier_provider) !=
        NATIVE_ARCADE_BARRIER_OK) {
        return NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_RUNTIME;
    }
    memset(&next, 0, sizeof(next));
    next.magic = player_body_binding_magic;
    next.course = course;
    next.runtime = runtime;
    next.dynamic_runtime = dynamic_runtime;
    next.region = runtime->tables->region;
    next.sidecar = runtime->dynamic;
    next.barrier.course = barrier_provider.course;
    next.barrier.content_hash = barrier_provider.content_hash;
    next.barrier.wall_count = barrier_provider.wall_count;
    next.barrier.required_features = barrier_provider.required_features;
    next.barrier.course_id = barrier_provider.course_id;
    next.barrier.proxy_walls = barrier_provider.proxy_walls
                                   ? UINT8_C(1)
                                   : UINT8_C(0);
    next.input_slot = input_slot;
    next.result_slot = result_slot;
    next.context_slot = context_slot;
    next.context_size = context_size;
    next.course_descriptor = *course;
    next.runtime_descriptor = *runtime;
    next.tables_descriptor = *runtime->tables;
    next.region_descriptor = *runtime->tables->region;
    next.respawn_descriptor = *runtime->tables->respawn;
    next.dispatcher_descriptor = *runtime->tables->dispatcher;
    next.sidecar_descriptor = *runtime->dynamic;
    if (course->extension != NULL) {
        next.extension_descriptor = *course->extension;
    }
    next.dynamic_owner_count = dynamic_runtime->owner_count;
    graph_status = authority_graph(&next, course, runtime, dynamic_runtime);
    if (graph_status == AUTHORITY_ADD_OVERFLOW) {
        return NATIVE_ARCADE_PLAYER_BODY_BINDING_GRAPH_OVERFLOW;
    }
    if (graph_status != AUTHORITY_ADD_OK) {
        return NATIVE_ARCADE_PLAYER_BODY_BINDING_INVALID_RUNTIME;
    }
    slots[0] = input_slot;
    slot_sizes[0] = sizeof(*input_slot);
    slots[1] = result_slot;
    slot_sizes[1] = sizeof(*result_slot);
    slots[2] = binding;
    slot_sizes[2] = sizeof(*binding);
    slot_count = 3;
    if (context_slot != NULL) {
        slots[3] = context_slot;
        slot_sizes[3] = context_size;
        slot_count = 4;
    }
    for (left = 0; left < slot_count; ++left) {
        for (right = left + 1; right < slot_count; ++right) {
            if (storage_ranges_overlap(slots[left], slot_sizes[left],
                                       slots[right], slot_sizes[right])) {
                return NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP;
            }
        }
        for (right = 0; right < next.authority_count; ++right) {
            if (storage_ranges_overlap(
                    slots[left], slot_sizes[left],
                    next.authority[right].start,
                    next.authority[right].size)) {
                return NATIVE_ARCADE_PLAYER_BODY_BINDING_STORAGE_OVERLAP;
            }
        }
    }
    next.self = binding;
    next.sealed_self = binding;
    next.sealed_magic = next.magic;
    next.sealed_course = next.course;
    next.sealed_runtime = next.runtime;
    next.sealed_dynamic_runtime = next.dynamic_runtime;
    next.sealed_region = next.region;
    next.sealed_sidecar = next.sidecar;
    next.sealed_barrier = next.barrier;
    next.sealed_input_slot = next.input_slot;
    next.sealed_result_slot = next.result_slot;
    next.sealed_context_slot = next.context_slot;
    next.sealed_context_size = next.context_size;
    next.sealed_dynamic_owner_count = next.dynamic_owner_count;
    next.sealed_authority_count = next.authority_count;
    memcpy(next.sealed_authority, next.authority,
           next.authority_count * sizeof(next.authority[0]));
    next.semantic_seal = binding_semantic_seal(&next);
    next.sealed_semantic_seal = next.semantic_seal;
    memcpy(&published, &next, sizeof(next));
    *binding = published;
    return NATIVE_ARCADE_PLAYER_BODY_BINDING_OK;
}

static bool player_state_valid(const NativeArcadePlayerBodyState *state)
{
    if (state == NULL || state->support.state > ARCADE_SUPPORT_AIRBORNE) {
        return false;
    }
    return true;
}

static bool sampler_valid(const NativeArcadePlayerBodySampler *sampler)
{
    NativeArcadePlayerBodyBindingPrivate binding_private;
    if (sampler == NULL || sampler->self != sampler ||
        !binding_valid(sampler->binding, &binding_private) ||
        sampler->course == NULL ||
        sampler->snapshot == NULL ||
        sampler->course != binding_private.course ||
        sampler->snapshot->sidecar != binding_private.sidecar ||
        sampler->course->course_id != sampler->course_id ||
        sampler->course->version_major != sampler->course_version_major ||
        sampler->course->version_minor != sampler->course_version_minor ||
        sampler->course->content_hash != sampler->course_content_hash ||
        sampler->snapshot->sidecar == NULL ||
        sampler->snapshot->sidecar_identity != sampler->dynamic_identity ||
        sampler->snapshot->sidecar->identity != sampler->dynamic_identity ||
        sampler->snapshot->sidecar->asset_content_hash !=
            sampler->course_content_hash ||
        sampler->snapshot->sidecar->course_id != sampler->course_id ||
        sampler->snapshot->sidecar->asset_version_major !=
            sampler->course_version_major ||
        sampler->snapshot->sidecar->asset_version_minor !=
            sampler->course_version_minor) {
        return false;
    }
    return true;
}

static bool sampler_equal(const NativeArcadePlayerBodySampler *left,
                          const NativeArcadePlayerBodySampler *right)
{
    return left->self == right->self &&
           left->binding == right->binding &&
           left->course == right->course &&
           left->snapshot == right->snapshot &&
           left->course_id == right->course_id &&
           left->course_version_major == right->course_version_major &&
           left->course_version_minor == right->course_version_minor &&
           left->course_content_hash == right->course_content_hash &&
           left->dynamic_identity == right->dynamic_identity;
}

static NativeCourseCornerOverlayResult snapshot_corner_lookup(
    const NativeCourseDynamicSnapshot *snapshot,
    uint32_t patch_id, uint32_t cell_index, uint8_t corner,
    int32_t *delta_q)
{
    const NativeCourseDynamicSidecar *sidecar = snapshot->sidecar;
    size_t binding_index;
    for (binding_index = 0; binding_index < sidecar->binding_count;
         ++binding_index) {
        const NativeCourseDynamicCornerBinding *binding =
            &sidecar->bindings[binding_index];
        size_t variant_index;
        if (binding->patch_id != patch_id ||
            binding->cell_index != cell_index ||
            binding->corner_index != corner) {
            continue;
        }
        if (binding->word_index >= NATIVE_COURSE_DYNAMIC_WORD_COUNT ||
            (uint64_t)binding->variant_offset + binding->variant_count >
                sidecar->variant_count) {
            return NATIVE_COURSE_CORNER_UNRESOLVED;
        }
        for (variant_index = 0; variant_index < binding->variant_count;
             ++variant_index) {
            const NativeCourseDynamicCornerVariant *variant =
                &sidecar->variants[binding->variant_offset + variant_index];
            if (variant->raw_word == snapshot->words[binding->word_index]) {
                *delta_q = variant->delta_q;
                return NATIVE_COURSE_CORNER_VALUE;
            }
        }
        return NATIVE_COURSE_CORNER_UNRESOLVED;
    }
    return NATIVE_COURSE_CORNER_UNBOUND;
}

static bool cell_corner_words(
    const NativeArcadePlayerBodySampler *sampler,
    int32_t cell_a, int32_t cell_b, int16_t corners[4])
{
    const NativeCourseAsset *course = sampler->course;
    const NativeCoursePatch *patch;
    const NativeCoursePatchExtension *patch_extension;
    uint32_t cell_index;
    uint8_t corner;

    corners[0] = corners[1] = corners[2] = corners[3] = 0;
    if (course->patch_count != 1 ||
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
    for (corner = 0; corner < 4; ++corner) {
        NativeCourseCornerOverlayResult overlay_result;
        int32_t delta_q = 0;
        overlay_result = snapshot_corner_lookup(
            sampler->snapshot, patch->id, cell_index, corner, &delta_q);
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
    if (sampler == NULL || sampler != active_external_sampler ||
        sampler->snapshot != active_external_snapshot ||
        active_external_snapshot == NULL ||
        active_external_snapshot_seal == NULL ||
        !snapshot_equal(active_external_snapshot,
                        active_external_snapshot_seal) ||
        scratch == NULL) return false;
    return resample_grid(sampler, &scratch->body, &scratch->grid);
}

const NativeCourseAsset *native_arcade_player_body_sampler_course(
    const NativeArcadePlayerBodySampler *sampler)
{
    if (sampler == NULL || sampler != active_external_sampler ||
        sampler->snapshot != active_external_snapshot ||
        active_external_snapshot == NULL ||
        active_external_snapshot_seal == NULL ||
        !snapshot_equal(active_external_snapshot,
                        active_external_snapshot_seal) ||
        !sampler_valid(sampler)) {
        return NULL;
    }
    return sampler->course;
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

/*
 * A retained terrain edge owns the exact midpoint tie even though its strict
 * high-word predicate has not fired yet.  The later full-Q19 raw-zero sphere
 * footprint must not preempt that tie.  Raw-zero side numbering describes
 * the face of the neighbouring high cell, hence the opposite-side mapping.
 */
static void add_duplicate_raw_zero_face(
    const NativeCourseAsset *course, int32_t column, int32_t row,
    uint8_t side, NativeArcadeRawZeroSuppression *suppression)
{
    const NativeCoursePatch *patch;
    uint64_t cell_index;
    NativeArcadeRawZeroFace *face;
    if (course == NULL || suppression == NULL ||
        course->patch_count != 1 || course->patches == NULL ||
        suppression->count >= NATIVE_ARCADE_RAW_ZERO_SUPPRESSION_MAX) {
        return;
    }
    patch = &course->patches[0];
    if (column < 0 || row < 0 ||
        (uint32_t)column >= patch->columns ||
        (uint32_t)row >= patch->rows) {
        return;
    }
    cell_index = (uint64_t)(uint32_t)row * patch->columns +
                 (uint32_t)column;
    if (cell_index >= patch->cell_count || cell_index > UINT32_MAX) {
        return;
    }
    for (uint8_t index = 0; index < suppression->count; ++index) {
        if (suppression->face[index].patch_id == patch->id &&
            suppression->face[index].cell_index == (uint32_t)cell_index &&
            suppression->face[index].side == side) {
            return;
        }
    }
    face = &suppression->face[suppression->count++];
    face->patch_id = patch->id;
    face->cell_index = (uint32_t)cell_index;
    face->side = side;
}

static NativeArcadeRawZeroSuppression duplicate_raw_zero_faces(
    const NativeCourseAsset *course,
    const NativeArcadeBarrierBody *body,
    const NativeArcadePlayerGridScratch *grid,
    const NativeArcadePlayerTerrainMemory *terrain)
{
    NativeArcadeRawZeroSuppression suppression = {0};
    const uint8_t *flag = terrain->edge_flag;
    const int16_t *height = terrain->edge_height;
    const int64_t footprint = INT64_C(4) << 16;
    const int64_t cell_size = INT64_C(1) << 19;
    int64_t first_column = floor_divide_i64(
        (int64_t)body->x - footprint, cell_size);
    int64_t last_column = floor_divide_i64(
        (int64_t)body->x + footprint, cell_size);
    int64_t first_row = floor_divide_i64(
        (int64_t)body->y - footprint, cell_size);
    int64_t last_row = floor_divide_i64(
        (int64_t)body->y + footprint, cell_size);
    if (grid->fraction_a == UINT8_C(4) &&
        flag[NATIVE_COURSE_STEP_WEST] >= UINT8_C(1) &&
        flag[NATIVE_COURSE_STEP_WEST] <= UINT8_C(2) &&
        height[NATIVE_COURSE_STEP_WEST] >= 4) {
        for (int64_t row = first_row; row <= last_row; ++row) {
            if (row >= INT32_MIN && row <= INT32_MAX) {
                add_duplicate_raw_zero_face(
                    course, (int32_t)grid->cell_a - 1, (int32_t)row,
                    NATIVE_ARCADE_RAW_ZERO_EAST, &suppression);
            }
        }
    }
    if (grid->fraction_b == UINT8_C(4) &&
        flag[NATIVE_COURSE_STEP_NORTH] >= UINT8_C(1) &&
        flag[NATIVE_COURSE_STEP_NORTH] <= UINT8_C(2) &&
        height[NATIVE_COURSE_STEP_NORTH] >= 4) {
        for (int64_t column = first_column;
             column <= last_column; ++column) {
            if (column >= INT32_MIN && column <= INT32_MAX) {
                add_duplicate_raw_zero_face(
                    course, (int32_t)column,
                    (int32_t)grid->cell_b + 1,
                    NATIVE_ARCADE_RAW_ZERO_SOUTH, &suppression);
            }
        }
    }
    if (grid->fraction_a == UINT8_C(4) &&
        flag[NATIVE_COURSE_STEP_EAST] >= UINT8_C(1) &&
        flag[NATIVE_COURSE_STEP_EAST] <= UINT8_C(2) &&
        height[NATIVE_COURSE_STEP_EAST] >= 4) {
        for (int64_t row = first_row; row <= last_row; ++row) {
            if (row >= INT32_MIN && row <= INT32_MAX) {
                add_duplicate_raw_zero_face(
                    course, (int32_t)grid->cell_a + 1, (int32_t)row,
                    NATIVE_ARCADE_RAW_ZERO_WEST, &suppression);
            }
        }
    }
    if (grid->fraction_b == UINT8_C(4) &&
        flag[NATIVE_COURSE_STEP_SOUTH] >= UINT8_C(1) &&
        flag[NATIVE_COURSE_STEP_SOUTH] <= UINT8_C(2) &&
        height[NATIVE_COURSE_STEP_SOUTH] >= 4) {
        for (int64_t column = first_column;
             column <= last_column; ++column) {
            if (column >= INT32_MIN && column <= INT32_MAX) {
                add_duplicate_raw_zero_face(
                    course, (int32_t)column,
                    (int32_t)grid->cell_b - 1,
                    NATIVE_ARCADE_RAW_ZERO_NORTH, &suppression);
            }
        }
    }
    return suppression;
}

static bool raw_zero_suppression_equal(
    const NativeArcadeRawZeroSuppression *left,
    const NativeArcadeRawZeroSuppression *right)
{
    if (left->count != right->count ||
        left->count > NATIVE_ARCADE_RAW_ZERO_SUPPRESSION_MAX) {
        return false;
    }
    for (uint8_t index = 0; index < left->count; ++index) {
        if (left->face[index].patch_id != right->face[index].patch_id ||
            left->face[index].cell_index != right->face[index].cell_index ||
            left->face[index].side != right->face[index].side ||
            left->face[index].side >= NATIVE_ARCADE_RAW_ZERO_SIDE_COUNT) {
            return false;
        }
    }
    return true;
}

static bool barrier_body_equal(const NativeArcadeBarrierBody *left,
                               const NativeArcadeBarrierBody *right)
{
    return left->x == right->x && left->y == right->y &&
           left->z == right->z &&
           left->velocity_x == right->velocity_x &&
           left->velocity_y == right->velocity_y &&
           left->velocity_z == right->velocity_z &&
           left->body_start_x == right->body_start_x &&
           left->body_start_y == right->body_start_y &&
           left->body_start_z == right->body_start_z;
}

static bool physical_provenance_valid(
    const NativeArcadePlayerPhysicalProvenance *provenance,
    const NativeArcadePlayerBodySampler *sampler)
{
    return provenance != NULL && provenance->self == provenance &&
           provenance->sampler == sampler &&
           provenance->sealed_sampler == sampler &&
           barrier_body_equal(&provenance->retained_body,
                              &provenance->sealed_retained_body) &&
           raw_zero_suppression_equal(
               &provenance->suppression,
               &provenance->sealed_suppression);
}

static NativeCourseCornerOverlayResult physical_overlay_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner, int32_t *delta_q)
{
    const NativeArcadePlayerBodySampler *sampler = context;
    if (sampler == NULL || delta_q == NULL) {
        return NATIVE_COURSE_CORNER_UNRESOLVED;
    }
    return snapshot_corner_lookup(
        sampler->snapshot, patch_id, cell_index, corner, delta_q);
}

static bool physical_overlay_validate(
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseAsset *course)
{
    const NativeArcadePlayerBodySampler *sampler;
    if (overlay == NULL || overlay->context == NULL ||
        overlay->lookup != physical_overlay_lookup ||
        overlay->validate_current != physical_overlay_validate) {
        return false;
    }
    sampler = overlay->context;
    return sampler == active_external_sampler &&
           sampler->snapshot == active_external_snapshot &&
           active_external_snapshot != NULL &&
           active_external_snapshot_seal != NULL &&
           snapshot_equal(active_external_snapshot,
                          active_external_snapshot_seal) &&
           sampler->course == course &&
           overlay->identity == sampler->snapshot->sidecar_identity &&
           overlay->generation == sampler->snapshot->geometry_epoch;
}

bool native_arcade_player_body_physical_continuation(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    NativeArcadePlayerBodyBindingPrivate binding_private;
    NativeArcadeBarrierProvider provider;
    NativeCourseCornerOverlay overlay;
    NativeArcadeBarrierResult barrier_result;
    NativeArcadePlayerBodyExternalScratch next;
    const NativeArcadePlayerPhysicalProvenance *provenance =
        active_external_physical_provenance;
    const NativeArcadeRawZeroSuppression *suppression;
    (void)context;

    if (sampler == NULL || sampler != active_external_sampler ||
        sampler->snapshot != active_external_snapshot ||
        active_external_snapshot == NULL ||
        active_external_snapshot_seal == NULL ||
        !snapshot_equal(active_external_snapshot,
                        active_external_snapshot_seal) ||
        !sampler_valid(sampler) ||
        !physical_provenance_valid(provenance, sampler) ||
        !binding_valid(sampler->binding, &binding_private) ||
        scratch == NULL || scratch->stage_complete ||
        scratch->halt != NATIVE_ARCADE_PLAYER_EXTERNAL_CONTINUE) {
        return false;
    }

    provider.course = binding_private.barrier.course;
    provider.content_hash = binding_private.barrier.content_hash;
    provider.wall_count = binding_private.barrier.wall_count;
    provider.required_features = binding_private.barrier.required_features;
    provider.course_id = binding_private.barrier.course_id;
    provider.proxy_walls = binding_private.barrier.proxy_walls != 0;
    suppression = barrier_body_equal(
                      &scratch->body, &provenance->retained_body)
                      ? &provenance->suppression
                      : NULL;
    overlay = (NativeCourseCornerOverlay){
        .context = sampler,
        .lookup = physical_overlay_lookup,
        .identity = sampler->snapshot->sidecar_identity,
        .generation = sampler->snapshot->geometry_epoch,
        .validate_current = physical_overlay_validate,
    };
    if (native_arcade_barrier_resolve_physical_after_terrain(
            &provider, &overlay, &scratch->body,
            suppression,
            &barrier_result) != NATIVE_ARCADE_BARRIER_OK) {
        return false;
    }

    next = *scratch;
    next.body = barrier_result.body;
    if (barrier_result.grid_dirty &&
        !native_arcade_player_body_external_resample(sampler, &next)) {
        return false;
    }
    next.stage_complete = true;
    *scratch = next;
    return true;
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
    const NativeArcadePlayerBodyBinding *binding,
    const NativeArcadePlayerBodyState *input,
    NativeArcadePlayerBodyExternalStage external_stage,
    void *context,
    size_t context_size,
    NativeArcadePlayerBodyResult *result)
{
    NativeArcadePlayerBodyBindingPrivate binding_private;
    NativeCourseDynamicSnapshot snapshot;
    NativeCourseDynamicSnapshot snapshot_seal;
    NativeCourseDynamicSnapshot fresh_snapshot;
    const NativeCourseAsset *course;
    const NativeArcadeRegionTable *region_table;
    NativeArcadePlayerBodySampler sampler;
    NativeArcadePlayerBodySampler sampler_before;
    NativeArcadePlayerPhysicalProvenance physical_provenance;
    NativeArcadePlayerBodyExternalScratch external;
    NativeArcadePlayerGridScratch canonical_grid;
    NativeArcadePlayerBodyResult next;
    ArcadeSupportBodyInput support_input;
    ArcadePlanarBody planar;
    int32_t floor_z;
    int16_t gradient_x;
    int16_t gradient_y;
    const NativeArcadePlayerBodySampler *previous_external_sampler;
    const NativeCourseDynamicSnapshot *previous_external_snapshot;
    const NativeCourseDynamicSnapshot *previous_external_snapshot_seal;
    const NativeArcadePlayerPhysicalProvenance
        *previous_external_physical_provenance;
    NativeArcadeRawZeroSuppression raw_zero_suppression;
    bool callback_ok;

    if (binding == NULL || input == NULL || external_stage == NULL ||
        result == NULL) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_ARGUMENT;
    }
    if (!binding_valid(binding, &binding_private) ||
        input != binding_private.input_slot ||
        result != binding_private.result_slot ||
        context != binding_private.context_slot ||
        context_size != binding_private.context_size) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING;
    }
    if (!player_state_valid(input)) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_STATE;
    }
    if (!snapshot_fast(binding, &snapshot)) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING;
    }
    course = binding_private.course;
    region_table = binding_private.region;

    memset(&next, 0, sizeof(next));
    next.state = *input;
    next.confinement_applied = integrate_body(
        &next.state.body, next.state.support.state);
    next.grid.previous_cell_a = cell_from_word(
        signed_high_word(next.state.body.body_start_x));
    next.grid.previous_cell_b = cell_from_word(
        signed_high_word(next.state.body.body_start_y));
    sampler = (NativeArcadePlayerBodySampler){
        .self = &sampler,
        .binding = binding,
        .course = course,
        .snapshot = &snapshot,
        .course_id = course->course_id,
        .course_version_major = course->version_major,
        .course_version_minor = course->version_minor,
        .course_content_hash = course->content_hash,
        .dynamic_identity = snapshot.sidecar_identity,
    };
    if (!resample_grid(&sampler, &next.state.body, &next.grid)) {
        return NATIVE_ARCADE_PLAYER_BODY_UNRESOLVED_TERRAIN;
    }
    classify_terrain(&next.grid, &next.state.terrain);
    raw_zero_suppression = duplicate_raw_zero_faces(
        course, &next.state.body, &next.grid, &next.state.terrain);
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
    physical_provenance.self = &physical_provenance;
    physical_provenance.sampler = &sampler;
    physical_provenance.sealed_sampler = &sampler;
    physical_provenance.retained_body = next.state.body;
    physical_provenance.sealed_retained_body = next.state.body;
    physical_provenance.suppression = raw_zero_suppression;
    physical_provenance.sealed_suppression = raw_zero_suppression;
    previous_external_sampler = active_external_sampler;
    previous_external_snapshot = active_external_snapshot;
    previous_external_snapshot_seal = active_external_snapshot_seal;
    previous_external_physical_provenance =
        active_external_physical_provenance;
    active_external_sampler = &sampler;
    active_external_snapshot = &snapshot;
    active_external_snapshot_seal = &snapshot_seal;
    active_external_physical_provenance = &physical_provenance;
    callback_ok = external_stage(context, &sampler, &external);
    active_external_sampler = previous_external_sampler;
    active_external_snapshot = previous_external_snapshot;
    active_external_snapshot_seal = previous_external_snapshot_seal;
    active_external_physical_provenance =
        previous_external_physical_provenance;
    if (!callback_ok) {
        return NATIVE_ARCADE_PLAYER_BODY_CALLBACK_VETO;
    }
    if (!binding_valid(binding, &binding_private)) {
        return NATIVE_ARCADE_PLAYER_BODY_INVALID_BINDING;
    }
    if (!sampler_equal(&sampler, &sampler_before) ||
        !snapshot_equal(&snapshot, &snapshot_seal) ||
        !physical_provenance_valid(&physical_provenance, &sampler) ||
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

    if (!snapshot_fast(binding, &fresh_snapshot) ||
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

    if (!snapshot_fast(binding, &fresh_snapshot) ||
        !snapshot_equal(&snapshot, &fresh_snapshot)) {
        return NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT;
    }
    *result = next;
    return NATIVE_ARCADE_PLAYER_BODY_OK;
}
