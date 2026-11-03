#include "native_arcade_event_router.h"

#include <limits.h>
#include <string.h>

enum {
    ROUTER_PHASE_BUSY = 0xff,
};

static const uint64_t ROUTER_INITIALIZATION_COOKIE =
    UINT64_C(0x4e41524556545231);

_Static_assert(NATIVE_ARCADE_EVENT_ROUTE_COUNT == 3,
               "route identity assumes exactly three destinations");
_Static_assert(NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY <= UINT16_MAX,
               "route counts no longer fit their fixed-width fields");

static uint64_t hash_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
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

static uint64_t hash_domain(uint64_t hash, const char *domain)
{
    while (*domain != '\0') {
        hash = hash_byte(hash, (uint8_t)*domain);
        ++domain;
    }
    return hash;
}

static bool route_event(const NativeArcadeRawEvent *event,
                        NativeArcadeEventRoute *route)
{
    if (event == NULL || route == NULL) return false;
    switch (event->type) {
    case NATIVE_ARCADE_RAW_EVENT_ACTOR:
        switch (event->value.actor.type) {
        case NATIVE_ARCADE_ACTOR_EVENT_SOUND:
            *route = NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO;
            return true;
        case NATIVE_ARCADE_ACTOR_EVENT_AWARD:
        case NATIVE_ARCADE_ACTOR_EVENT_MARBLE_RESPAWN:
            *route = NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY;
            return true;
        case NATIVE_ARCADE_ACTOR_EVENT_MARBLE_WOBBLE:
        case NATIVE_ARCADE_ACTOR_EVENT_MARBLE_SHATTER:
        case NATIVE_ARCADE_ACTOR_EVENT_STEELIE_SHATTER:
        case NATIVE_ARCADE_ACTOR_EVENT_SLINKY_SPAWN:
        case NATIVE_ARCADE_ACTOR_EVENT_SLINKY_DESPAWN:
        case NATIVE_ARCADE_ACTOR_EVENT_STEELIE_SPAWN:
        case NATIVE_ARCADE_ACTOR_EVENT_STEELIE_DESPAWN:
            *route = NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION;
            return true;
        default:
            return false;
        }
    case NATIVE_ARCADE_RAW_EVENT_DISPATCH:
        switch (event->value.dispatch.type) {
        case NATIVE_ARCADE_DISPATCH_EVENT_SOUND:
            *route = NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO;
            return true;
        case NATIVE_ARCADE_DISPATCH_EVENT_STEELIE_REMOVE:
        case NATIVE_ARCADE_DISPATCH_EVENT_PLAYER_KILLED:
        case NATIVE_ARCADE_DISPATCH_EVENT_AWARD:
            *route = NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY;
            return true;
        default:
            return false;
        }
    case NATIVE_ARCADE_RAW_EVENT_LANDING:
    case NATIVE_ARCADE_RAW_EVENT_REGION:
        *route = NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY;
        return true;
    default:
        return false;
    }
}

static bool copy_event_semantic(NativeArcadeRawEvent *target,
                                const NativeArcadeRawEvent *source)
{
    NativeArcadeRawEvent next = {0};
    if (target == NULL || source == NULL) return false;
    next.sequence = source->sequence;
    next.type = source->type;
    next.producer = source->producer;
    next.slot = source->slot;
    switch (source->type) {
    case NATIVE_ARCADE_RAW_EVENT_ACTOR:
        next.value.actor.type = source->value.actor.type;
        next.value.actor.subject = source->value.actor.subject;
        next.value.actor.value = source->value.actor.value;
        break;
    case NATIVE_ARCADE_RAW_EVENT_DISPATCH:
        next.value.dispatch.type = source->value.dispatch.type;
        next.value.dispatch.table = source->value.dispatch.table;
        next.value.dispatch.value = source->value.dispatch.value;
        break;
    case NATIVE_ARCADE_RAW_EVENT_LANDING:
        next.value.landing.severity = source->value.landing.severity;
        break;
    case NATIVE_ARCADE_RAW_EVENT_REGION:
        next.value.region.event = source->value.region.event;
        next.value.region.record_index = source->value.region.record_index;
        next.value.region.old_layer = source->value.region.old_layer;
        next.value.region.new_layer = source->value.region.new_layer;
        break;
    default:
        return false;
    }
    *target = next;
    return true;
}

