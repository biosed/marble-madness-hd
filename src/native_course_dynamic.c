#include "native_course_dynamic.h"

#include <limits.h>
#include <string.h>

static bool array_present(const void *pointer, size_t count)
{
    return (pointer != NULL) == (count != 0);
}

static bool state_patch_valid(const NativeCourseDynamicStatePatch *state)
{
    size_t i;
    if (state == NULL || state->span_count == 0 || state->spans == NULL) {
        return false;
    }
    for (i = 0; i < state->span_count; ++i) {
        const NativeCourseDynamicWordSpan *span = &state->spans[i];
        uint32_t end = (uint32_t)span->first_word + span->word_count;
        if (span->word_count == 0 || span->words == NULL ||
            end > NATIVE_COURSE_DYNAMIC_WORD_COUNT) {
            return false;
        }
    }
    return true;
}

bool native_course_dynamic_validate_sidecar(
    const NativeCourseDynamicSidecar *sidecar)
{
    size_t i;
    if (sidecar == NULL || sidecar->identity == 0 ||
        sidecar->asset_content_hash == 0 ||
        sidecar->program_count > NATIVE_COURSE_DYNAMIC_MAX_OWNERS ||
        sidecar->binding_count > (size_t)NATIVE_COURSE_MAX_CELLS * 4 ||
        sidecar->variant_count > UINT32_C(16777216) ||
        !array_present(sidecar->programs, sidecar->program_count) ||
        !array_present(sidecar->bindings, sidecar->binding_count) ||
        !array_present(sidecar->variants, sidecar->variant_count)) {
        return false;
    }
    for (i = 0; i < sidecar->program_count; ++i) {
        const NativeCourseDynamicProgram *program = &sidecar->programs[i];
        size_t j;
        if (program->activation >
                NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER ||
            (program->flags & ~NATIVE_COURSE_DYNAMIC_PUBLISH_CURRENT) != 0 ||
            program->reserved != 0 ||
            program->state_count == 0 || program->state_count > 256 ||
            program->initial_state >= program->state_count ||
            !array_present(program->states, program->state_count) ||
            program->step_count == 0 || program->step_count > 256 ||
            !array_present(program->steps, program->step_count) ||
            ((program->activation == NATIVE_COURSE_DYNAMIC_STREAMED_OWNER ||
              program->activation ==
                  NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER) &&
             program->stream_min > program->stream_max)) {
            return false;
        }
        for (j = 0; j < program->state_count; ++j) {
            if (program->states[j].span_count >
                    NATIVE_COURSE_DYNAMIC_WORD_COUNT ||
                !state_patch_valid(&program->states[j])) {
                return false;
            }
        }
        for (j = 0; j < program->step_count; ++j) {
            const NativeCourseDynamicStep *step = &program->steps[j];
            if ((step->flags & ~NATIVE_COURSE_DYNAMIC_REPEAT_START) != 0 ||
                step->op > NATIVE_COURSE_DYNAMIC_DELETE) {
                return false;
            }
            switch (step->op) {
            case NATIVE_COURSE_DYNAMIC_HOLD:
                if (step->duration_bodies == 0) return false;
                break;
            case NATIVE_COURSE_DYNAMIC_TRIGGER_ONCE:
                if (program->trigger_width == 0 ||
                    program->trigger_height == 0) {
                    return false;
                }
                break;
            case NATIVE_COURSE_DYNAMIC_ANIMATE:
                if (step->rate_bodies == 0 || step->first_state < 0 ||
                    step->last_state < 0 ||
                    (size_t)step->first_state >= program->state_count ||
                    (size_t)step->last_state >= program->state_count ||
                    step->first_state == step->last_state) {
                    return false;
                }
                break;
            case NATIVE_COURSE_DYNAMIC_JUMP:
                if (step->target_step >= program->step_count) return false;
                break;
            case NATIVE_COURSE_DYNAMIC_DELETE:
                break;
            }
        }
    }
    for (i = 0; i < sidecar->binding_count; ++i) {
        const NativeCourseDynamicCornerBinding *binding =
            &sidecar->bindings[i];
        uint64_t end = (uint64_t)binding->variant_offset +
                       binding->variant_count;
        size_t j;
        if (binding->word_index >= NATIVE_COURSE_DYNAMIC_WORD_COUNT ||
            binding->corner_index > 3 || binding->decode_lane > 3 ||
            binding->variant_count == 0 ||
            end > sidecar->variant_count || binding->reserved != 0) {
            return false;
        }
        for (j = 0; j < i; ++j) {
            const NativeCourseDynamicCornerBinding *other =
                &sidecar->bindings[j];
            if (binding->patch_id == other->patch_id &&
                binding->cell_index == other->cell_index &&
                binding->corner_index == other->corner_index) {
                return false;
            }
        }
        for (j = 0; j < binding->variant_count; ++j) {
            const NativeCourseDynamicCornerVariant *variant =
                &sidecar->variants[binding->variant_offset + j];
            size_t k;
            if (variant->reserved != 0) return false;
            for (k = 0; k < j; ++k) {
                if (variant->raw_word ==
                    sidecar->variants[binding->variant_offset + k].raw_word) {
                    return false;
                }
            }
        }
    }
    return sidecar->identity == native_course_dynamic_sidecar_hash(sidecar);
}

