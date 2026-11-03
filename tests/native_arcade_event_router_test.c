#include "native_arcade_event_router.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int failures;
static int cancel_order[16];
static size_t cancel_order_count;

#define CHECK(condition, ...)                                                \
    do {                                                                     \
        if (!(condition)) {                                                  \
            fprintf(stderr, "FAIL: ");                                     \
            fprintf(stderr, __VA_ARGS__);                                    \
            fputc('\n', stderr);                                             \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

typedef struct ReentryProbe {
    NativeArcadeEventRouter *router;
    const NativeArcadeEventRoutePlan *plan;
    const NativeArcadeEventSinkBinding *bindings;
    const NativeArcadeEventRouteTicket *ticket;
    bool clobber_live_lease;
    unsigned attempts;
} ReentryProbe;

typedef struct MockSink {
    NativeArcadeEventRoute route;
    size_t capacity;
    bool fail_reserve;
    uint64_t token_seed;
    unsigned reserve_calls;
    unsigned cancel_calls;
    unsigned release_calls;
    size_t reserved_count;
    size_t released_count;
    NativeArcadeRawEvent reserved[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY];
    NativeArcadeRawEvent released[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY];
    NativeArcadeEventSinkToken token;
    ReentryProbe *reentry;
} MockSink;

static void attempt_reentry(ReentryProbe *probe)
{
    NativeArcadeEventRouter before;
    NativeArcadeEventRouteTicket scratch;
    NativeArcadeEventRouteTicket scratch_before;
    if (probe == NULL) return;
    memcpy(&before, probe->router, sizeof(before));
    memset(&scratch, 0xa5, sizeof(scratch));
    memcpy(&scratch_before, &scratch, sizeof(scratch_before));
    ++probe->attempts;
    CHECK(!native_arcade_event_router_power_on(probe->router),
          "callback cannot power-on/reset a live router");
    CHECK(!native_arcade_event_router_reset(probe->router),
          "callback cannot reset a busy router");
    CHECK(!native_arcade_event_router_reserve(
              probe->router, probe->plan, probe->bindings, &scratch) &&
              memcmp(&scratch, &scratch_before, sizeof(scratch)) == 0,
          "callback cannot start a nested reservation");
    CHECK(!native_arcade_event_router_cancel(probe->router, probe->ticket),
          "callback cannot cancel the outer reservation");
    CHECK(!native_arcade_event_router_release(probe->router, probe->ticket),
          "callback cannot release the outer reservation twice");
    CHECK(memcmp(probe->router, &before, sizeof(before)) == 0,
          "rejected callback operations leave the busy router byte-exact");
    if (probe->clobber_live_lease) {
        memset(&probe->router->lease, 0, sizeof(probe->router->lease));
    }
}

static bool mock_reserve(void *context,
                         NativeArcadeEventRoute route,
                         uint64_t router_generation,
                         uint64_t plan_identity,
                         const NativeArcadeRawEvent *entries,
                         size_t count,
                         NativeArcadeEventSinkToken *token)
{
    MockSink *sink = context;
    size_t i;
    ++sink->reserve_calls;
    attempt_reentry(sink->reentry);
    CHECK(route == sink->route, "reserve route %d expected %d", (int)route,
          (int)sink->route);
    CHECK(router_generation != 0, "reservation generation is nonzero");
    CHECK(plan_identity != 0, "reservation carries plan identity");
    if (sink->fail_reserve || count > sink->capacity) return false;
    sink->reserved_count = count;
    for (i = 0; i < count; ++i) sink->reserved[i] = entries[i];
    sink->token.words[0] = sink->token_seed + router_generation;
    sink->token.words[1] = plan_identity;
    *token = sink->token;
    return true;
}

static void mock_cancel(void *context,
                        NativeArcadeEventRoute route,
                        const NativeArcadeEventSinkToken *token)
{
    MockSink *sink = context;
    ++sink->cancel_calls;
    attempt_reentry(sink->reentry);
    CHECK(route == sink->route, "cancel route matches binding");
    CHECK(token->words[0] == sink->token.words[0] &&
              token->words[1] == sink->token.words[1],
          "cancel receives exact opaque sink token");
    if (cancel_order_count < sizeof(cancel_order) / sizeof(cancel_order[0])) {
        cancel_order[cancel_order_count++] = (int)route;
    }
}

static void mock_release(void *context,
                         NativeArcadeEventRoute route,
                         const NativeArcadeEventSinkToken *token,
                         const NativeArcadeRawEvent *entries,
                         size_t count)
{
    MockSink *sink = context;
    size_t i;
    ++sink->release_calls;
    attempt_reentry(sink->reentry);
    CHECK(route == sink->route, "release route matches binding");
    CHECK(token->words[0] == sink->token.words[0] &&
              token->words[1] == sink->token.words[1],
          "release receives exact opaque sink token");
    CHECK(count == sink->reserved_count,
          "release count %zu matches reserved %zu", count,
          sink->reserved_count);
    sink->released_count = count;
    for (i = 0; i < count; ++i) {
        sink->released[i] = entries[i];
        CHECK(entries[i].sequence == sink->reserved[i].sequence,
              "route %d release[%zu] sequence retained", (int)route, i);
        if (i != 0) {
            CHECK(entries[i - 1].sequence < entries[i].sequence,
                  "route %d release chronology %" PRIu64 " < %" PRIu64,
                  (int)route, entries[i - 1].sequence,
                  entries[i].sequence);
        }
    }
}

static void init_sinks(MockSink sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT])
{
    size_t route;
    memset(sinks, 0, sizeof(*sinks) * NATIVE_ARCADE_EVENT_ROUTE_COUNT);
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        sinks[route].route = (NativeArcadeEventRoute)route;
        sinks[route].capacity = NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY;
        sinks[route].token_seed = UINT64_C(0x1000) * (route + 1);
    }
}