static bool chronological_journal_valid(
    uint64_t journal_identity,
    uint64_t journal_last_sequence,
    uint16_t count,
    const NativeArcadeRawEvent *entries)
{
    NativeArcadeEventJournal journal = {0};
    size_t i;
    if (count > NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY ||
        (count != 0 && entries == NULL)) {
        return false;
    }
    journal.identity = journal_identity;
    journal.last_sequence = journal_last_sequence;
    journal.schema_major = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MAJOR;
    journal.schema_minor = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MINOR;
    journal.count = count;
    for (i = 0; i < count; ++i) {
        if (!copy_event_semantic(&journal.entries[i], &entries[i])) {
            return false;
        }
    }
    return native_arcade_event_journal_valid(&journal);
}

static uint64_t route_plan_identity_fields(
    uint64_t journal_identity,
    uint64_t journal_last_sequence,
    uint16_t schema_major,
    uint16_t schema_minor,
    uint16_t count,
    const uint16_t route_count[NATIVE_ARCADE_EVENT_ROUTE_COUNT],
    const uint8_t *routes)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    hash = hash_domain(hash, "native-arcade-event-route-plan-v1");
    hash = hash_u64(hash, journal_identity);
    hash = hash_u64(hash, journal_last_sequence);
    hash = hash_u16(hash, schema_major);
    hash = hash_u16(hash, schema_minor);
    hash = hash_u16(hash, count);
    for (i = 0; i < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++i) {
        hash = hash_u16(hash, route_count[i]);
    }
    for (i = 0; i < count; ++i) {
        hash = hash_byte(hash, routes[i]);
    }
    return hash;
}

uint64_t native_arcade_event_route_plan_identity(
    const NativeArcadeEventRoutePlan *plan)
{
    if (plan == NULL ||
        plan->count > NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY) {
        return 0;
    }
    return route_plan_identity_fields(
        plan->journal_identity, plan->journal_last_sequence,
        plan->schema_major, plan->schema_minor, plan->count, plan->route_count,
        plan->route);
}

bool native_arcade_event_route_plan_valid(
    const NativeArcadeEventRoutePlan *plan)
{
    uint16_t count[NATIVE_ARCADE_EVENT_ROUTE_COUNT] = {0};
    size_t i;
    if (plan == NULL ||
        plan->schema_major != NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR ||
        plan->schema_minor != NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR ||
        plan->count > NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY ||
        plan->reserved != 0 ||
        !chronological_journal_valid(plan->journal_identity,
                                     plan->journal_last_sequence,
                                     plan->count, plan->entries)) {
        return false;
    }
    for (i = 0; i < plan->count; ++i) {
        NativeArcadeEventRoute route;
        if (!route_event(&plan->entries[i], &route) ||
            plan->route[i] != (uint8_t)route ||
            count[route] == UINT16_MAX) {
            return false;
        }
        ++count[route];
    }
    for (i = 0; i < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++i) {
        if (count[i] != plan->route_count[i]) return false;
    }
    return native_arcade_event_route_plan_identity(plan) == plan->identity;
}

bool native_arcade_event_route_plan_build(
    const NativeArcadeEventJournal *journal,
    NativeArcadeEventRoutePlan *plan)
{
    NativeArcadeEventRoutePlan next = {0};
    size_t i;
    if (plan == NULL || !native_arcade_event_journal_valid(journal)) {
        return false;
    }
    next.journal_identity = journal->identity;
    next.journal_last_sequence = journal->last_sequence;
    next.schema_major = NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR;
    next.schema_minor = NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR;
    next.count = journal->count;
    for (i = 0; i < journal->count; ++i) {
        NativeArcadeEventRoute route;
        if (!route_event(&journal->entries[i], &route) ||
            !copy_event_semantic(&next.entries[i], &journal->entries[i])) {
            return false;
        }
        next.route[i] = (uint8_t)route;
        ++next.route_count[route];
    }
    next.identity = native_arcade_event_route_plan_identity(&next);
    if (!native_arcade_event_route_plan_valid(&next)) return false;
    *plan = next;
    return true;
}