void native_course_dynamic_power_on(NativeCourseDynamicRuntime *runtime)
{
    if (runtime == NULL) return;
    memset(runtime, 0, sizeof(*runtime));
}

static void clear_owner_lifecycle(NativeCourseDynamicRuntime *runtime)
{
    memset(runtime->owners, 0, sizeof(runtime->owners));
    runtime->owner_count = 0;
    runtime->tick_phase = 0;
    runtime->body_count = 0;
    memset(&runtime->input, 0, sizeof(runtime->input));
}

static bool in_stream_window(const NativeCourseDynamicProgram *program,
                             NativeCourseDynamicInput input);

static bool sidecar_targets_asset(const NativeCourseDynamicSidecar *sidecar,
                                  const NativeCourseAsset *asset)
{
    size_t binding_index;
    for (binding_index = 0; binding_index < sidecar->binding_count;
         ++binding_index) {
        const NativeCourseDynamicCornerBinding *binding =
            &sidecar->bindings[binding_index];
        const NativeCoursePatch *patch = NULL;
        size_t patch_index;
        for (patch_index = 0; patch_index < asset->patch_count; ++patch_index) {
            if (asset->patches[patch_index].id == binding->patch_id) {
                patch = &asset->patches[patch_index];
                break;
            }
        }
        if (patch == NULL || binding->cell_index >= patch->cell_count ||
            (patch->flags & (NATIVE_COURSE_PATCH_CELL_CORNERS |
                             NATIVE_COURSE_PATCH_CELL_CORNERS_I32)) == 0) {
            return false;
        }
    }
    return true;
}

bool native_course_dynamic_sidecar_targets_course(
    const NativeCourseDynamicSidecar *sidecar,
    const NativeCourseAsset *asset)
{
    return native_course_dynamic_validate_sidecar(sidecar) &&
           native_course_validate(asset, NULL) &&
           asset->content_hash == sidecar->asset_content_hash &&
           asset->course_id == sidecar->course_id &&
           asset->version_major == sidecar->asset_version_major &&
           asset->version_minor == sidecar->asset_version_minor &&
           sidecar_targets_asset(sidecar, asset);
}

static bool queue_state(NativeCourseDynamicRuntime *runtime,
                        size_t owner_index, uint16_t state_index)
{
    NativeCourseDynamicOwnerRuntime *owner;
    const NativeCourseDynamicProgram *program;
    if (runtime == NULL || runtime->sidecar == NULL ||
        owner_index >= runtime->owner_count) {
        return false;
    }
    program = &runtime->sidecar->programs[owner_index];
    if (state_index >= program->state_count) return false;
    owner = &runtime->owners[owner_index];
    owner->pending_state = state_index;
    owner->pending_valid = true;
    owner->current_state = state_index;
    return true;
}

static NativeCourseCornerOverlayResult resolve_binding(
    const NativeCourseDynamicSidecar *sidecar,
    const NativeCourseDynamicCornerBinding *binding, const uint16_t *words,
    int32_t *delta_q)
{
    size_t i;
    for (i = 0; i < binding->variant_count; ++i) {
        const NativeCourseDynamicCornerVariant *variant =
            &sidecar->variants[binding->variant_offset + i];
        if (variant->raw_word == words[binding->word_index]) {
            *delta_q = variant->delta_q;
            return NATIVE_COURSE_CORNER_VALUE;
        }
    }
    return NATIVE_COURSE_CORNER_UNRESOLVED;
}

