#ifndef MARBLE_NATIVE_ARCADE_EVENT_ROUTER_H
#define MARBLE_NATIVE_ARCADE_EVENT_ROUTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native_arcade_event_journal.h"

/*
 * Dormant two-phase router for one validated raw-event journal.
 *
 * This module classifies raw values but does not interpret them.  In
 * particular, an audio-route value is still the exact arcade sound-command
 * byte.  NativeGame, the renderer and the audio engine do not consume this
 * module.
 *
 * RoutePlan, RouteState and RouteTicket are pointer-free semantic values.
 * Sink callbacks, contexts and opaque sink tokens live only in the operational
 * NativeArcadeEventRouter wrapper and never participate in semantic identity.
 */
enum {
    NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MAJOR = 1,
    NATIVE_ARCADE_EVENT_ROUTE_SCHEMA_MINOR = 0,
};

typedef enum NativeArcadeEventRoute {
    NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY = 0,
    NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO,
    NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION,
    NATIVE_ARCADE_EVENT_ROUTE_COUNT,
} NativeArcadeEventRoute;

typedef enum NativeArcadeEventRoutePhase {
    NATIVE_ARCADE_EVENT_ROUTE_IDLE = 0,
    NATIVE_ARCADE_EVENT_ROUTE_RESERVED,
} NativeArcadeEventRoutePhase;

typedef struct NativeArcadeEventRoutePlan {
    uint64_t identity;
    uint64_t journal_identity;
    uint64_t journal_last_sequence;
    uint16_t schema_major;
    uint16_t schema_minor;
    uint16_t count;
    uint16_t route_count[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    uint16_t reserved;
    /* Source chronology is retained exactly; route[i] classifies entries[i]. */
    uint8_t route[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY];
    NativeArcadeRawEvent entries[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY];
} NativeArcadeEventRoutePlan;

typedef struct NativeArcadeEventRouteState {
    uint64_t identity;
    uint64_t generation;
    uint64_t active_plan_identity;
    uint64_t journal_identity;
    uint64_t journal_last_sequence;
    uint16_t schema_major;
    uint16_t schema_minor;
    uint16_t count;
    uint16_t route_count[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    uint8_t phase;
    uint8_t reserved[5];
    /* Grouped by route; each route's subsequence remains chronological. */
    NativeArcadeRawEvent entries[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY];
} NativeArcadeEventRouteState;

typedef struct NativeArcadeEventRouteTicket {
    uint64_t generation;
    uint64_t plan_identity;
    uint64_t state_identity;
} NativeArcadeEventRouteTicket;

/* Opaque to the router.  A sink may use both words in any way it chooses. */
typedef struct NativeArcadeEventSinkToken {
    uint64_t words[2];
} NativeArcadeEventSinkToken;

/*
 * reserve must be atomic: false means it retained no resource; true returns a
 * token whose cancel and release operations cannot fail.  The entries pointer
 * is borrowed only for the duration of reserve.  A nonempty route requires all
 * three callbacks.  Empty routes require no binding and call no callback.
 */
typedef bool (*NativeArcadeEventSinkReserveFn)(
    void *context,
    NativeArcadeEventRoute route,
    uint64_t router_generation,
    uint64_t plan_identity,
    const NativeArcadeRawEvent *entries,
    size_t count,
    NativeArcadeEventSinkToken *token);
typedef void (*NativeArcadeEventSinkCancelFn)(
    void *context,
    NativeArcadeEventRoute route,
    const NativeArcadeEventSinkToken *token);
typedef void (*NativeArcadeEventSinkReleaseFn)(
    void *context,
    NativeArcadeEventRoute route,
    const NativeArcadeEventSinkToken *token,
    const NativeArcadeRawEvent *entries,
    size_t count);

typedef struct NativeArcadeEventSinkBinding {
    void *context;
    NativeArcadeEventSinkReserveFn reserve;
    NativeArcadeEventSinkCancelFn cancel;
    NativeArcadeEventSinkReleaseFn release;
} NativeArcadeEventSinkBinding;

typedef struct NativeArcadeEventRouteLease {
    NativeArcadeEventSinkBinding binding[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    NativeArcadeEventSinkToken token[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    bool held[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
} NativeArcadeEventRouteLease;

typedef struct NativeArcadeEventRouter {
    /* Operational initialization marker; excluded from semantic identity. */
    uint64_t initialization_cookie;
    NativeArcadeEventRouteState state;
    /* Operational only: excluded from native_arcade_event_route_state_identity. */
    NativeArcadeEventRouteLease lease;
} NativeArcadeEventRouter;

uint64_t native_arcade_event_route_plan_identity(
    const NativeArcadeEventRoutePlan *plan);
bool native_arcade_event_route_plan_valid(
    const NativeArcadeEventRoutePlan *plan);

/* Build a complete classified plan or leave plan byte-for-byte unchanged. */
bool native_arcade_event_route_plan_build(
    const NativeArcadeEventJournal *journal,
    NativeArcadeEventRoutePlan *plan);

uint64_t native_arcade_event_route_state_identity(
    const NativeArcadeEventRouteState *state);
bool native_arcade_event_route_state_valid(
    const NativeArcadeEventRouteState *state);
bool native_arcade_event_router_valid(const NativeArcadeEventRouter *router);

/*
 * First initialization requires zero-initialized storage.  It cannot be used
 * as a reset and therefore fails during a sink callback.  reset accepts only
 * an already-valid idle router and never rewinds its generation.
 */
bool native_arcade_event_router_power_on(NativeArcadeEventRouter *router);
bool native_arcade_event_router_reset(NativeArcadeEventRouter *router);

/*
 * Reserve every nonempty sink subsequence or none.  A later reservation
 * failure cancels earlier reservations in reverse order and restores every
 * router byte.  Generation exhaustion fails before any callback.
 */
bool native_arcade_event_router_reserve(
    NativeArcadeEventRouter *router,
    const NativeArcadeEventRoutePlan *plan,
    const NativeArcadeEventSinkBinding
        bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT],
    NativeArcadeEventRouteTicket *ticket);

/* Cancel is for a transaction discarded before gameplay publication. */
bool native_arcade_event_router_cancel(
    NativeArcadeEventRouter *router,
    const NativeArcadeEventRouteTicket *ticket);

/*
 * Release is called only after gameplay and the coherent presentation snapshot
 * have been published.  Once ticket validation succeeds, all invoked sink
 * callbacks are void/cannot-fail and each receives its complete chronological
 * subsequence.
 */
bool native_arcade_event_router_release(
    NativeArcadeEventRouter *router,
    const NativeArcadeEventRouteTicket *ticket);

#endif