uint64_t native_arcade_event_route_state_identity(
    const NativeArcadeEventRouteState *state)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    if (state == NULL ||
        state->count > NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY) {
        return 0;
    }
    hash = hash_domain(hash, "native-arcade-event-route-state-v1");
    hash = hash_u64(hash, state->generation);
    hash = hash_u64(hash, state->active_plan_identity);
    hash = hash_u64(hash, state->journal_identity);
    hash = hash_u64(hash, state->journal_last_sequence);
    hash = hash_u16(hash, state->schema_major);
    hash = hash_u16(hash, state->schema_minor);
    hash = hash_u16(hash, state->count);
    for (i = 0; i < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++i) {
        hash = hash_u16(hash, state->route_count[i]);
    }
    return hash_byte(hash, state->phase);
}

static bool grouped_journal_valid(const NativeArcadeEventRouteState *state)
{
    NativeArcadeEventJournal journal = {0};
    bool seen[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY] = {false};
    uint8_t routes[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY] = {0};
    uint64_t first_sequence;
    size_t offset = 0;
    size_t route;
    if (state->count == 0) {
        return chronological_journal_valid(
                   state->journal_identity, state->journal_last_sequence, 0,
                   NULL) &&
               state->active_plan_identity == route_plan_identity_fields(
                   state->journal_identity, state->journal_last_sequence,
                   NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR,
                   NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR, 0,
                   state->route_count, routes);
    }
    if (state->journal_last_sequence < state->count) return false;
    first_sequence = state->journal_last_sequence - state->count + 1;
    journal.identity = state->journal_identity;
    journal.last_sequence = state->journal_last_sequence;
    journal.schema_major = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MAJOR;
    journal.schema_minor = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MINOR;
    journal.count = state->count;
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        uint64_t previous_sequence = 0;
        size_t i;
        for (i = 0; i < state->route_count[route]; ++i) {
            const NativeArcadeRawEvent *event = &state->entries[offset + i];
            NativeArcadeEventRoute classified;
            uint64_t sequence_offset;
            if (!route_event(event, &classified) ||
                classified != (NativeArcadeEventRoute)route ||
                (i != 0 && event->sequence <= previous_sequence) ||
                event->sequence < first_sequence) {
                return false;
            }
            sequence_offset = event->sequence - first_sequence;
            if (sequence_offset >= state->count || seen[sequence_offset] ||
                !copy_event_semantic(&journal.entries[sequence_offset],
                                     event)) {
                return false;
            }
            seen[sequence_offset] = true;
            routes[sequence_offset] = (uint8_t)route;
            previous_sequence = event->sequence;
        }
        offset += state->route_count[route];
    }
    if (offset != state->count) return false;
    return native_arcade_event_journal_valid(&journal) &&
           state->active_plan_identity == route_plan_identity_fields(
               state->journal_identity, state->journal_last_sequence,
               NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR,
               NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR, state->count,
               state->route_count, routes);
}

bool native_arcade_event_route_state_valid(
    const NativeArcadeEventRouteState *state)
{
    size_t i;
    size_t total = 0;
    if (state == NULL ||
        state->schema_major != NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR ||
        state->schema_minor != NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR ||
        state->count > NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY) {
        return false;
    }
    for (i = 0; i < sizeof(state->reserved); ++i) {
        if (state->reserved[i] != 0) return false;
    }
    for (i = 0; i < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++i) {
        total += state->route_count[i];
    }
    if (total != state->count) return false;
    if (state->phase == NATIVE_ARCADE_EVENT_ROUTE_IDLE) {
        if (state->active_plan_identity != 0 || state->journal_identity != 0 ||
            state->journal_last_sequence != 0 || state->count != 0 ||
            total != 0) {
            return false;
        }
    } else if (state->phase == NATIVE_ARCADE_EVENT_ROUTE_RESERVED) {
        if (!grouped_journal_valid(state)) return false;
    } else {
        return false;
    }
    return native_arcade_event_route_state_identity(state) == state->identity;
}

static bool binding_empty(const NativeArcadeEventSinkBinding *binding)
{
    return binding->context == NULL && binding->reserve == NULL &&
           binding->cancel == NULL && binding->release == NULL;
}

static bool token_zero(const NativeArcadeEventSinkToken *token)
{
    return token->words[0] == 0 && token->words[1] == 0;
}