static void bind_sinks(
    MockSink sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT],
    NativeArcadeEventSinkBinding
        bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT])
{
    size_t route;
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        bindings[route].context = &sinks[route];
        bindings[route].reserve = mock_reserve;
        bindings[route].cancel = mock_cancel;
        bindings[route].release = mock_release;
    }
}

static void power_on_router(NativeArcadeEventRouter *router)
{
    CHECK(native_arcade_event_router_power_on(router),
          "zero-initialized router storage powers on");
}

static NativeArcadeEventJournal all_routes_journal(void)
{
    NativeArcadeEventJournal journal;
    NativeArcadeActorEvents actors = {0};
    NativeArcadeDispatchResult dispatch = {0};
    ArcadeSupportBodyResult landing = {0};
    NativeArcadeRegionResult region = {
        NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED, 2, 1, 2,
    };
    size_t i;
    native_arcade_event_journal_power_on(&journal);
    actors.count = (size_t)NATIVE_ARCADE_ACTOR_EVENT_STEELIE_DESPAWN + 1;
    for (i = 0; i < actors.count; ++i) {
        actors.items[i].type = (uint8_t)i;
        actors.items[i].subject = (uint8_t)(i & 1u);
        actors.items[i].value = (uint8_t)(UINT8_C(0x30) + (uint8_t)i);
    }
    CHECK(native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &actors),
          "all actor variants append");
    dispatch.event_count = (size_t)NATIVE_ARCADE_DISPATCH_EVENT_AWARD + 1;
    for (i = 0; i < dispatch.event_count; ++i) {
        dispatch.events[i].type = (uint8_t)i;
        dispatch.events[i].table = (uint8_t)(7u + i);
        dispatch.events[i].value = (int32_t)(100 + (int)i);
    }
    CHECK(native_arcade_event_journal_append_dispatch(
              &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0, &dispatch),
          "all dispatcher variants append");
    landing.landed = true;
    landing.landing_severity = 13;
    CHECK(native_arcade_event_journal_append_landing(
              &journal, NATIVE_ARCADE_RAW_PLAYER_LANDING, 0, &landing),
          "landing fact appends");
    CHECK(native_arcade_event_journal_append_region(
              &journal, NATIVE_ARCADE_RAW_PLAYER_REGION, 0, &region),
          "region fact appends");
    CHECK(native_arcade_event_journal_valid(&journal),
          "all-route journal valid");
    return journal;
}

static void expect_sequence(const MockSink *sink,
                            size_t index,
                            uint64_t sequence)
{
    CHECK(index < sink->released_count &&
              sink->released[index].sequence == sequence,
          "route %d sequence[%zu] expected %" PRIu64,
          (int)sink->route, index, sequence);
}

