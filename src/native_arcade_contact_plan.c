#include "native_arcade_contact_plan_private.h"

#include <limits.h>
#include <string.h>

enum {
    CONTACT_BINDING_MAGIC = 0x434F4E42u,
    CONTACT_CONTEXT_MAGIC = 0x434F4E43u,
    CONTACT_PLAN_MAGIC = 0x434F4E50u,
};

typedef struct NativeArcadeContactBindingPrivate {
    const NativeArcadeContactBinding *self;
    const NativeArcadeContactBinding *sealed_self;
    NativeArcadeActors *actors;
    NativeArcadeActors *sealed_actors;
    NativeArcadeBody *players;
    NativeArcadeBody *sealed_players;
    NativeArcadePlayerLifecycle *lifecycles;
    NativeArcadePlayerLifecycle *sealed_lifecycles;
    NativeArcadeEventJournal *journal;
    NativeArcadeEventJournal *sealed_journal;
    NativeArcadePlayerBodyResult *body_result;
    NativeArcadePlayerBodyResult *sealed_body_result;
    NativeArcadeContactPlan *plan;
    NativeArcadeContactPlan *sealed_plan;
    NativeArcadeContactResult *result;
    NativeArcadeContactResult *sealed_result;
    NativeArcadeContactCallbackContext *context;
    NativeArcadeContactCallbackContext *sealed_context;
    size_t player_count;
    size_t sealed_player_count;
    uint32_t magic;
    uint8_t mover_kind;
    uint8_t sealed_mover_kind;
    uint8_t mover_slot;
    uint8_t sealed_mover_slot;
    uint64_t semantic_seal;
    uint64_t sealed_semantic_seal;
} NativeArcadeContactBindingPrivate;

typedef struct NativeArcadeContactContextPrivate {
    const NativeArcadeContactCallbackContext *self;
    const NativeArcadeContactCallbackContext *sealed_self;
    const NativeArcadeContactBinding *binding;
    const NativeArcadeContactBinding *sealed_binding;
    NativeArcadeContactPlan *plan;
    NativeArcadeContactPlan *sealed_plan;
    NativeArcadeContactResult *result;
    NativeArcadeContactResult *sealed_result;
    uint32_t magic;
    uint64_t semantic_seal;
    uint64_t sealed_semantic_seal;
} NativeArcadeContactContextPrivate;