bool native_arcade_event_router_valid(const NativeArcadeEventRouter *router)
{
    size_t route;
    if (router == NULL ||
        router->initialization_cookie != ROUTER_INITIALIZATION_COOKIE ||
        !native_arcade_event_route_state_valid(&router->state)) {
        return false;
    }
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        bool empty = binding_empty(&router->lease.binding[route]);
        bool zero_token = token_zero(&router->lease.token[route]);
        if (router->state.phase == NATIVE_ARCADE_EVENT_ROUTE_IDLE ||
            router->state.route_count[route] == 0) {
            if (router->lease.held[route] || !empty || !zero_token) {
                return false;
            }
        } else if (!router->lease.held[route] ||
                   router->lease.binding[route].reserve == NULL ||
                   router->lease.binding[route].cancel == NULL ||
                   router->lease.binding[route].release == NULL) {
            return false;
        }
    }
    return true;
}

static void state_power_on(NativeArcadeEventRouteState *state,
                           uint64_t generation)
{
    NativeArcadeEventRouteState next = {0};
    next.generation = generation;
    next.schema_major = NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR;
    next.schema_minor = NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR;
    next.phase = NATIVE_ARCADE_EVENT_ROUTE_IDLE;
    next.identity = native_arcade_event_route_state_identity(&next);
    *state = next;
}

bool native_arcade_event_router_power_on(NativeArcadeEventRouter *router)
{
    NativeArcadeEventRouter next = {0};
    if (router == NULL || router->initialization_cookie != 0) return false;
    next.initialization_cookie = ROUTER_INITIALIZATION_COOKIE;
    state_power_on(&next.state, 0);
    *router = next;
    return true;
}

bool native_arcade_event_router_reset(NativeArcadeEventRouter *router)
{
    NativeArcadeEventRouter next = {0};
    if (router == NULL || !native_arcade_event_router_valid(router) ||
        router->state.phase != NATIVE_ARCADE_EVENT_ROUTE_IDLE) {
        return false;
    }
    next.initialization_cookie = ROUTER_INITIALIZATION_COOKIE;
    state_power_on(&next.state, router->state.generation);
    *router = next;
    return true;
}

static bool binding_complete(const NativeArcadeEventSinkBinding *binding)
{
    return binding != NULL && binding->reserve != NULL &&
           binding->cancel != NULL && binding->release != NULL;
}

static bool ticket_matches(const NativeArcadeEventRouter *router,
                           const NativeArcadeEventRouteTicket *ticket)
{
    return router != NULL && ticket != NULL &&
           native_arcade_event_router_valid(router) &&
           router->state.phase == NATIVE_ARCADE_EVENT_ROUTE_RESERVED &&
           ticket->generation == router->state.generation &&
           ticket->plan_identity == router->state.active_plan_identity &&
           ticket->state_identity == router->state.identity;
}