static bool resolved_geometry_differs(
    const NativeCourseDynamicRuntime *runtime,
    const uint16_t before_words[NATIVE_COURSE_DYNAMIC_WORD_COUNT])
{
    size_t i;
    for (i = 0; i < runtime->sidecar->binding_count; ++i) {
        const NativeCourseDynamicCornerBinding *binding =
            &runtime->sidecar->bindings[i];
        int32_t before_delta = 0;
        int32_t after_delta = 0;
        NativeCourseCornerOverlayResult before = resolve_binding(
            runtime->sidecar, binding, before_words, &before_delta);
        NativeCourseCornerOverlayResult after = resolve_binding(
            runtime->sidecar, binding, runtime->words, &after_delta);
        if (before != after ||
            (before == NATIVE_COURSE_CORNER_VALUE &&
             before_delta != after_delta)) {
            return true;
        }
    }
    return false;
}

static bool activate_owner(NativeCourseDynamicRuntime *runtime,
                           size_t owner_index)
{
    NativeCourseDynamicOwnerRuntime *owner;
    const NativeCourseDynamicProgram *program;
    bool applied_valid;
    uint16_t applied_state;
    bool stream_resident;
    if (runtime == NULL || runtime->sidecar == NULL ||
        owner_index >= runtime->owner_count) {
        return false;
    }
    owner = &runtime->owners[owner_index];
    program = &runtime->sidecar->programs[owner_index];
    applied_valid = owner->applied_valid;
    applied_state = owner->applied_state;
    stream_resident = owner->stream_resident;
    memset(owner, 0, sizeof(*owner));
    owner->applied_valid = applied_valid;
    owner->applied_state = applied_state;
    owner->stream_resident = stream_resident;
    owner->active = true;
    owner->current_state = program->initial_state;
    return queue_state(runtime, owner_index, program->initial_state);
}

static void deactivate_owner(NativeCourseDynamicOwnerRuntime *owner)
{
    owner->active = false;
    owner->pending_valid = false;
    owner->step_started = false;
    owner->step_body_count = 0;
}

