#include "native_arcade_player_layer_noop.h"

#include "native_arcade_dispatch_tables.h"

#include <stdint.h>
#include <string.h>

typedef struct NativeArcadePlayerLayerNoopPrivate {
    const NativeArcadePlayerLayerNoopBinding *self;
    const NativeArcadePlayerLayerNoopBinding *sealed_self;
    const NativeCourseAsset *course;
    const NativeCourseAsset *sealed_course;
    const NativeArcadeRuntime *runtime;
    const NativeArcadeRuntime *sealed_runtime;
    const NativeArcadeRaceTables *tables;
    const NativeArcadeRaceTables *sealed_tables;
    uint64_t magic;
    uint64_t sealed_magic;
    uint64_t runtime_identity;
    uint64_t sealed_runtime_identity;
    uint64_t tables_identity;
    uint64_t sealed_tables_identity;
    uint8_t race;
    uint8_t sealed_race;
    uint8_t reserved[6];
    uint64_t seal;
} NativeArcadePlayerLayerNoopPrivate;

static const uint64_t layer_noop_magic =
    UINT64_C(0x50424c4e4f4f5001);

_Static_assert(sizeof(NativeArcadePlayerLayerNoopPrivate) <=
                   sizeof(NativeArcadePlayerLayerNoopBinding),
               "opaque layer-noop binding storage is too small");
_Static_assert(_Alignof(NativeArcadePlayerLayerNoopPrivate) <=
                   _Alignof(NativeArcadePlayerLayerNoopBinding),
               "opaque layer-noop binding storage is under-aligned");
_Static_assert(offsetof(NativeArcadePlayerLayerNoopPrivate, seal) +
                       sizeof(uint64_t) ==
                   sizeof(NativeArcadePlayerLayerNoopPrivate),
               "binding seal must cover the final private field");