typedef struct NativeArcadeContactPlanPrivate {
    const NativeArcadeContactPlan *self;
    const NativeArcadeContactPlan *sealed_self;
    const NativeArcadeContactBinding *binding;
    const NativeArcadeContactBinding *sealed_binding;
    NativeArcadeActors source_actors;
    NativeArcadeBody source_players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePlayerLifecycle
        source_lifecycles[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeEventJournal source_journal;
    NativeArcadeActors work_actors;
    NativeArcadeBody work_players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePlayerLifecycle
        work_lifecycles[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeEventJournal work_journal;
    NativeArcadeContactResult prepared_result;
    size_t player_count;
    size_t sealed_player_count;
    uint32_t magic;
    uint8_t mover_kind;
    uint8_t sealed_mover_kind;
    uint8_t mover_slot;
    uint8_t sealed_mover_slot;
    uint8_t phase;
    uint8_t sealed_phase;
    uint64_t semantic_seal;
    uint64_t sealed_semantic_seal;
} NativeArcadeContactPlanPrivate;

_Static_assert(sizeof(NativeArcadeContactBindingPrivate) <=
                   NATIVE_ARCADE_CONTACT_BINDING_BYTES,
               "contact binding storage too small");
_Static_assert(_Alignof(NativeArcadeContactBindingPrivate) <=
                   _Alignof(NativeArcadeContactBinding),
               "contact binding alignment too small");
_Static_assert(sizeof(NativeArcadeContactContextPrivate) <=
                   NATIVE_ARCADE_CONTACT_CONTEXT_BYTES,
               "contact context storage too small");
_Static_assert(_Alignof(NativeArcadeContactContextPrivate) <=
                   _Alignof(NativeArcadeContactCallbackContext),
               "contact context alignment too small");
_Static_assert(sizeof(NativeArcadeContactPlanPrivate) <=
                   NATIVE_ARCADE_CONTACT_PLAN_BYTES,
               "contact plan storage too small");
_Static_assert(_Alignof(NativeArcadeContactPlanPrivate) <=
                   _Alignof(NativeArcadeContactPlan),
               "contact plan alignment too small");
_Static_assert((int)NATIVE_ARCADE_CONTACT_MAX_EVENTS <=
                   (int)NATIVE_ARCADE_ACTOR_EVENT_CAPACITY,
               "contact event bound exceeds actor batch");

static bool bytes_zero(const void *value, size_t size)
{
    const unsigned char *bytes = value;
    size_t i;
    for (i = 0; i < size; ++i) {
        if (bytes[i] != 0) return false;
    }
    return true;
}

static bool tail_zero(const unsigned char *bytes,
                      size_t used,
                      size_t capacity)
{
    return used <= capacity && bytes_zero(bytes + used, capacity - used);
}

static bool range_valid(const void *value, size_t size)
{
    uintptr_t start;
    if (value == NULL || size == 0) return false;
    start = (uintptr_t)value;
    return start <= UINTPTR_MAX - (size - 1);
}

static bool ranges_overlap(const void *left,
                           size_t left_size,
                           const void *right,
                           size_t right_size)
{
    uintptr_t left_start;
    uintptr_t right_start;
    uintptr_t left_end;
    uintptr_t right_end;
    if (!range_valid(left, left_size) || !range_valid(right, right_size)) {
        return true;
    }
    left_start = (uintptr_t)left;
    right_start = (uintptr_t)right;
    left_end = left_start + left_size - 1;
    right_end = right_start + right_size - 1;
    return left_start <= right_end && right_start <= left_end;
}

static bool slots_disjoint(
    NativeArcadeActors *actors,
    NativeArcadeBody *players,
    NativeArcadePlayerLifecycle *lifecycles,
    size_t player_count,
    NativeArcadeEventJournal *journal,
    NativeArcadePlayerBodyResult *body_result,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result,
    NativeArcadeContactCallbackContext *context,
    NativeArcadeContactBinding *binding)
{
    const void *slots[] = {
        actors, players, lifecycles, journal, body_result,
        plan, result, context, binding,
    };
    const size_t sizes[] = {
        sizeof(*actors), player_count * sizeof(*players),
        player_count * sizeof(*lifecycles), sizeof(*journal),
        sizeof(*body_result), sizeof(*plan), sizeof(*result),
        sizeof(*context), sizeof(*binding),
    };
    size_t left;
    size_t right;
    for (left = 0; left < sizeof(slots) / sizeof(slots[0]); ++left) {
        if (!range_valid(slots[left], sizes[left])) return false;
        for (right = left + 1;
             right < sizeof(slots) / sizeof(slots[0]); ++right) {
            if (ranges_overlap(slots[left], sizes[left],
                               slots[right], sizes[right])) {
                return false;
            }
        }
    }
    return true;
}

static uint64_t seal_bytes(uint64_t hash,
                           const void *value,
                           size_t size)
{
    const unsigned char *bytes = value;
    size_t index;
    for (index = 0; index < size; ++index) {
        hash = (hash ^ bytes[index]) * UINT64_C(1099511628211);
    }
    return hash;
}

static uint64_t binding_semantic_seal(
    const NativeArcadeContactBindingPrivate *private_value)
{
    NativeArcadeContactBindingPrivate copy = *private_value;
    copy.semantic_seal = 0;
    copy.sealed_semantic_seal = 0;
    return seal_bytes(UINT64_C(1469598103934665603),
                      &copy, sizeof(copy));
}

static void binding_seal(
    NativeArcadeContactBindingPrivate *private_value)
{
    private_value->semantic_seal = binding_semantic_seal(private_value);
    private_value->sealed_semantic_seal = private_value->semantic_seal;
}

static void binding_store(
    NativeArcadeContactBinding *binding,
    const NativeArcadeContactBindingPrivate *private_value)
{
    memset(binding, 0, sizeof(*binding));
    memcpy(binding->opaque, private_value, sizeof(*private_value));
}

static bool binding_load(
    const NativeArcadeContactBinding *binding,
    NativeArcadeContactBindingPrivate *private_value)
{
    if (binding == NULL || private_value == NULL ||
        !tail_zero(binding->opaque,
                   sizeof(*private_value), sizeof(binding->opaque))) {
        return false;
    }
    memcpy(private_value, binding->opaque, sizeof(*private_value));
    return private_value->magic == CONTACT_BINDING_MAGIC &&
           private_value->self == binding &&
           private_value->sealed_self == binding &&
           private_value->actors == private_value->sealed_actors &&
           private_value->players == private_value->sealed_players &&
           private_value->lifecycles == private_value->sealed_lifecycles &&
           private_value->journal == private_value->sealed_journal &&
           private_value->body_result == private_value->sealed_body_result &&
           private_value->plan == private_value->sealed_plan &&
           private_value->result == private_value->sealed_result &&
           private_value->context == private_value->sealed_context &&
           private_value->player_count ==
               private_value->sealed_player_count &&
           private_value->player_count >= 1 &&
           private_value->player_count <= NATIVE_ARCADE_PLAYER_SLOTS &&
           private_value->mover_kind ==
               private_value->sealed_mover_kind &&
           private_value->mover_kind <
               NATIVE_ARCADE_CONTACT_MOVER_KIND_COUNT &&
           private_value->mover_slot ==
               private_value->sealed_mover_slot &&
           private_value->semantic_seal ==
               private_value->sealed_semantic_seal &&
           private_value->semantic_seal ==
               binding_semantic_seal(private_value) &&
           slots_disjoint(
               private_value->actors, private_value->players,
               private_value->lifecycles, private_value->player_count,
               private_value->journal, private_value->body_result,
               private_value->plan, private_value->result,
               private_value->context,
               (NativeArcadeContactBinding *)binding);
}

static void context_store(
    NativeArcadeContactCallbackContext *context,
    const NativeArcadeContactContextPrivate *private_value)
{
    memset(context, 0, sizeof(*context));
    memcpy(context->opaque, private_value, sizeof(*private_value));
}

static uint64_t context_semantic_seal(
    const NativeArcadeContactContextPrivate *private_value)
{
    NativeArcadeContactContextPrivate copy = *private_value;
    copy.semantic_seal = 0;
    copy.sealed_semantic_seal = 0;
    return seal_bytes(UINT64_C(1469598103934665603),
                      &copy, sizeof(copy));
}

static void context_seal(
    NativeArcadeContactContextPrivate *private_value)
{
    private_value->semantic_seal = context_semantic_seal(private_value);
    private_value->sealed_semantic_seal = private_value->semantic_seal;
}

static bool context_load(
    const NativeArcadeContactCallbackContext *context,
    NativeArcadeContactContextPrivate *private_value)
{
    if (context == NULL || private_value == NULL ||
        !tail_zero(context->opaque,
                   sizeof(*private_value), sizeof(context->opaque))) {
        return false;
    }
    memcpy(private_value, context->opaque, sizeof(*private_value));
    return private_value->magic == CONTACT_CONTEXT_MAGIC &&
           private_value->self == context &&
           private_value->sealed_self == context &&
           private_value->binding == private_value->sealed_binding &&
           private_value->plan == private_value->sealed_plan &&
           private_value->result == private_value->sealed_result &&
           private_value->semantic_seal ==
               private_value->sealed_semantic_seal &&
           private_value->semantic_seal ==
               context_semantic_seal(private_value);
}

static void plan_store(NativeArcadeContactPlan *plan,
                       const NativeArcadeContactPlanPrivate *private_value)
{
    memset(plan, 0, sizeof(*plan));
    memcpy(plan->opaque, private_value, sizeof(*private_value));
}

static uint64_t plan_semantic_seal(
    const NativeArcadeContactPlanPrivate *private_value)
{
    NativeArcadeContactPlanPrivate copy = *private_value;
    copy.semantic_seal = 0;
    copy.sealed_semantic_seal = 0;
    return seal_bytes(UINT64_C(1469598103934665603),
                      &copy, sizeof(copy));
}

static void plan_seal(NativeArcadeContactPlanPrivate *private_value)
{
    private_value->semantic_seal = plan_semantic_seal(private_value);
    private_value->sealed_semantic_seal = private_value->semantic_seal;
}

static bool plan_load(const NativeArcadeContactPlan *plan,
                      NativeArcadeContactPlanPrivate *private_value)
{
    if (plan == NULL || private_value == NULL ||
        !tail_zero(plan->opaque,
                   sizeof(*private_value), sizeof(plan->opaque))) {
        return false;
    }
    memcpy(private_value, plan->opaque, sizeof(*private_value));
    return private_value->magic == CONTACT_PLAN_MAGIC &&
           private_value->self == plan &&
           private_value->sealed_self == plan &&
           private_value->binding == private_value->sealed_binding &&
           private_value->player_count ==
               private_value->sealed_player_count &&
           private_value->player_count >= 1 &&
           private_value->player_count <= NATIVE_ARCADE_PLAYER_SLOTS &&
           private_value->mover_kind ==
               private_value->sealed_mover_kind &&
           private_value->mover_kind <
               NATIVE_ARCADE_CONTACT_MOVER_KIND_COUNT &&
           private_value->mover_slot ==
               private_value->sealed_mover_slot &&
           private_value->phase == private_value->sealed_phase &&
           private_value->semantic_seal ==
               private_value->sealed_semantic_seal &&
           private_value->semantic_seal ==
               plan_semantic_seal(private_value) &&
           (private_value->phase ==
                NATIVE_ARCADE_CONTACT_RESULT_PREPARED ||
            private_value->phase ==
                NATIVE_ARCADE_CONTACT_RESULT_FINALIZED);
}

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

static bool lifecycle_array_valid(
    const NativeArcadeBody *players,
    const NativeArcadePlayerLifecycle *lifecycles,
    size_t player_count)
{
    size_t player;
    for (player = 0; player < player_count; ++player) {
        if (!bool_representation_valid(
                &lifecycles[player].recovery_active)) {
            return false;
        }
        if (players[player].state != NATIVE_ARCADE_MARBLE_SWALLOWED &&
            !native_arcade_player_lifecycle_valid(
                &players[player], &lifecycles[player])) {
            return false;
        }
    }
    return true;
}

static bool source_state_valid(
    const NativeArcadeContactBindingPrivate *binding)
{
    size_t player;
    if (!native_arcade_actors_valid(binding->actors) ||
        !native_arcade_event_journal_valid(binding->journal) ||
        !lifecycle_array_valid(binding->players, binding->lifecycles,
                               binding->player_count) ||
        !native_arcade_swallow_coherence_valid(
            binding->actors, binding->players, binding->lifecycles,
            binding->player_count)) {
        return false;
    }
    for (player = 0; player < binding->player_count; ++player) {
        if (binding->players[player].index != player) return false;
    }
    if (binding->mover_kind == NATIVE_ARCADE_CONTACT_MOVER_PLAYER) {
        const NativeArcadeBody *mover;
        if (binding->mover_slot >= binding->player_count) return false;
        mover = &binding->players[binding->mover_slot];
        return mover->active == NATIVE_ARCADE_BODY_LIVE &&
               mover->state != NATIVE_ARCADE_MARBLE_SHATTERING &&
               mover->state != NATIVE_ARCADE_MARBLE_RESPAWNING &&
               mover->state != NATIVE_ARCADE_MARBLE_SWALLOWED &&
               mover->state != NATIVE_ARCADE_MARBLE_STATE_0B;
    }
    if (binding->mover_slot >= NATIVE_ARCADE_STEELIE_SLOTS ||
        binding->actors->race != NATIVE_ARCADE_RACE_BEGINNER) {
        return false;
    }
    return binding->actors->steelies[binding->mover_slot].body.active ==
               NATIVE_ARCADE_BODY_LIVE &&
           binding->actors->steelies[binding->mover_slot].body.state !=
               NATIVE_ARCADE_STEELIE_SHATTER;
}

static void import_barrier_body(NativeArcadeBody *target,
                                const NativeArcadeBarrierBody *source)
{
    target->x = source->x;
    target->y = source->y;
    target->z = source->z;
    target->velocity_x = source->velocity_x;
    target->velocity_y = source->velocity_y;
    target->velocity_z = source->velocity_z;
    target->previous_x = source->body_start_x;
    target->previous_y = source->body_start_y;
    target->previous_z = source->body_start_z;
}

static NativeArcadeBarrierBody export_barrier_body(
    const NativeArcadeBody *source)
{
    NativeArcadeBarrierBody result;
    result.x = source->x;
    result.y = source->y;
    result.z = source->z;
    result.velocity_x = source->velocity_x;
    result.velocity_y = source->velocity_y;
    result.velocity_z = source->velocity_z;
    result.body_start_x = source->previous_x;
    result.body_start_y = source->previous_y;
    result.body_start_z = source->previous_z;
    return result;
}

static NativeArcadeBody *work_mover(
    const NativeArcadeContactBindingPrivate *binding,
    NativeArcadeContactPlanPrivate *plan)
{
    if (binding->mover_kind == NATIVE_ARCADE_CONTACT_MOVER_PLAYER) {
        return &plan->work_players[binding->mover_slot];
    }
    return &plan->work_actors.steelies[binding->mover_slot].body;
}

static void synchronize_shatter_lifecycles(
    NativeArcadeContactPlanPrivate *plan)
{
    size_t player;
    for (player = 0; player < plan->player_count; ++player) {
        if (plan->source_players[player].state !=
                NATIVE_ARCADE_MARBLE_SHATTERING &&
            plan->work_players[player].state ==
                NATIVE_ARCADE_MARBLE_SHATTERING) {
            NativeArcadePlayerLifecycle *lifecycle =
                &plan->work_lifecycles[player];
            lifecycle->animation =
                NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER;
            lifecycle->animation_cursor = 0;
            lifecycle->animation_tick = 0;
            lifecycle->animation_rate = 2;
            lifecycle->recovery_active = false;
        }
    }
}

static uint16_t high_word(int32_t value)
{
    return (uint16_t)((uint32_t)value >> 16);
}

static bool barrier_high_words_changed(
    const NativeArcadeBarrierBody *before,
    const NativeArcadeBarrierBody *after)
{
    return high_word(before->x) != high_word(after->x) ||
           high_word(before->y) != high_word(after->y) ||
           high_word(before->z) != high_word(after->z);
}

static bool prepare_build(
    const NativeArcadeContactBinding *binding_value,
    const NativeArcadeBarrierBody *post_physical_mover,
    NativeArcadeContactPlanPrivate *next_plan,
    NativeArcadeContactResult *next_result)
{
    NativeArcadeContactBindingPrivate binding;
    NativeArcadeBody *mover;
    NativeArcadeActorEvents events;
    NativeArcadeRawProducer producer;
    bool hit;

    if (!binding_load(binding_value, &binding) ||
        post_physical_mover == NULL || next_plan == NULL ||
        next_result == NULL || !bytes_zero(binding.plan,
                                            sizeof(*binding.plan)) ||
        !bytes_zero(binding.result, sizeof(*binding.result)) ||
        !source_state_valid(&binding)) {
        return false;
    }

    memset(next_plan, 0, sizeof(*next_plan));
    next_plan->self = binding.plan;
    next_plan->sealed_self = binding.plan;
    next_plan->binding = binding_value;
    next_plan->sealed_binding = binding_value;
    next_plan->source_actors = *binding.actors;
    memcpy(next_plan->source_players, binding.players,
           binding.player_count * sizeof(*binding.players));
    memcpy(next_plan->source_lifecycles, binding.lifecycles,
           binding.player_count * sizeof(*binding.lifecycles));
    next_plan->source_journal = *binding.journal;
    next_plan->work_actors = next_plan->source_actors;
    memcpy(next_plan->work_players, next_plan->source_players,
           binding.player_count * sizeof(*binding.players));
    memcpy(next_plan->work_lifecycles, next_plan->source_lifecycles,
           binding.player_count * sizeof(*binding.lifecycles));
    next_plan->work_journal = next_plan->source_journal;
    next_plan->player_count = binding.player_count;
    next_plan->sealed_player_count = binding.player_count;
    next_plan->magic = CONTACT_PLAN_MAGIC;
    next_plan->mover_kind = binding.mover_kind;
    next_plan->sealed_mover_kind = binding.mover_kind;
    next_plan->mover_slot = binding.mover_slot;
    next_plan->sealed_mover_slot = binding.mover_slot;
    next_plan->phase = NATIVE_ARCADE_CONTACT_RESULT_PREPARED;
    next_plan->sealed_phase = NATIVE_ARCADE_CONTACT_RESULT_PREPARED;

    mover = work_mover(&binding, next_plan);
    import_barrier_body(mover, post_physical_mover);
    memset(&events, 0, sizeof(events));
    hit = native_arcade_marble_contact(
        &next_plan->work_actors, mover, next_plan->work_players,
        next_plan->player_count, &events);
    if (events.overflowed ||
        events.count > NATIVE_ARCADE_CONTACT_MAX_EVENTS) {
        return false;
    }
    synchronize_shatter_lifecycles(next_plan);
    if (!native_arcade_actors_valid(&next_plan->work_actors) ||
        !lifecycle_array_valid(next_plan->work_players,
                               next_plan->work_lifecycles,
                               next_plan->player_count) ||
        !native_arcade_swallow_coherence_valid(
            &next_plan->work_actors, next_plan->work_players,
            next_plan->work_lifecycles, next_plan->player_count)) {
        return false;
    }
    producer = binding.mover_kind == NATIVE_ARCADE_CONTACT_MOVER_PLAYER
                   ? NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT
                   : NATIVE_ARCADE_RAW_STEELIE_MARBLE_CONTACT;
    if (!native_arcade_event_journal_append_actor(
            &next_plan->work_journal, producer,
            binding.mover_slot, &events)) {
        return false;
    }

    memset(next_result, 0, sizeof(*next_result));
    next_result->staged_mover = export_barrier_body(mover);
    next_result->events = events;
    next_result->mover_kind = binding.mover_kind;
    next_result->mover_slot = binding.mover_slot;
    next_result->hit = hit ? 1u : 0u;
    next_result->resample_required =
        barrier_high_words_changed(post_physical_mover,
                                   &next_result->staged_mover)
            ? 1u
            : 0u;
    next_result->phase = NATIVE_ARCADE_CONTACT_RESULT_PREPARED;
    next_plan->prepared_result = *next_result;
    plan_seal(next_plan);
    return true;
}

void native_arcade_contact_storage_init(
    NativeArcadeContactBinding *binding,
    NativeArcadeContactCallbackContext *context,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result)
{
    if (binding != NULL) memset(binding, 0, sizeof(*binding));
    if (context != NULL) memset(context, 0, sizeof(*context));
    if (plan != NULL) memset(plan, 0, sizeof(*plan));
    if (result != NULL) memset(result, 0, sizeof(*result));
}

NativeArcadeContactBindingStatus native_arcade_contact_binding_init(
    NativeArcadeActors *actors,
    NativeArcadeBody *players,
    NativeArcadePlayerLifecycle *lifecycles,
    size_t player_count,
    NativeArcadeEventJournal *journal,
    NativeArcadeContactMoverKind mover_kind,
    uint8_t mover_slot,
    NativeArcadePlayerBodyResult *body_result,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result,
    NativeArcadeContactCallbackContext *context,
    NativeArcadeContactBinding *binding)
{
    NativeArcadeContactBindingPrivate next_binding;
    NativeArcadeContactContextPrivate next_context;
    if (actors == NULL || players == NULL || lifecycles == NULL ||
        journal == NULL || body_result == NULL || plan == NULL ||
        result == NULL || context == NULL || binding == NULL ||
        player_count < 1 || player_count > NATIVE_ARCADE_PLAYER_SLOTS ||
        mover_kind >= NATIVE_ARCADE_CONTACT_MOVER_KIND_COUNT ||
        (mover_kind == NATIVE_ARCADE_CONTACT_MOVER_PLAYER &&
         mover_slot >= player_count) ||
        (mover_kind == NATIVE_ARCADE_CONTACT_MOVER_STEELIE &&
         mover_slot >= NATIVE_ARCADE_STEELIE_SLOTS)) {
        return NATIVE_ARCADE_CONTACT_BINDING_INVALID_ARGUMENT;
    }
    if (!slots_disjoint(actors, players, lifecycles, player_count,
                        journal, body_result, plan, result, context,
                        binding)) {
        return NATIVE_ARCADE_CONTACT_BINDING_STORAGE_OVERLAP;
    }
    if (!bytes_zero(binding, sizeof(*binding)) ||
        !bytes_zero(context, sizeof(*context)) ||
        !bytes_zero(plan, sizeof(*plan)) ||
        !bytes_zero(result, sizeof(*result))) {
        return NATIVE_ARCADE_CONTACT_BINDING_STORAGE_NOT_EMPTY;
    }

    memset(&next_binding, 0, sizeof(next_binding));
    next_binding.self = binding;
    next_binding.sealed_self = binding;
    next_binding.actors = actors;
    next_binding.sealed_actors = actors;
    next_binding.players = players;
    next_binding.sealed_players = players;
    next_binding.lifecycles = lifecycles;
    next_binding.sealed_lifecycles = lifecycles;
    next_binding.journal = journal;
    next_binding.sealed_journal = journal;
    next_binding.body_result = body_result;
    next_binding.sealed_body_result = body_result;
    next_binding.plan = plan;
    next_binding.sealed_plan = plan;
    next_binding.result = result;
    next_binding.sealed_result = result;
    next_binding.context = context;
    next_binding.sealed_context = context;
    next_binding.player_count = player_count;
    next_binding.sealed_player_count = player_count;
    next_binding.magic = CONTACT_BINDING_MAGIC;
    next_binding.mover_kind = (uint8_t)mover_kind;
    next_binding.sealed_mover_kind = (uint8_t)mover_kind;
    next_binding.mover_slot = mover_slot;
    next_binding.sealed_mover_slot = mover_slot;

    if (!source_state_valid(&next_binding)) {
        return NATIVE_ARCADE_CONTACT_BINDING_INVALID_STATE;
    }

    memset(&next_context, 0, sizeof(next_context));
    next_context.self = context;
    next_context.sealed_self = context;
    next_context.binding = binding;
    next_context.sealed_binding = binding;
    next_context.plan = plan;
    next_context.sealed_plan = plan;
    next_context.result = result;
    next_context.sealed_result = result;
    next_context.magic = CONTACT_CONTEXT_MAGIC;

    binding_seal(&next_binding);
    context_seal(&next_context);
    context_store(context, &next_context);
    binding_store(binding, &next_binding);
    return NATIVE_ARCADE_CONTACT_BINDING_OK;
}

bool native_arcade_contact_plan_prepare_whitebox(
    const NativeArcadeContactBinding *binding,
    const NativeArcadeBarrierBody *post_physical_mover,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result)
{
    NativeArcadeContactBindingPrivate binding_private;
    NativeArcadeContactPlanPrivate next_plan;
    NativeArcadeContactResult next_result;
    if (!binding_load(binding, &binding_private) ||
        plan != binding_private.plan || result != binding_private.result ||
        !prepare_build(binding, post_physical_mover,
                       &next_plan, &next_result)) {
        return false;
    }
    plan_store(plan, &next_plan);
    *result = next_result;
    return true;
}

bool native_arcade_contact_plan_callback(
    void *context_value,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    NativeArcadeContactContextPrivate context;
    NativeArcadeContactBindingPrivate binding;
    NativeArcadeContactPlanPrivate next_plan;
    NativeArcadeContactResult next_result;
    NativeArcadePlayerBodyExternalScratch next_scratch;
    if (!context_load(context_value, &context) ||
        !binding_load(context.binding, &binding) ||
        context.plan != binding.plan || context.result != binding.result ||
        context_value != binding.context || sampler == NULL ||
        scratch == NULL || scratch->stage_complete ||
        scratch->halt != NATIVE_ARCADE_PLAYER_EXTERNAL_CONTINUE) {
        return false;
    }
    next_scratch = *scratch;
    if (!native_arcade_player_body_physical_continuation(
            NULL, sampler, &next_scratch)) {
        return false;
    }
    next_scratch.stage_complete = false;
    if (!prepare_build(context.binding, &next_scratch.body,
                       &next_plan, &next_result)) {
        return false;
    }
    next_scratch.body = next_result.staged_mover;
    if (next_result.resample_required != 0) {
        if (!native_arcade_player_body_external_resample(
                sampler, &next_scratch)) {
            return false;
        }
        next_result.post_contact_resamples = 1;
    }
    next_scratch.stage_complete = true;
    next_plan.prepared_result = next_result;
    plan_seal(&next_plan);
    plan_store(binding.plan, &next_plan);
    *binding.result = next_result;
    *scratch = next_scratch;
    return true;
}

static bool body_result_flags_valid(
    const NativeArcadePlayerBodyResult *result)
{
    return bool_representation_valid(&result->confinement_applied) &&
           bool_representation_valid(
               &result->retained_terrain_provenance);
}

static bool source_snapshots_fresh(
    const NativeArcadeContactBindingPrivate *binding,
    const NativeArcadeContactPlanPrivate *plan)
{
    return memcmp(binding->actors, &plan->source_actors,
                  sizeof(*binding->actors)) == 0 &&
           memcmp(binding->players, plan->source_players,
                  binding->player_count * sizeof(*binding->players)) == 0 &&
           memcmp(binding->lifecycles, plan->source_lifecycles,
                  binding->player_count * sizeof(*binding->lifecycles)) == 0 &&
           memcmp(binding->journal, &plan->source_journal,
                  sizeof(*binding->journal)) == 0;
}

bool native_arcade_contact_plan_finalize(
    const NativeArcadeContactBinding *binding_value,
    NativeArcadeContactPlan *plan_value,
    NativeArcadeContactResult *result_value,
    NativeArcadePlayerBodyStatus body_status)
{
    NativeArcadeContactBindingPrivate binding;
    NativeArcadeContactPlanPrivate plan;
    NativeArcadeContactResult final_result;
    NativeArcadeBody *mover;
    const NativeArcadeBarrierBody *final_mover;
    if (body_status != NATIVE_ARCADE_PLAYER_BODY_OK ||
        !binding_load(binding_value, &binding) ||
        plan_value != binding.plan || result_value != binding.result ||
        !plan_load(plan_value, &plan) ||
        plan.binding != binding_value ||
        plan.phase != NATIVE_ARCADE_CONTACT_RESULT_PREPARED ||
        memcmp(result_value, &plan.prepared_result,
               sizeof(*result_value)) != 0 ||
        result_value->phase != NATIVE_ARCADE_CONTACT_RESULT_PREPARED ||
        !source_snapshots_fresh(&binding, &plan) ||
        !body_result_flags_valid(binding.body_result)) {
        return false;
    }
    final_mover = &binding.body_result->state.body;
    if (final_mover->body_start_x !=
            plan.prepared_result.staged_mover.body_start_x ||
        final_mover->body_start_y !=
            plan.prepared_result.staged_mover.body_start_y ||
        final_mover->body_start_z !=
            plan.prepared_result.staged_mover.body_start_z) {
        return false;
    }
    mover = work_mover(&binding, &plan);
    import_barrier_body(mover, final_mover);
    if (!native_arcade_actors_valid(&plan.work_actors) ||
        !native_arcade_event_journal_valid(&plan.work_journal) ||
        !lifecycle_array_valid(plan.work_players, plan.work_lifecycles,
                               plan.player_count) ||
        !native_arcade_swallow_coherence_valid(
            &plan.work_actors, plan.work_players, plan.work_lifecycles,
            plan.player_count)) {
        return false;
    }

    plan.phase = NATIVE_ARCADE_CONTACT_RESULT_FINALIZED;
    plan.sealed_phase = NATIVE_ARCADE_CONTACT_RESULT_FINALIZED;
    final_result = plan.prepared_result;
    final_result.staged_mover = *final_mover;
    final_result.phase = NATIVE_ARCADE_CONTACT_RESULT_FINALIZED;
    plan.prepared_result = final_result;
    plan_seal(&plan);

    *binding.actors = plan.work_actors;
    memcpy(binding.players, plan.work_players,
           binding.player_count * sizeof(*binding.players));
    memcpy(binding.lifecycles, plan.work_lifecycles,
           binding.player_count * sizeof(*binding.lifecycles));
    *binding.journal = plan.work_journal;
    plan_store(binding.plan, &plan);
    *binding.result = final_result;
    return true;
}