bool native_arcade_event_router_reserve(
    NativeArcadeEventRouter *router,
    const NativeArcadeEventRoutePlan *plan,
    const NativeArcadeEventSinkBinding
        bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT],
    NativeArcadeEventRouteTicket *ticket)
{
    NativeArcadeEventRouter before;
    NativeArcadeEventRouter next = {0};
    NativeArcadeEventRouteTicket next_ticket;
    size_t offset[NATIVE_ARCADE_EVENT_ROUTE_COUNT] = {0};
    size_t cursor[NATIVE_ARCADE_EVENT_ROUTE_COUNT] = {0};
    size_t route;
    size_t i;
    if (router == NULL || ticket == NULL ||
        !native_arcade_event_router_valid(router) ||
        router->state.phase != NATIVE_ARCADE_EVENT_ROUTE_IDLE ||
        router->state.generation == UINT64_MAX ||
        !native_arcade_event_route_plan_valid(plan)) {
        return false;
    }
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        if (plan->route_count[route] != 0 &&
            (bindings == NULL || !binding_complete(&bindings[route]))) {
            return false;
        }
        if (plan->route_count[route] != 0) {
            next.lease.binding[route] = bindings[route];
        }
    }

    next.initialization_cookie = ROUTER_INITIALIZATION_COOKIE;
    next.state.generation = router->state.generation + 1;
    next.state.active_plan_identity = plan->identity;
    next.state.journal_identity = plan->journal_identity;
    next.state.journal_last_sequence = plan->journal_last_sequence;
    next.state.schema_major = NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR;
    next.state.schema_minor = NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR;
    next.state.count = plan->count;
    next.state.phase = NATIVE_ARCADE_EVENT_ROUTE_RESERVED;
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        next.state.route_count[route] = plan->route_count[route];
        if (route != 0) {
            offset[route] = offset[route - 1] + plan->route_count[route - 1];
        }
    }
    for (i = 0; i < plan->count; ++i) {
        route = plan->route[i];
        if (!copy_event_semantic(
                &next.state.entries[offset[route] + cursor[route]],
                &plan->entries[i])) {
            return false;
        }
        ++cursor[route];
    }
    next.state.identity = native_arcade_event_route_state_identity(&next.state);
    if (!native_arcade_event_route_state_valid(&next.state)) return false;

    memcpy(&before, router, sizeof(before));
    router->state.phase = ROUTER_PHASE_BUSY;
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        if (next.state.route_count[route] == 0) continue;
        if (!next.lease.binding[route].reserve(
                next.lease.binding[route].context,
                (NativeArcadeEventRoute)route,
                next.state.generation, next.state.active_plan_identity,
                &next.state.entries[offset[route]],
                next.state.route_count[route],
                &next.lease.token[route])) {
            size_t cancel_route = route;
            while (cancel_route != 0) {
                --cancel_route;
                if (next.lease.held[cancel_route]) {
                    next.lease.binding[cancel_route].cancel(
                        next.lease.binding[cancel_route].context,
                        (NativeArcadeEventRoute)cancel_route,
                        &next.lease.token[cancel_route]);
                }
            }
            memcpy(router, &before, sizeof(*router));
            return false;
        }
        next.lease.held[route] = true;
    }
    if (!native_arcade_event_router_valid(&next)) {
        for (route = NATIVE_ARCADE_EVENT_ROUTE_COUNT; route != 0; --route) {
            size_t cancel_route = route - 1;
            if (next.lease.held[cancel_route]) {
                next.lease.binding[cancel_route].cancel(
                    next.lease.binding[cancel_route].context,
                    (NativeArcadeEventRoute)cancel_route,
                    &next.lease.token[cancel_route]);
            }
        }
        memcpy(router, &before, sizeof(*router));
        return false;
    }
    next_ticket.generation = next.state.generation;
    next_ticket.plan_identity = next.state.active_plan_identity;
    next_ticket.state_identity = next.state.identity;
    *router = next;
    *ticket = next_ticket;
    return true;
}

bool native_arcade_event_router_cancel(
    NativeArcadeEventRouter *router,
    const NativeArcadeEventRouteTicket *ticket)
{
    NativeArcadeEventRouter snapshot;
    NativeArcadeEventRouter next = {0};
    uint64_t generation;
    size_t route;
    if (!ticket_matches(router, ticket)) return false;
    memcpy(&snapshot, router, sizeof(snapshot));
    generation = snapshot.state.generation;
    router->state.phase = ROUTER_PHASE_BUSY;
    for (route = NATIVE_ARCADE_EVENT_ROUTE_COUNT; route != 0; --route) {
        size_t cancel_route = route - 1;
        if (snapshot.lease.held[cancel_route]) {
            snapshot.lease.binding[cancel_route].cancel(
                snapshot.lease.binding[cancel_route].context,
                (NativeArcadeEventRoute)cancel_route,
                &snapshot.lease.token[cancel_route]);
        }
    }
    next.initialization_cookie = ROUTER_INITIALIZATION_COOKIE;
    state_power_on(&next.state, generation);
    *router = next;
    return true;
}

bool native_arcade_event_router_release(
    NativeArcadeEventRouter *router,
    const NativeArcadeEventRouteTicket *ticket)
{
    NativeArcadeEventRouter snapshot;
    NativeArcadeEventRouter next = {0};
    uint64_t generation;
    size_t offset = 0;
    size_t route;
    if (!ticket_matches(router, ticket)) return false;
    memcpy(&snapshot, router, sizeof(snapshot));
    generation = snapshot.state.generation;
    router->state.phase = ROUTER_PHASE_BUSY;
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        if (snapshot.lease.held[route]) {
            snapshot.lease.binding[route].release(
                snapshot.lease.binding[route].context,
                (NativeArcadeEventRoute)route,
                &snapshot.lease.token[route],
                &snapshot.state.entries[offset],
                snapshot.state.route_count[route]);
        }
        offset += snapshot.state.route_count[route];
    }
    next.initialization_cookie = ROUTER_INITIALIZATION_COOKIE;
    state_power_on(&next.state, generation);
    *router = next;
    return true;
}