static void test_plan_classification_and_validation(void)
{
    NativeArcadeEventJournal journal = all_routes_journal();
    NativeArcadeEventRoutePlan plan;
    NativeArcadeEventRoutePlan relocated;
    NativeArcadeEventRoutePlan corrupt;
    NativeArcadeEventRoutePlan before;
    NativeArcadeEventJournal bad = journal;

    puts("raw-event route plan");
    CHECK(native_arcade_event_route_plan_build(&journal, &plan) &&
              native_arcade_event_route_plan_valid(&plan),
          "valid journal builds valid route plan");
    CHECK(plan.count == 16 &&
              plan.route_count[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY] == 7 &&
              plan.route_count[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO] == 2 &&
              plan.route_count[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION] == 7,
          "all raw variants classify 7 gameplay / 2 audio / 7 presentation");
    CHECK(plan.route[0] == NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO &&
              plan.route[1] == NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY &&
              plan.route[3] == NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION &&
              plan.route[10] == NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO &&
              plan.route[14] == NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY &&
              plan.route[15] == NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY,
          "classification matrix pins actor, dispatcher, landing and region");
    relocated = plan;
    CHECK(native_arcade_event_route_plan_valid(&relocated) &&
              relocated.identity == plan.identity,
          "route plan relocates without pointer identity");

    corrupt = plan;
    corrupt.route[0] = NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY;
    corrupt.route_count[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO]--;
    corrupt.route_count[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY]++;
    corrupt.identity = native_arcade_event_route_plan_identity(&corrupt);
    CHECK(!native_arcade_event_route_plan_valid(&corrupt),
          "re-sealed wrong route classification rejected");
    memset(&before, 0xa5, sizeof(before));
    corrupt = before;
    bad.identity ^= UINT64_C(1);
    CHECK(!native_arcade_event_route_plan_build(&bad, &corrupt) &&
              memcmp(&corrupt, &before, sizeof(corrupt)) == 0,
          "invalid journal leaves plan byte-exact unchanged");
}

static void test_reservation_failure_is_atomic(void)
{
    NativeArcadeEventJournal journal = all_routes_journal();
    NativeArcadeEventRoutePlan plan;
    NativeArcadeEventRouter router = {0};
    NativeArcadeEventRouter before;
    NativeArcadeEventRouteTicket ticket;
    NativeArcadeEventRouteTicket ticket_before;
    NativeArcadeEventSinkBinding bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    MockSink sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    bool gameplay_published = false;

    puts("all-or-nothing reservation");
    CHECK(native_arcade_event_route_plan_build(&journal, &plan),
          "failure fixture plan builds");
    power_on_router(&router);
    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].fail_reserve = true;
    memset(&ticket, 0x5a, sizeof(ticket));
    memcpy(&ticket_before, &ticket, sizeof(ticket));
    memcpy(&before, &router, sizeof(before));
    cancel_order_count = 0;
    CHECK(!native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket) &&
              memcmp(&router, &before, sizeof(router)) == 0 &&
              memcmp(&ticket, &ticket_before, sizeof(ticket)) == 0 &&
              !gameplay_published,
          "mid-reservation failure restores router/ticket and publishes nothing");
    CHECK(sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].reserve_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].cancel_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].reserve_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].reserve_calls == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].release_calls == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].release_calls == 0 &&
              cancel_order_count == 1 &&
              cancel_order[0] == NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY,
          "later sink failure cancels every earlier reservation only");

    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].capacity = 6;
    memcpy(&before, &router, sizeof(before));
    CHECK(!native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket) &&
              memcmp(&router, &before, sizeof(router)) == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].reserve_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].reserve_calls == 0,
          "complete gameplay subsequence overflow fails before later sinks");

    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].capacity = 6;
    memcpy(&before, &router, sizeof(before));
    memcpy(&ticket_before, &ticket, sizeof(ticket_before));
    cancel_order_count = 0;
    CHECK(!native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket) &&
              memcmp(&router, &before, sizeof(router)) == 0 &&
              memcmp(&ticket, &ticket_before, sizeof(ticket)) == 0,
          "final sink overflow restores router and ticket byte-exact");
    CHECK(sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].reserve_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].reserve_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].reserve_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].cancel_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].cancel_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].cancel_calls == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].release_calls == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].release_calls == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].release_calls == 0 &&
              cancel_order_count == 2 &&
              cancel_order[0] == NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO &&
              cancel_order[1] == NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY,
          "multi-sink overflow rolls back every earlier sink without publication");

    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    bindings[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].release = NULL;
    memcpy(&before, &router, sizeof(before));
    CHECK(!native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket) &&
              memcmp(&router, &before, sizeof(router)) == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].reserve_calls == 0,
          "incomplete nonempty sink binding fails before any callback");
}