static bool drain_pending(NativeCourseDynamicRuntime *runtime)
{
    uint16_t before_words[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
    bool published = false;
    size_t i;
    if (runtime == NULL || runtime->sidecar == NULL) return false;
    for (i = 0; i < runtime->owner_count; ++i) {
        NativeCourseDynamicOwnerRuntime *owner = &runtime->owners[i];
        const NativeCourseDynamicProgram *program =
            &runtime->sidecar->programs[i];
        const NativeCourseDynamicStatePatch *state;
        size_t span_index;
        if (!owner->pending_valid || owner->pending_state >= program->state_count) {
            continue;
        }
        if (!published) {
            memcpy(before_words, runtime->words, sizeof(before_words));
        }
        state = &program->states[owner->pending_state];
        for (span_index = 0; span_index < state->span_count; ++span_index) {
            const NativeCourseDynamicWordSpan *span =
                &state->spans[span_index];
            memcpy(&runtime->words[span->first_word], span->words,
                   (size_t)span->word_count * sizeof(span->words[0]));
        }
        owner->applied_state = owner->pending_state;
        owner->applied_valid = true;
        owner->pending_valid = false;
        runtime->generation++;
        published = true;
    }
    if (published && resolved_geometry_differs(runtime, before_words)) {
        runtime->geometry_epoch++;
    }
    return published;
}

bool native_course_dynamic_setup(
    NativeCourseDynamicRuntime *runtime,
    const NativeCourseAsset *asset,
    const NativeCourseDynamicSidecar *sidecar,
    NativeCourseDynamicInput setup_input)
{
    size_t i;
    if (runtime == NULL ||
        (sidecar != NULL && !native_course_dynamic_validate_sidecar(sidecar))) {
        return false;
    }
    if (sidecar != NULL &&
        (asset == NULL || asset->content_hash != sidecar->asset_content_hash ||
         asset->course_id != sidecar->course_id ||
         asset->version_major != sidecar->asset_version_major ||
         asset->version_minor != sidecar->asset_version_minor ||
         !sidecar_targets_asset(sidecar, asset))) {
        return false;
    }
    clear_owner_lifecycle(runtime);
    runtime->sidecar = sidecar;
    runtime->sidecar_identity = sidecar != NULL ? sidecar->identity : 0;
    runtime->input = setup_input;
    memcpy(runtime->previous_words, runtime->words, sizeof(runtime->words));
    runtime->previous_generation = runtime->generation;
    runtime->previous_geometry_epoch = runtime->geometry_epoch;
    if (sidecar == NULL) return true;
    runtime->owner_count = sidecar->program_count;
    for (i = 0; i < runtime->owner_count; ++i) {
        const NativeCourseDynamicProgram *program = &sidecar->programs[i];
        bool spawn = program->activation == NATIVE_COURSE_DYNAMIC_SETUP_OWNER;
        if (program->activation ==
            NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER) {
            runtime->owners[i].stream_resident =
                !setup_input.stream_position_valid ||
                in_stream_window(program, setup_input);
            spawn = runtime->owners[i].stream_resident;
        } else if (program->activation ==
                   NATIVE_COURSE_DYNAMIC_STREAMED_OWNER) {
            runtime->owners[i].stream_resident =
                in_stream_window(program, setup_input);
            spawn = runtime->owners[i].stream_resident;
        }
        if (spawn) {
            if (!activate_owner(runtime, i)) return false;
        }
    }
    /* Full stage setup drains setup-owner patches before spawn support. */
    drain_pending(runtime);
    /* Setup publication is not visible motion; begin with coherent snapshots. */
    memcpy(runtime->previous_words, runtime->words, sizeof(runtime->words));
    runtime->previous_generation = runtime->generation;
    runtime->previous_geometry_epoch = runtime->geometry_epoch;
    return true;
}

void native_course_dynamic_set_input(
    NativeCourseDynamicRuntime *runtime, NativeCourseDynamicInput input)
{
    if (runtime == NULL) return;
    runtime->input = input;
}

bool native_course_dynamic_stream_owner(
    NativeCourseDynamicRuntime *runtime, size_t owner_index, bool streamed_in)
{
    NativeCourseDynamicOwnerRuntime *owner;
    const NativeCourseDynamicProgram *program;
    if (runtime == NULL || runtime->sidecar == NULL ||
        owner_index >= runtime->owner_count) {
        return false;
    }
    program = &runtime->sidecar->programs[owner_index];
    if (program->activation != NATIVE_COURSE_DYNAMIC_STREAMED_OWNER &&
        program->activation != NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER) {
        return false;
    }
    owner = &runtime->owners[owner_index];
    owner->stream_request_valid = true;
    owner->stream_requested = streamed_in;
    return true;
}

static bool trigger_inside(const NativeCourseDynamicProgram *program,
                           NativeCourseDynamicInput input)
{
    int32_t max_x = (int32_t)program->trigger_x + program->trigger_width;
    int32_t max_y = (int32_t)program->trigger_y + program->trigger_height;
    for (size_t player = 0; player < 2; ++player) {
        if (input.player_position_valid[player] &&
            input.player_x[player] >= program->trigger_x &&
            input.player_x[player] < max_x &&
            input.player_y[player] >= program->trigger_y &&
            input.player_y[player] < max_y) {
            return true;
        }
    }
    return false;
}

static void update_owner(NativeCourseDynamicRuntime *runtime,
                         size_t owner_index)
{
    NativeCourseDynamicOwnerRuntime *owner = &runtime->owners[owner_index];
    const NativeCourseDynamicProgram *program =
        &runtime->sidecar->programs[owner_index];
    size_t zero_time_steps = 0;
    while (owner->active && owner->step_index < program->step_count &&
           zero_time_steps++ <= program->step_count) {
        const NativeCourseDynamicStep *step =
            &program->steps[owner->step_index];
        switch (step->op) {
        case NATIVE_COURSE_DYNAMIC_HOLD:
            if (!owner->step_started) {
                owner->step_started = true;
                owner->step_body_count = 0;
            }
            owner->step_body_count++;
            if (owner->step_body_count >= step->duration_bodies) {
                owner->step_index++;
                owner->step_started = false;
                owner->step_body_count = 0;
            }
            goto publish;

        case NATIVE_COURSE_DYNAMIC_TRIGGER_ONCE:
            owner->step_index++;
            owner->step_started = false;
            if (!trigger_inside(program, runtime->input)) {
                deactivate_owner(owner);
                goto publish;
            }
            /* The bytecode check itself does not consume an extra body. */
            break;

        case NATIVE_COURSE_DYNAMIC_ANIMATE:
            if (!owner->step_started) {
                owner->animation_direction =
                    step->last_state > step->first_state ? 1 : -1;
                owner->animation_next_state =
                    (step->flags & NATIVE_COURSE_DYNAMIC_REPEAT_START) != 0
                        ? step->first_state
                        : step->first_state + owner->animation_direction;
                owner->step_body_count = 0;
                owner->step_started = true;
            }
            owner->step_body_count++;
            if (owner->step_body_count < step->rate_bodies) goto publish;
            owner->step_body_count = 0;
            if (!queue_state(runtime, owner_index,
                             (uint16_t)owner->animation_next_state)) {
                deactivate_owner(owner);
                goto publish;
            }
            if (owner->animation_next_state == step->last_state) {
                owner->step_index++;
                owner->step_started = false;
            } else {
                owner->animation_next_state += owner->animation_direction;
            }
            goto publish;

        case NATIVE_COURSE_DYNAMIC_JUMP:
            owner->step_index = step->target_step;
            owner->step_started = false;
            owner->step_body_count = 0;
            break;

        case NATIVE_COURSE_DYNAMIC_DELETE:
            deactivate_owner(owner);
            return;
        }
    }
    if (owner->active) deactivate_owner(owner);
    return;

publish:
    if (owner->active &&
        (program->flags & NATIVE_COURSE_DYNAMIC_PUBLISH_CURRENT) != 0) {
        queue_state(runtime, owner_index, owner->current_state);
    }
}

static bool in_stream_window(const NativeCourseDynamicProgram *program,
                             NativeCourseDynamicInput input)
{
    return input.stream_position_valid &&
           input.stream_position >= program->stream_min &&
           input.stream_position <= program->stream_max;
}

static void execute_object_body(NativeCourseDynamicRuntime *runtime)
{
    bool activated[NATIVE_COURSE_DYNAMIC_MAX_OWNERS] = {false};
    size_t i;

    /* Arcade ordinary-body order: drain prior patch, then stream/update. */
    drain_pending(runtime);

    /* Invalid stream input leaves the prior streamed state untouched. */
    for (i = 0; i < runtime->owner_count; ++i) {
        const NativeCourseDynamicProgram *program =
            &runtime->sidecar->programs[i];
        NativeCourseDynamicOwnerRuntime *owner = &runtime->owners[i];
        bool have_request = owner->stream_request_valid;
        bool requested = owner->stream_requested;
        if (program->activation != NATIVE_COURSE_DYNAMIC_STREAMED_OWNER &&
            program->activation !=
                NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER) {
            continue;
        }
        if (!have_request && runtime->input.stream_position_valid) {
            have_request = true;
            requested = in_stream_window(program, runtime->input);
        }
        owner->stream_request_valid = false;
        if (!have_request || requested == owner->stream_resident) continue;
        owner->stream_resident = requested;
        if (!requested) {
            if (owner->active) deactivate_owner(owner);
        } else {
            activated[i] = activate_owner(runtime, i);
        }
    }
    for (i = 0; i < runtime->owner_count; ++i) {
        if (runtime->owners[i].active && !activated[i]) {
            update_owner(runtime, i);
        }
    }
    runtime->body_count++;
}

bool native_course_dynamic_tick_120hz(NativeCourseDynamicRuntime *runtime)
{
    if (runtime == NULL || runtime->sidecar == NULL) return false;
    /* Previous means the immediately preceding 120 Hz simulation snapshot. */
    memcpy(runtime->previous_words, runtime->words, sizeof(runtime->words));
    runtime->previous_generation = runtime->generation;
    runtime->previous_geometry_epoch = runtime->geometry_epoch;
    runtime->tick_phase++;
    if (runtime->tick_phase < NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY) {
        return false;
    }
    runtime->tick_phase = 0;
    execute_object_body(runtime);
    return true;
}

static NativeCourseCornerOverlayResult overlay_lookup(
    const NativeCourseDynamicSidecar *sidecar, const uint16_t *words,
    uint32_t patch_id, uint32_t cell_index, uint8_t corner_index,
    int32_t *delta_q)
{
    size_t i;
    if (sidecar == NULL || words == NULL || delta_q == NULL) {
        return NATIVE_COURSE_CORNER_UNBOUND;
    }
    for (i = 0; i < sidecar->binding_count; ++i) {
        const NativeCourseDynamicCornerBinding *binding =
            &sidecar->bindings[i];
        if (binding->patch_id != patch_id || binding->cell_index != cell_index ||
            binding->corner_index != corner_index) {
            continue;
        }
        return resolve_binding(sidecar, binding, words, delta_q);
    }
    return NATIVE_COURSE_CORNER_UNBOUND;
}

static NativeCourseCornerOverlayResult current_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    const NativeCourseDynamicRuntime *runtime = context;
    return overlay_lookup(runtime != NULL ? runtime->sidecar : NULL,
                          runtime != NULL ? runtime->words : NULL,
                          patch_id, cell_index, corner_index, delta_q);
}