static uint64_t binding_seal(
    const NativeArcadePlayerLayerNoopPrivate *values)
{
    const unsigned char *bytes = (const unsigned char *)(const void *)values;
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    for (index = 0;
         index < offsetof(NativeArcadePlayerLayerNoopPrivate, seal);
         ++index) {
        hash ^= bytes[index];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static bool binding_tail_zero(
    const NativeArcadePlayerLayerNoopBinding *binding)
{
    size_t index;
    for (index = sizeof(NativeArcadePlayerLayerNoopPrivate);
         index < sizeof(*binding); ++index) {
        if (binding->opaque[index] != 0) return false;
    }
    return true;
}

static bool storage_ranges_overlap(
    const void *left, size_t left_size,
    const void *right, size_t right_size)
{
    const unsigned char *left_bytes = left;
    const unsigned char *right_bytes = right;
    size_t index;
    if (left == NULL || right == NULL || left_size == 0 || right_size == 0) {
        return false;
    }
    for (index = 0; index < left_size; ++index) {
        if (&left_bytes[index] == right_bytes) return true;
    }
    for (index = 0; index < right_size; ++index) {
        if (left_bytes == &right_bytes[index]) return true;
    }
    return false;
}

static bool binding_disjoint_range(
    const NativeArcadePlayerLayerNoopBinding *binding,
    const void *pointer, size_t count, size_t element_size)
{
    size_t byte_count;
    if (count == 0) return true;
    if (pointer == NULL || element_size == 0 ||
        count > SIZE_MAX / element_size) {
        return false;
    }
    byte_count = count * element_size;
    return !storage_ranges_overlap(
        binding, sizeof(*binding), pointer, byte_count);
}

#define BINDING_DISJOINT(binding, pointer, count)                         \
    binding_disjoint_range((binding), (pointer), (count),                 \
                           sizeof(*(pointer)))

static bool binding_disjoint_authority(
    const NativeArcadePlayerLayerNoopBinding *binding,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime)
{
    const NativeCourseExtension *extension = course->extension;
    const NativeCourseDynamicSidecar *sidecar = runtime->dynamic;
    const NativeArcadeRaceTables *tables = runtime->tables;
    size_t program_index;
    if (!BINDING_DISJOINT(binding, course, 1) ||
        !BINDING_DISJOINT(binding, course->name, course->name_length) ||
        !BINDING_DISJOINT(binding, course->types, course->type_count) ||
        !BINDING_DISJOINT(binding, course->patches, course->patch_count) ||
        !BINDING_DISJOINT(binding, course->height_deltas_q,
                          course->height_delta_count) ||
        !BINDING_DISJOINT(binding, course->cell_corner_deltas_q,
                          course->cell_corner_delta_count) ||
        !BINDING_DISJOINT(binding, course->cells, course->cell_count) ||
        !BINDING_DISJOINT(binding, course->walls, course->wall_count) ||
        !BINDING_DISJOINT(binding, course->anchors, course->anchor_count) ||
        !BINDING_DISJOINT(binding, course->route, course->route_count)) {
        return false;
    }
    if (extension != NULL &&
        (!BINDING_DISJOINT(binding, extension, 1) ||
         !BINDING_DISJOINT(binding, extension->cell_corner_deltas_q32,
                           extension->cell_corner_delta_q32_count) ||
         !BINDING_DISJOINT(binding, extension->render_triangle_masks,
                           extension->render_triangle_mask_count) ||
         !BINDING_DISJOINT(binding, extension->patch_extensions,
                           extension->patch_extension_count) ||
         !BINDING_DISJOINT(binding, extension->wall_collision_boxes,
                           extension->wall_collision_box_count))) {
        return false;
    }
    if (!BINDING_DISJOINT(binding, runtime, 1) ||
        !BINDING_DISJOINT(binding, sidecar, 1) ||
        !BINDING_DISJOINT(binding, sidecar->programs,
                          sidecar->program_count) ||
        !BINDING_DISJOINT(binding, sidecar->bindings,
                          sidecar->binding_count) ||
        !BINDING_DISJOINT(binding, sidecar->variants,
                          sidecar->variant_count)) {
        return false;
    }
    for (program_index = 0; program_index < sidecar->program_count;
         ++program_index) {
        const NativeCourseDynamicProgram *program =
            &sidecar->programs[program_index];
        size_t state_index;
        if (!BINDING_DISJOINT(binding, program->states,
                              program->state_count) ||
            !BINDING_DISJOINT(binding, program->steps,
                              program->step_count)) {
            return false;
        }
        for (state_index = 0; state_index < program->state_count;
             ++state_index) {
            const NativeCourseDynamicStatePatch *state =
                &program->states[state_index];
            size_t span_index;
            if (!BINDING_DISJOINT(binding, state->spans,
                                  state->span_count)) {
                return false;
            }
            for (span_index = 0; span_index < state->span_count;
                 ++span_index) {
                const NativeCourseDynamicWordSpan *span =
                    &state->spans[span_index];
                if (!BINDING_DISJOINT(binding, span->words,
                                      span->word_count)) {
                    return false;
                }
            }
        }
    }
    return BINDING_DISJOINT(binding, tables, 1) &&
           BINDING_DISJOINT(binding, tables->region, 1) &&
           BINDING_DISJOINT(binding, tables->region->bytes,
                            tables->region->byte_count) &&
           BINDING_DISJOINT(binding, tables->respawn, 1) &&
           BINDING_DISJOINT(binding, tables->respawn->bytes,
                            tables->respawn->byte_count) &&
           BINDING_DISJOINT(binding, tables->dispatcher, 1) &&
           BINDING_DISJOINT(binding, tables->dispatcher->records,
                            tables->dispatcher->record_count);
}

#undef BINDING_DISJOINT

static bool bool_representation_valid(const bool *value)
{
    bool false_value = false;
    bool true_value = true;
    unsigned char bytes[sizeof(bool)];
    unsigned char false_bytes[sizeof(bool)];
    unsigned char true_bytes[sizeof(bool)];
    memcpy(bytes, value, sizeof(bytes));
    memcpy(false_bytes, &false_value, sizeof(false_bytes));
    memcpy(true_bytes, &true_value, sizeof(true_bytes));
    return memcmp(bytes, false_bytes, sizeof(bytes)) == 0 ||
           memcmp(bytes, true_bytes, sizeof(bytes)) == 0;
}

static bool binding_valid(
    const NativeArcadePlayerLayerNoopBinding *binding,
    NativeArcadePlayerLayerNoopPrivate *validated)
{
    NativeArcadePlayerLayerNoopPrivate current;
    if (binding == NULL || validated == NULL) return false;
    memcpy(&current, binding->opaque, sizeof(current));
    if (current.seal == 0 || current.seal != binding_seal(&current) ||
        !binding_tail_zero(binding)) {
        return false;
    }
    if (current.self != binding || current.sealed_self != binding ||
        current.course == NULL ||
        current.course != current.sealed_course ||
        current.runtime == NULL ||
        current.runtime != current.sealed_runtime ||
        current.tables == NULL ||
        current.tables != current.sealed_tables ||
        current.magic != layer_noop_magic ||
        current.sealed_magic != current.magic ||
        current.runtime_identity == 0 ||
        current.runtime_identity != current.sealed_runtime_identity ||
        current.tables_identity == 0 ||
        current.tables_identity != current.sealed_tables_identity ||
        current.race != current.sealed_race ||
        current.race > NATIVE_ARCADE_RACE_BEGINNER ||
        !native_arcade_runtime_validate(
            current.runtime, current.course,
            NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS) ||
        current.runtime->tables != current.tables ||
        current.runtime->race != current.race ||
        current.runtime->identity != current.runtime_identity ||
        current.runtime->tables_identity != current.tables_identity ||
        current.tables->race != current.race ||
        current.tables->identity != current.tables_identity) {
        return false;
    }
    *validated = current;
    return true;
}

bool native_arcade_player_layer_noop_bind(
    NativeArcadePlayerLayerNoopBinding *binding,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime)
{
    NativeArcadePlayerLayerNoopBinding next;
    NativeArcadePlayerLayerNoopPrivate values;
    if (binding == NULL || course == NULL || runtime == NULL ||
        !native_arcade_runtime_validate(
            runtime, course, NATIVE_ARCADE_RUNTIME_PARTIAL_COMPONENTS) ||
        runtime->race > NATIVE_ARCADE_RACE_BEGINNER ||
        runtime->tables == NULL ||
        !binding_disjoint_authority(binding, course, runtime)) {
        return false;
    }
    memset(&next, 0, sizeof(next));
    memset(&values, 0, sizeof(values));
    values.self = binding;
    values.sealed_self = binding;
    values.course = course;
    values.sealed_course = course;
    values.runtime = runtime;
    values.sealed_runtime = runtime;
    values.tables = runtime->tables;
    values.sealed_tables = runtime->tables;
    values.magic = layer_noop_magic;
    values.sealed_magic = layer_noop_magic;
    values.runtime_identity = runtime->identity;
    values.sealed_runtime_identity = runtime->identity;
    values.tables_identity = runtime->tables_identity;
    values.sealed_tables_identity = runtime->tables_identity;
    values.race = runtime->race;
    values.sealed_race = runtime->race;
    values.seal = binding_seal(&values);
    memcpy(next.opaque, &values, sizeof(values));
    *binding = next;
    return true;
}

bool native_arcade_player_layer_noop(
    void *context,
    const NativeArcadePlayerPlacementPreparedView *prepared)
{
    const NativeArcadePlayerLayerNoopBinding *binding = context;
    NativeArcadePlayerLayerNoopPrivate authority;
    if (prepared == NULL ||
        !bool_representation_valid(&prepared->target_valid) ||
        !bool_representation_valid(&prepared->requires_layer_side_effect) ||
        !prepared->target_valid || !prepared->requires_layer_side_effect ||
        prepared->body == NULL || prepared->lifecycle == NULL ||
        prepared->progress == NULL || prepared->state == NULL ||
        prepared->target == NULL ||
        (prepared->transition != NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED &&
         prepared->transition != NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED) ||
        !binding_valid(binding, &authority)) {
        return false;
    }
    return prepared->runtime_race == authority.race &&
           prepared->runtime_identity == authority.runtime_identity &&
           prepared->tables_identity == authority.tables_identity;
}