static void test_release_order_and_stale_tickets(void)
{
    NativeArcadeEventJournal journal = all_routes_journal();
    NativeArcadeEventRoutePlan plan;
    NativeArcadeEventRouter router = {0};
    NativeArcadeEventRouter before;
    NativeArcadeEventRouter forged;
    NativeArcadeEventRouteTicket ticket;
    NativeArcadeEventRouteTicket stale;
    NativeArcadeEventRouteTicket forged_ticket;
    NativeArcadeEventSinkBinding bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    MockSink sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    bool gameplay_published = false;

    puts("release after publication");
    CHECK(native_arcade_event_route_plan_build(&journal, &plan),
          "release fixture plan builds");
    power_on_router(&router);
    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    CHECK(native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket) &&
              native_arcade_event_router_valid(&router) &&
              router.state.phase == NATIVE_ARCADE_EVENT_ROUTE_RESERVED &&
              router.state.generation == 1,
          "all complete subsequences reserve under generation one");
    forged = router;
    forged_ticket = ticket;
    forged.state.active_plan_identity ^= UINT64_C(1);
    forged.state.identity =
        native_arcade_event_route_state_identity(&forged.state);
    forged_ticket.plan_identity = forged.state.active_plan_identity;
    forged_ticket.state_identity = forged.state.identity;
    memcpy(&before, &forged, sizeof(before));
    CHECK(!native_arcade_event_route_state_valid(&forged.state) &&
              !native_arcade_event_router_release(&forged, &forged_ticket) &&
              !native_arcade_event_router_cancel(&forged, &forged_ticket) &&
              memcmp(&forged, &before, sizeof(forged)) == 0 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].release_calls == 0,
          "re-sealed forged active plan/ticket cannot publish or cancel");
    stale = ticket;
    --stale.generation;
    memcpy(&before, &router, sizeof(before));
    CHECK(!native_arcade_event_router_release(&router, &stale) &&
              !native_arcade_event_router_cancel(&router, &stale) &&
              memcmp(&router, &before, sizeof(router)) == 0,
          "stale ticket cannot release/cancel or mutate reservation");

    gameplay_published = true;
    CHECK(gameplay_published &&
              native_arcade_event_router_release(&router, &ticket) &&
              native_arcade_event_router_valid(&router) &&
              router.state.phase == NATIVE_ARCADE_EVENT_ROUTE_IDLE &&
              router.state.generation == 1,
          "cannot-fail batches release only after publication");
    CHECK(sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].release_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].release_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].release_calls == 1,
          "each nonempty sink receives exactly one complete batch");
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY], 0, 2);
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY], 1, 3);
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY], 2, 12);
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY], 6, 16);
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO], 0, 1);
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO], 1, 11);
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION], 0, 4);
    expect_sequence(&sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION], 6, 10);
    memcpy(&before, &router, sizeof(before));
    CHECK(!native_arcade_event_router_release(&router, &ticket) &&
              !native_arcade_event_router_cancel(&router, &ticket) &&
              memcmp(&router, &before, sizeof(router)) == 0,
          "released ticket cannot be reused");
}

static void test_cancel_reverse_order_and_generation(void)
{
    NativeArcadeEventJournal journal = all_routes_journal();
    NativeArcadeEventRoutePlan plan;
    NativeArcadeEventRouter router = {0};
    NativeArcadeEventRouteTicket first;
    NativeArcadeEventRouteTicket second;
    NativeArcadeEventSinkBinding bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    MockSink sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT];

    puts("cancel and generation ownership");
    CHECK(native_arcade_event_route_plan_build(&journal, &plan),
          "cancel fixture plan builds");
    power_on_router(&router);
    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    cancel_order_count = 0;
    CHECK(native_arcade_event_router_reserve(
              &router, &plan, bindings, &first) &&
              native_arcade_event_router_cancel(&router, &first) &&
              router.state.generation == 1 &&
              native_arcade_event_router_valid(&router),
          "pre-publication cancellation returns to valid idle state");
    CHECK(cancel_order_count == 3 &&
              cancel_order[0] == NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION &&
              cancel_order[1] == NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO &&
              cancel_order[2] == NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY,
          "cancellation unwinds reservations in reverse order");

    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    CHECK(native_arcade_event_router_reserve(
              &router, &plan, bindings, &second) &&
              second.generation == 2 &&
              !native_arcade_event_router_release(&router, &first) &&
              native_arcade_event_router_cancel(&router, &second),
          "new generation rejects a prior ticket and cancels with its own");
}