static NativeCourseCornerOverlayResult previous_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    const NativeCourseDynamicRuntime *runtime = context;
    return overlay_lookup(runtime != NULL ? runtime->sidecar : NULL,
                          runtime != NULL ? runtime->previous_words : NULL,
                          patch_id, cell_index, corner_index, delta_q);
}

static bool validate_current_overlay(
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseAsset *asset)
{
    const NativeCourseDynamicRuntime *runtime;
    const NativeCourseDynamicSidecar *sidecar;
    if (overlay == NULL || asset == NULL || overlay->context == NULL ||
        overlay->lookup != current_lookup) {
        return false;
    }
    runtime = overlay->context;
    sidecar = runtime->sidecar;
    return sidecar != NULL &&
           native_course_dynamic_validate_sidecar(sidecar) &&
           runtime->sidecar_identity == sidecar->identity &&
           overlay->identity == runtime->sidecar_identity &&
           overlay->generation == runtime->geometry_epoch &&
           asset->content_hash == sidecar->asset_content_hash &&
           asset->course_id == sidecar->course_id &&
           asset->version_major == sidecar->asset_version_major &&
           asset->version_minor == sidecar->asset_version_minor &&
           sidecar_targets_asset(sidecar, asset);
}

NativeCourseCornerOverlay native_course_dynamic_overlay_current(
    const NativeCourseDynamicRuntime *runtime)
{
    NativeCourseCornerOverlay overlay = {
        .context = runtime,
        .lookup = current_lookup,
        .identity = runtime != NULL ? runtime->sidecar_identity : 0,
        .generation = runtime != NULL ? runtime->geometry_epoch : 0,
        .validate_current = validate_current_overlay,
    };
    return overlay;
}