static void test_zero_routes_wrap_and_pointer_free_state(void)
{
    NativeArcadeEventJournal empty;
    NativeArcadeEventJournal journal = all_routes_journal();
    NativeArcadeEventRoutePlan empty_plan;
    NativeArcadeEventRoutePlan plan;
    NativeArcadeEventRouter empty_router = {0};
    NativeArcadeEventRouter wrapped;
    NativeArcadeEventRouter first_router = {0};
    NativeArcadeEventRouter second_router = {0};
    NativeArcadeEventRouter before;
    NativeArcadeEventRouteTicket ticket;
    NativeArcadeEventRouteTicket first_ticket;
    NativeArcadeEventRouteTicket second_ticket;
    NativeArcadeEventSinkBinding first_bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    NativeArcadeEventSinkBinding second_bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    MockSink first_sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    MockSink second_sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT];

    puts("zero routes, generation wrap and operational pointer exclusion");
    native_arcade_event_journal_reset(&empty, UINT64_C(777));
    CHECK(native_arcade_event_route_plan_build(&empty, &empty_plan) &&
              empty_plan.count == 0,
          "empty journal with carried sequence builds empty plan");
    power_on_router(&empty_router);
    CHECK(native_arcade_event_router_reserve(
              &empty_router, &empty_plan, NULL, &ticket) &&
              empty_router.state.count == 0 &&
              native_arcade_event_router_release(&empty_router, &ticket) &&
              empty_router.state.generation == 1,
          "zero-event sinks reserve/release without bindings or callbacks");

    wrapped = empty_router;
    wrapped.state.generation = UINT64_MAX;
    wrapped.state.identity =
        native_arcade_event_route_state_identity(&wrapped.state);
    CHECK(native_arcade_event_router_valid(&wrapped),
          "re-sealed idle maximum generation is valid");
    memcpy(&before, &wrapped, sizeof(before));
    CHECK(!native_arcade_event_router_reserve(
              &wrapped, &empty_plan, NULL, &ticket) &&
              memcmp(&wrapped, &before, sizeof(wrapped)) == 0,
          "generation exhaustion fails before callbacks and without mutation");

    CHECK(native_arcade_event_route_plan_build(&journal, &plan),
          "pointer exclusion fixture plan builds");
    power_on_router(&first_router);
    power_on_router(&second_router);
    init_sinks(first_sinks);
    init_sinks(second_sinks);
    second_sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].token_seed += 99;
    second_sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].token_seed += 123;
    bind_sinks(first_sinks, first_bindings);
    bind_sinks(second_sinks, second_bindings);
    CHECK(native_arcade_event_router_reserve(
              &first_router, &plan, first_bindings, &first_ticket) &&
              native_arcade_event_router_reserve(
                  &second_router, &plan, second_bindings, &second_ticket) &&
              first_router.state.identity == second_router.state.identity &&
              first_ticket.state_identity == second_ticket.state_identity,
          "contexts, callbacks and opaque sink tokens are absent from semantic identity");
    CHECK(native_arcade_event_router_cancel(&first_router, &first_ticket) &&
              native_arcade_event_router_cancel(&second_router, &second_ticket),
          "both operationally distinct reservations cancel cleanly");
}

static void test_full_capacity_without_truncation(void)
{
    NativeArcadeEventJournal journal = {0};
    NativeArcadeEventRoutePlan plan;
    NativeArcadeEventRouter router = {0};
    NativeArcadeEventRouteTicket ticket;
    NativeArcadeEventSinkBinding
        bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT] = {{0}};
    MockSink sink = {0};
    size_t i;

    puts("full journal capacity");
    journal.last_sequence = NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY;
    journal.schema_major = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MAJOR;
    journal.schema_minor = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MINOR;
    journal.count = NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY;
    for (i = 0; i < NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY; ++i) {
        journal.entries[i].sequence = (uint64_t)i + 1;
        journal.entries[i].type = NATIVE_ARCADE_RAW_EVENT_ACTOR;
        journal.entries[i].producer = NATIVE_ARCADE_RAW_ACTOR_STREAM;
        journal.entries[i].slot = 0;
        journal.entries[i].value.actor.type =
            NATIVE_ARCADE_ACTOR_EVENT_SOUND;
        journal.entries[i].value.actor.subject = 0;
        journal.entries[i].value.actor.value = (uint8_t)i;
    }
    journal.identity = native_arcade_event_journal_identity(&journal);
    CHECK(native_arcade_event_journal_valid(&journal),
          "710-entry journal fixture is valid");
    CHECK(native_arcade_event_route_plan_build(&journal, &plan) &&
              plan.count == NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY &&
              plan.route_count[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY] == 0 &&
              plan.route_count[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO] ==
                  NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY &&
              plan.route_count[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION] == 0,
          "all 710 entries classify without a 32-entry truncation");

    sink.route = NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO;
    sink.capacity = NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY;
    sink.token_seed = UINT64_C(0x7100);
    bindings[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].context = &sink;
    bindings[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].reserve = mock_reserve;
    bindings[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].cancel = mock_cancel;
    bindings[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].release = mock_release;
    power_on_router(&router);
    CHECK(native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket) &&
              sink.reserved_count == NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY &&
              sink.reserved[0].sequence == 1 &&
              sink.reserved[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY - 1].sequence ==
                  NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY,
          "the only nonempty sink reserves the complete 710-entry subsequence");
    CHECK(native_arcade_event_router_release(&router, &ticket) &&
              sink.release_calls == 1 &&
              sink.released_count == NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY &&
              sink.released[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY - 1].sequence ==
                  NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY,
          "complete 710-entry subsequence releases without truncation");
}

static void attach_reentry_probe(
    MockSink sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT], ReentryProbe *probe)
{
    size_t route;
    for (route = 0; route < NATIVE_ARCADE_EVENT_ROUTE_COUNT; ++route) {
        sinks[route].reentry = probe;
    }
}

static void test_reentrant_callbacks(void)
{
    NativeArcadeEventJournal journal = all_routes_journal();
    NativeArcadeEventRoutePlan plan;
    NativeArcadeEventRouter router = {0};
    NativeArcadeEventRouteTicket ticket = {0};
    NativeArcadeEventSinkBinding bindings[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    MockSink sinks[NATIVE_ARCADE_EVENT_ROUTE_COUNT];
    ReentryProbe probe = {0};

    puts("callback reentrancy and immutable dispatch snapshot");
    CHECK(native_arcade_event_route_plan_build(&journal, &plan),
          "reentry fixture plan builds");
    power_on_router(&router);
    CHECK(!native_arcade_event_router_power_on(&router),
          "power-on cannot reset an initialized router");
    CHECK(native_arcade_event_router_reset(&router) &&
              router.state.generation == 0,
          "checked idle reset retains the generation");
    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    probe.router = &router;
    probe.plan = &plan;
    probe.bindings = bindings;
    probe.ticket = &ticket;
    attach_reentry_probe(sinks, &probe);
    CHECK(native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket) &&
              probe.attempts == NATIVE_ARCADE_EVENT_ROUTE_COUNT,
          "all reserve callbacks reject power-on/reset and nested operations");

    probe.attempts = 0;
    probe.clobber_live_lease = true;
    CHECK(native_arcade_event_router_release(&router, &ticket) &&
              native_arcade_event_router_valid(&router) &&
              probe.attempts == NATIVE_ARCADE_EVENT_ROUTE_COUNT &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].release_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].release_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].release_calls == 1,
          "immutable snapshot completes all three releases despite live-lease clobber");

    init_sinks(sinks);
    bind_sinks(sinks, bindings);
    memset(&ticket, 0, sizeof(ticket));
    probe.ticket = &ticket;
    probe.attempts = 0;
    probe.clobber_live_lease = false;
    attach_reentry_probe(sinks, &probe);
    CHECK(native_arcade_event_router_reserve(
              &router, &plan, bindings, &ticket),
          "second reentry fixture reserves");
    probe.attempts = 0;
    probe.clobber_live_lease = true;
    CHECK(native_arcade_event_router_cancel(&router, &ticket) &&
              native_arcade_event_router_valid(&router) &&
              probe.attempts == NATIVE_ARCADE_EVENT_ROUTE_COUNT &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_GAMEPLAY].cancel_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_RAW_AUDIO].cancel_calls == 1 &&
              sinks[NATIVE_ARCADE_EVENT_ROUTE_PRESENTATION].cancel_calls == 1,
          "immutable snapshot completes all three cancels despite live-lease clobber");
}

int main(void)
{
    test_plan_classification_and_validation();
    test_reservation_failure_is_atomic();
    test_release_order_and_stale_tickets();
    test_cancel_reverse_order_and_generation();
    test_zero_routes_wrap_and_pointer_free_state();
    test_full_capacity_without_truncation();
    test_reentrant_callbacks();
    if (failures != 0) {
        fprintf(stderr, "%d event-router check(s) failed\n", failures);
        return 1;
    }
    puts("native arcade event router tests passed");
    return 0;
}