NativeCourseCornerOverlay native_course_dynamic_overlay_previous(
    const NativeCourseDynamicRuntime *runtime)
{
    NativeCourseCornerOverlay overlay = {
        .context = runtime,
        .lookup = previous_lookup,
        .identity = runtime != NULL ? runtime->sidecar_identity : 0,
        .generation = runtime != NULL ? runtime->previous_geometry_epoch : 0,
        .validate_current = NULL,
    };
    return overlay;
}

bool native_course_dynamic_snapshot_valid(
    const NativeCourseDynamicSnapshot *snapshot)
{
    return snapshot != NULL && snapshot->sidecar != NULL &&
           snapshot->sidecar_identity != 0 &&
           snapshot->sidecar_identity == snapshot->sidecar->identity &&
           native_course_dynamic_validate_sidecar(snapshot->sidecar);
}

bool native_course_dynamic_snapshot(
    const NativeCourseDynamicRuntime *runtime,
    NativeCourseDynamicSnapshot *snapshot)
{
    NativeCourseDynamicSnapshot next = {0};
    if (runtime == NULL || snapshot == NULL || runtime->sidecar == NULL ||
        runtime->sidecar_identity == 0 ||
        runtime->sidecar_identity != runtime->sidecar->identity ||
        runtime->owner_count != runtime->sidecar->program_count ||
        runtime->tick_phase >= NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY ||
        !native_course_dynamic_validate_sidecar(runtime->sidecar)) {
        return false;
    }
    next.sidecar = runtime->sidecar;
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

static NativeCourseCornerOverlayResult snapshot_current_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    const NativeCourseDynamicSnapshot *snapshot = context;
    return overlay_lookup(snapshot != NULL ? snapshot->sidecar : NULL,
                          snapshot != NULL ? snapshot->words : NULL,
                          patch_id, cell_index, corner_index, delta_q);
}

static NativeCourseCornerOverlayResult snapshot_previous_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    const NativeCourseDynamicSnapshot *snapshot = context;
    return overlay_lookup(snapshot != NULL ? snapshot->sidecar : NULL,
                          snapshot != NULL ? snapshot->previous_words : NULL,
                          patch_id, cell_index, corner_index, delta_q);
}

static bool validate_snapshot_current_overlay(
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseAsset *asset)
{
    const NativeCourseDynamicSnapshot *snapshot;
    if (overlay == NULL || asset == NULL || overlay->context == NULL ||
        overlay->lookup != snapshot_current_lookup) {
        return false;
    }
    snapshot = overlay->context;
    return native_course_dynamic_snapshot_valid(snapshot) &&
           overlay->identity == snapshot->sidecar_identity &&
           overlay->generation == snapshot->geometry_epoch &&
           native_course_dynamic_sidecar_targets_course(snapshot->sidecar,
                                                         asset);
}

NativeCourseCornerOverlay native_course_dynamic_snapshot_overlay_current(
    const NativeCourseDynamicSnapshot *snapshot)
{
    NativeCourseCornerOverlay overlay = {0};
    if (!native_course_dynamic_snapshot_valid(snapshot)) return overlay;
    overlay.context = snapshot;
    overlay.lookup = snapshot_current_lookup;
    overlay.identity = snapshot->sidecar_identity;
    overlay.generation = snapshot->geometry_epoch;
    overlay.validate_current = validate_snapshot_current_overlay;
    return overlay;
}

NativeCourseCornerOverlay native_course_dynamic_snapshot_overlay_previous(
    const NativeCourseDynamicSnapshot *snapshot)
{
    NativeCourseCornerOverlay overlay = {0};
    if (!native_course_dynamic_snapshot_valid(snapshot)) return overlay;
    overlay.context = snapshot;
    overlay.lookup = snapshot_previous_lookup;
    overlay.identity = snapshot->sidecar_identity;
    overlay.generation = snapshot->previous_geometry_epoch;
    return overlay;
}

static uint64_t hash_byte(uint64_t hash, uint8_t value)
{
    hash ^= value;
    return hash * UINT64_C(1099511628211);
}

static uint64_t hash_u16(uint64_t hash, uint16_t value)
{
    hash = hash_byte(hash, (uint8_t)value);
    return hash_byte(hash, (uint8_t)(value >> 8));
}

static uint64_t hash_u32(uint64_t hash, uint32_t value)
{
    hash = hash_u16(hash, (uint16_t)value);
    return hash_u16(hash, (uint16_t)(value >> 16));
}

static uint64_t hash_u64(uint64_t hash, uint64_t value)
{
    hash = hash_u32(hash, (uint32_t)value);
    return hash_u32(hash, (uint32_t)(value >> 32));
}

uint64_t native_course_dynamic_sidecar_hash(
    const NativeCourseDynamicSidecar *sidecar)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    if (sidecar == NULL) return 0;
    hash = hash_u64(hash, sidecar->asset_content_hash);
    hash = hash_u32(hash, sidecar->course_id);
    hash = hash_u16(hash, sidecar->asset_version_major);
    hash = hash_u16(hash, sidecar->asset_version_minor);
    hash = hash_u64(hash, sidecar->program_count);
    for (i = 0; i < sidecar->program_count; ++i) {
        const NativeCourseDynamicProgram *program = &sidecar->programs[i];
        size_t state_index;
        size_t step_index;
        hash = hash_u32(hash, program->id);
        hash = hash_u16(hash, program->activation);
        hash = hash_u16(hash, program->initial_state);
        hash = hash_u16(hash, program->flags);
        hash = hash_u16(hash, (uint16_t)program->stream_min);
        hash = hash_u16(hash, (uint16_t)program->stream_max);
        hash = hash_u16(hash, (uint16_t)program->trigger_x);
        hash = hash_u16(hash, (uint16_t)program->trigger_y);
        hash = hash_u16(hash, program->trigger_width);
        hash = hash_u16(hash, program->trigger_height);
        hash = hash_u64(hash, program->state_count);
        for (state_index = 0; state_index < program->state_count;
             ++state_index) {
            const NativeCourseDynamicStatePatch *state =
                &program->states[state_index];
            size_t span_index;
            hash = hash_u64(hash, state->span_count);
            for (span_index = 0; span_index < state->span_count;
                 ++span_index) {
                const NativeCourseDynamicWordSpan *span =
                    &state->spans[span_index];
                hash = hash_u16(hash, span->first_word);
                hash = hash_u16(hash, span->word_count);
                for (size_t word = 0; word < span->word_count; ++word) {
                    hash = hash_u16(hash, span->words[word]);
                }
            }
        }
        hash = hash_u64(hash, program->step_count);
        for (step_index = 0; step_index < program->step_count; ++step_index) {
            const NativeCourseDynamicStep *step =
                &program->steps[step_index];
            hash = hash_byte(hash, step->op);
            hash = hash_byte(hash, step->flags);
            hash = hash_u16(hash, step->duration_bodies);
            hash = hash_u16(hash, (uint16_t)step->first_state);
            hash = hash_u16(hash, (uint16_t)step->last_state);
            hash = hash_u16(hash, step->rate_bodies);
            hash = hash_u16(hash, step->target_step);
        }
    }
    hash = hash_u64(hash, sidecar->binding_count);
    for (i = 0; i < sidecar->binding_count; ++i) {
        const NativeCourseDynamicCornerBinding *binding =
            &sidecar->bindings[i];
        hash = hash_u32(hash, binding->patch_id);
        hash = hash_u32(hash, binding->cell_index);
        hash = hash_u16(hash, binding->word_index);
        hash = hash_byte(hash, binding->corner_index);
        hash = hash_byte(hash, binding->decode_lane);
        hash = hash_u32(hash, binding->variant_offset);
        hash = hash_u16(hash, binding->variant_count);
    }
    hash = hash_u64(hash, sidecar->variant_count);
    for (i = 0; i < sidecar->variant_count; ++i) {
        hash = hash_u16(hash, sidecar->variants[i].raw_word);
        hash = hash_u32(hash, (uint32_t)sidecar->variants[i].delta_q);
    }
    return hash;
}

uint64_t native_course_dynamic_state_hash(
    const NativeCourseDynamicRuntime *runtime)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    if (runtime == NULL) return 0;
    hash = hash_u64(hash, runtime->sidecar_identity);
    hash = hash_u64(hash, runtime->generation);
    hash = hash_u64(hash, runtime->previous_generation);
    hash = hash_u64(hash, runtime->geometry_epoch);
    hash = hash_u64(hash, runtime->previous_geometry_epoch);
    hash = hash_u64(hash, runtime->body_count);
    hash = hash_byte(hash, runtime->tick_phase);
    hash = hash_u64(hash, runtime->owner_count);
    for (i = 0; i < NATIVE_COURSE_DYNAMIC_WORD_COUNT; ++i) {
        hash = hash_u16(hash, runtime->words[i]);
        hash = hash_u16(hash, runtime->previous_words[i]);
    }
    for (i = 0; i < runtime->owner_count; ++i) {
        const NativeCourseDynamicOwnerRuntime *owner = &runtime->owners[i];
        hash = hash_u16(hash, owner->step_index);
        hash = hash_u16(hash, owner->current_state);
        hash = hash_u16(hash, owner->pending_state);
        hash = hash_u16(hash, owner->applied_state);
        hash = hash_u32(hash, owner->step_body_count);
        hash = hash_u16(hash, (uint16_t)owner->animation_next_state);
        hash = hash_u16(hash, (uint16_t)owner->animation_direction);
        hash = hash_byte(hash, owner->active);
        hash = hash_byte(hash, owner->step_started);
        hash = hash_byte(hash, owner->pending_valid);
        hash = hash_byte(hash, owner->applied_valid);
        hash = hash_byte(hash, owner->stream_resident);
        hash = hash_byte(hash, owner->stream_request_valid);
        hash = hash_byte(hash, owner->stream_requested);
    }
    for (i = 0; i < 2; ++i) {
        hash = hash_u16(hash, (uint16_t)runtime->input.player_x[i]);
        hash = hash_u16(hash, (uint16_t)runtime->input.player_y[i]);
        hash = hash_byte(hash, runtime->input.player_position_valid[i]);
    }
    hash = hash_u16(hash, (uint16_t)runtime->input.stream_position);
    hash = hash_byte(hash, runtime->input.stream_position_valid);
    return hash;
}
