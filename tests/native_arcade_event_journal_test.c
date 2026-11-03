#include "native_arcade_event_journal.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, ...)                                                \
    do {                                                                     \
        if (!(condition)) {                                                  \
            fprintf(stderr, "FAIL: ");                                     \
            fprintf(stderr, __VA_ARGS__);                                    \
            fputc('\n', stderr);                                             \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static NativeArcadeActorEvents actor_batch(size_t count)
{
    NativeArcadeActorEvents events = {0};
    size_t i;
    events.count = count;
    for (i = 0; i < count &&
                i < (size_t)NATIVE_ARCADE_ACTOR_EVENT_CAPACITY; ++i) {
        events.items[i].type = (uint8_t)(
            i % ((size_t)NATIVE_ARCADE_ACTOR_EVENT_STEELIE_DESPAWN + 1));
        events.items[i].subject = (uint8_t)(i + 3);
        events.items[i].value = (uint8_t)(UINT8_C(0xa0) + (uint8_t)i);
    }
    return events;
}

static NativeArcadeDispatchResult dispatch_batch(size_t count)
{
    NativeArcadeDispatchResult result = {0};
    size_t i;
    result.event_count = count;
    for (i = 0; i < count &&
                i < (size_t)NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY; ++i) {
        result.events[i].type = (uint8_t)(
            i % ((size_t)NATIVE_ARCADE_DISPATCH_EVENT_AWARD + 1));
        result.events[i].table = (uint8_t)(i ^ 0x5au);
        result.events[i].value = (int32_t)(UINT32_C(0x80000000) +
                                           (uint32_t)i);
    }
    return result;
}

static bool journal_bytes_equal(const NativeArcadeEventJournal *first,
                                const NativeArcadeEventJournal *second)
{
    return memcmp(first, second, sizeof(*first)) == 0;
}

static void test_chronology_and_exact_payloads(void)
{
    NativeArcadeEventJournal journal;
    NativeArcadeActorEvents actors = {0};
    NativeArcadeDispatchResult dispatch = {0};
    ArcadeSupportBodyResult landing = {0};
    NativeArcadeRegionResult region = {
        NATIVE_ARCADE_REGION_EVENT_FINISH, 15, 3,
        NATIVE_ARCADE_REGION_FINISH_LAYER,
    };
    NativeArcadeEventJournal relocated;

    native_arcade_event_journal_reset(&journal, UINT64_C(100));
    CHECK(native_arcade_event_journal_valid(&journal), "reset journal valid");
    actors.items[0].type = NATIVE_ARCADE_ACTOR_EVENT_SOUND;
    actors.items[0].subject = 0;
    actors.items[0].value = UINT8_C(0x42);
    actors.items[1].type = NATIVE_ARCADE_ACTOR_EVENT_AWARD;
    actors.items[1].subject = 1;
    actors.items[1].value = UINT8_C(10);
    actors.count = 2;
    CHECK(native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &actors),
          "actor batch appends");

    dispatch.events[0].type = NATIVE_ARCADE_DISPATCH_EVENT_SOUND;
    dispatch.events[0].table = UINT8_C(7);
    dispatch.events[0].value = INT32_C(-1234567);
    dispatch.events[1].type = NATIVE_ARCADE_DISPATCH_EVENT_AWARD;
    dispatch.events[1].table = UINT8_C(19);
    dispatch.events[1].value = INT32_C(7654321);
    dispatch.event_count = 2;
    CHECK(native_arcade_event_journal_append_dispatch(
              &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 1, &dispatch),
          "dispatcher batch appends");

    landing.landed = true;
    landing.landing_severity = UINT8_C(13);
    CHECK(native_arcade_event_journal_append_landing(
              &journal, NATIVE_ARCADE_RAW_PLAYER_LANDING, 1, &landing),
          "landing appends");
    CHECK(native_arcade_event_journal_append_region(
              &journal, NATIVE_ARCADE_RAW_PLAYER_REGION, 1, &region),
          "finish appends");

    CHECK(journal.count == 6 && journal.last_sequence == UINT64_C(106),
          "chronology count=%u last=%" PRIu64,
          (unsigned)journal.count, journal.last_sequence);
    CHECK(journal.entries[0].sequence == UINT64_C(101) &&
              journal.entries[0].type == NATIVE_ARCADE_RAW_EVENT_ACTOR &&
              journal.entries[0].producer == NATIVE_ARCADE_RAW_ACTOR_STREAM &&
              journal.entries[0].value.actor.type ==
                  NATIVE_ARCADE_ACTOR_EVENT_SOUND &&
              journal.entries[0].value.actor.subject == 0 &&
              journal.entries[0].value.actor.value == UINT8_C(0x42),
          "first actor payload exact");
    CHECK(journal.entries[2].sequence == UINT64_C(103) &&
              journal.entries[2].type == NATIVE_ARCADE_RAW_EVENT_DISPATCH &&
              journal.entries[2].producer ==
                  NATIVE_ARCADE_RAW_PLAYER_DISPATCH &&
              journal.entries[2].slot == 1 &&
              journal.entries[2].value.dispatch.table == UINT8_C(7) &&
              journal.entries[2].value.dispatch.value == INT32_C(-1234567),
          "dispatcher payload exact");
    CHECK(journal.entries[4].type == NATIVE_ARCADE_RAW_EVENT_LANDING &&
              journal.entries[4].value.landing.severity == UINT8_C(13) &&
              journal.entries[5].type == NATIVE_ARCADE_RAW_EVENT_REGION &&
              journal.entries[5].value.region.event ==
                  NATIVE_ARCADE_REGION_EVENT_FINISH &&
              journal.entries[5].value.region.record_index == 15 &&
              journal.entries[5].value.region.old_layer == 3 &&
              journal.entries[5].value.region.new_layer ==
                  NATIVE_ARCADE_REGION_FINISH_LAYER,
          "landing and finish payloads exact");
    CHECK(native_arcade_event_journal_valid(&journal),
          "populated journal valid");
    relocated = journal;
    CHECK(native_arcade_event_journal_valid(&relocated) &&
              relocated.identity == journal.identity,
          "relocation preserves semantic identity");
}

static void test_noops_and_bad_sources(void)
{
    NativeArcadeEventJournal journal;
    NativeArcadeEventJournal before;
    NativeArcadeActorEvents actors = {0};
    NativeArcadeDispatchResult dispatch = {0};
    ArcadeSupportBodyResult landing = {0};
    NativeArcadeRegionResult region = {
        NATIVE_ARCADE_REGION_EVENT_NONE, -1, 2, 2,
    };

    native_arcade_event_journal_power_on(&journal);
    memcpy(&before, &journal, sizeof(before));
    CHECK(native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &actors) &&
              native_arcade_event_journal_append_dispatch(
                  &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0,
                  &dispatch) &&
              native_arcade_event_journal_append_landing(
                  &journal, NATIVE_ARCADE_RAW_PLAYER_LANDING, 0,
                  &landing) &&
              native_arcade_event_journal_append_region(
                  &journal, NATIVE_ARCADE_RAW_PLAYER_REGION, 0, &region) &&
              journal_bytes_equal(&journal, &before),
          "valid empty/NONE producer batches are byte-exact no-ops");

    CHECK(!native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0, &actors) &&
              !native_arcade_event_journal_append_dispatch(
                  &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &dispatch) &&
              !native_arcade_event_journal_append_region(
                  &journal, NATIVE_ARCADE_RAW_PLAYER_REGION, 2, &region) &&
              !native_arcade_event_journal_append_landing(
                  &journal, NATIVE_ARCADE_RAW_STEELIE_LANDING, 2,
                  &landing) &&
              journal_bytes_equal(&journal, &before),
          "wrong producer kind/slot fails unchanged");
    CHECK(!native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, NULL) &&
              !native_arcade_event_journal_append_dispatch(
                  &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0, NULL) &&
              !native_arcade_event_journal_append_landing(
                  &journal, NATIVE_ARCADE_RAW_PLAYER_LANDING, 0, NULL) &&
              !native_arcade_event_journal_append_region(
                  &journal, NATIVE_ARCADE_RAW_PLAYER_REGION, 0, NULL),
          "NULL producer results refused");
}

static void test_source_overflow_and_malformed_batches_are_atomic(void)
{
    NativeArcadeEventJournal journal;
    NativeArcadeEventJournal before;
    NativeArcadeActorEvents actors = actor_batch(3);
    NativeArcadeDispatchResult dispatch = dispatch_batch(3);

    native_arcade_event_journal_power_on(&journal);
    memcpy(&before, &journal, sizeof(before));
    actors.overflowed = true;
    CHECK(!native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &actors) &&
              journal_bytes_equal(&journal, &before),
          "actor overflow rejects whole batch unchanged");
    actors.overflowed = false;
    actors.count = (size_t)NATIVE_ARCADE_ACTOR_EVENT_CAPACITY + 1;
    CHECK(!native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &actors) &&
              journal_bytes_equal(&journal, &before),
          "oversized actor count rejects unchanged");
    actors = actor_batch(3);
    actors.items[1].type = UINT8_MAX;
    CHECK(!native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &actors) &&
              journal_bytes_equal(&journal, &before),
          "malformed actor middle entry writes no prefix");

    dispatch.event_count =
        (size_t)NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY + 1;
    CHECK(!native_arcade_event_journal_append_dispatch(
              &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0, &dispatch) &&
              journal_bytes_equal(&journal, &before),
          "dispatcher's producer bound is rechecked");
    dispatch = dispatch_batch(3);
    dispatch.events[1].type = UINT8_MAX;
    CHECK(!native_arcade_event_journal_append_dispatch(
              &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0, &dispatch) &&
              journal_bytes_equal(&journal, &before),
          "malformed dispatch middle entry writes no prefix");
}

typedef struct ActorCall {
    NativeArcadeRawProducer producer;
    uint8_t slot;
} ActorCall;

static void fill_to_708(NativeArcadeEventJournal *journal)
{
    static const ActorCall actor_calls[] = {
        {NATIVE_ARCADE_RAW_ACTOR_STREAM, 0},
        {NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT, 0},
        {NATIVE_ARCADE_RAW_PLAYER_SLINKY_CONTACT, 0},
        {NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT, 1},
        {NATIVE_ARCADE_RAW_PLAYER_SLINKY_CONTACT, 1},
        {NATIVE_ARCADE_RAW_STEELIE_THINK, 0},
        {NATIVE_ARCADE_RAW_STEELIE_MARBLE_CONTACT, 0},
        {NATIVE_ARCADE_RAW_STEELIE_LANDING, 0},
        {NATIVE_ARCADE_RAW_STEELIE_THINK, 1},
        {NATIVE_ARCADE_RAW_STEELIE_MARBLE_CONTACT, 1},
        {NATIVE_ARCADE_RAW_STEELIE_FALL, 1},
        {NATIVE_ARCADE_RAW_SLINKIES_BODY, 0},
    };
    static const ActorCall dispatch_calls[] = {
        {NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0},
        {NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 1},
        {NATIVE_ARCADE_RAW_STEELIE_DISPATCH, 0},
        {NATIVE_ARCADE_RAW_STEELIE_DISPATCH, 1},
    };
    NativeArcadeActorEvents actors =
        actor_batch(NATIVE_ARCADE_ACTOR_EVENT_CAPACITY);
    NativeArcadeDispatchResult dispatch =
        dispatch_batch(NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY);
    ArcadeSupportBodyResult landing = {0};
    size_t i;

    native_arcade_event_journal_power_on(journal);
    for (i = 0; i < sizeof(actor_calls) / sizeof(actor_calls[0]); ++i) {
        CHECK(native_arcade_event_journal_append_actor(
                  journal, actor_calls[i].producer, actor_calls[i].slot,
                  &actors),
              "capacity actor call %zu", i);
    }
    for (i = 0; i < sizeof(dispatch_calls) / sizeof(dispatch_calls[0]); ++i) {
        CHECK(native_arcade_event_journal_append_dispatch(
                  journal, dispatch_calls[i].producer,
                  dispatch_calls[i].slot, &dispatch),
              "capacity dispatch call %zu", i);
    }
    landing.landed = true;
    landing.landing_severity = 9;
    CHECK(native_arcade_event_journal_append_landing(
              journal, NATIVE_ARCADE_RAW_PLAYER_LANDING, 0, &landing) &&
              native_arcade_event_journal_append_landing(
                  journal, NATIVE_ARCADE_RAW_PLAYER_LANDING, 1, &landing) &&
              native_arcade_event_journal_append_landing(
                  journal, NATIVE_ARCADE_RAW_STEELIE_LANDING, 0,
                  &landing) &&
              native_arcade_event_journal_append_landing(
                  journal, NATIVE_ARCADE_RAW_STEELIE_LANDING, 1,
                  &landing),
          "four landing facts fit");
    CHECK(journal->count == 708 && journal->last_sequence == UINT64_C(708),
          "reviewed batch bound reaches 708 before progress: %u",
          (unsigned)journal->count);
}

static void test_exact_capacity_and_whole_batch_fit(void)
{
    NativeArcadeEventJournal journal;
    NativeArcadeEventJournal before;
    NativeArcadeDispatchResult two = dispatch_batch(2);
    NativeArcadeRegionResult changed = {
        NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED, 3, 1, 2,
    };
    NativeArcadeRegionResult finish = {
        NATIVE_ARCADE_REGION_EVENT_FINISH, 9, 2,
        NATIVE_ARCADE_REGION_FINISH_LAYER,
    };
    NativeArcadeActorEvents one = actor_batch(1);

    fill_to_708(&journal);
    CHECK(native_arcade_event_journal_append_region(
              &journal, NATIVE_ARCADE_RAW_PLAYER_REGION, 0, &changed) &&
              journal.count == 709,
          "first progress event reaches 709");
    memcpy(&before, &journal, sizeof(before));
    CHECK(!native_arcade_event_journal_append_dispatch(
              &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0, &two) &&
              journal_bytes_equal(&journal, &before),
          "two-entry batch cannot write a prefix into one remaining slot");
    CHECK(native_arcade_event_journal_append_region(
              &journal, NATIVE_ARCADE_RAW_PLAYER_REGION, 1, &finish) &&
              journal.count == NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY &&
              journal.last_sequence ==
                  NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY &&
              native_arcade_event_journal_valid(&journal),
          "exact reviewed 710-entry capacity is accepted");
    memcpy(&before, &journal, sizeof(before));
    CHECK(!native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &one) &&
              journal_bytes_equal(&journal, &before),
          "full journal rejects without mutation");
}

static void test_sequence_wrap_is_atomic(void)
{
    NativeArcadeEventJournal journal;
    NativeArcadeEventJournal before;
    NativeArcadeDispatchResult two = dispatch_batch(2);
    NativeArcadeActorEvents one = actor_batch(1);

    native_arcade_event_journal_reset(&journal, UINT64_MAX - 1);
    memcpy(&before, &journal, sizeof(before));
    CHECK(!native_arcade_event_journal_append_dispatch(
              &journal, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0, &two) &&
              journal_bytes_equal(&journal, &before),
          "sequence exhaustion rejects entire two-entry batch");
    CHECK(native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &one) &&
              journal.count == 1 && journal.last_sequence == UINT64_MAX &&
              journal.entries[0].sequence == UINT64_MAX &&
              native_arcade_event_journal_valid(&journal),
          "final representable sequence may be consumed");
    memcpy(&before, &journal, sizeof(before));
    CHECK(!native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &one) &&
              journal_bytes_equal(&journal, &before),
          "post-maximum append fails unchanged");
}

static void poison_active_value(NativeArcadeRawEvent *event)
{
    NativeArcadeRawEvent saved = *event;
    memset(event, 0xa5, sizeof(*event));
    event->sequence = saved.sequence;
    event->type = saved.type;
    event->producer = saved.producer;
    event->slot = saved.slot;
    switch (saved.type) {
    case NATIVE_ARCADE_RAW_EVENT_ACTOR:
        event->value.actor.type = saved.value.actor.type;
        event->value.actor.subject = saved.value.actor.subject;
        event->value.actor.value = saved.value.actor.value;
        break;
    case NATIVE_ARCADE_RAW_EVENT_DISPATCH:
        event->value.dispatch.type = saved.value.dispatch.type;
        event->value.dispatch.table = saved.value.dispatch.table;
        event->value.dispatch.value = saved.value.dispatch.value;
        break;
    case NATIVE_ARCADE_RAW_EVENT_LANDING:
        event->value.landing.severity = saved.value.landing.severity;
        break;
    case NATIVE_ARCADE_RAW_EVENT_REGION:
        event->value.region.event = saved.value.region.event;
        event->value.region.record_index = saved.value.region.record_index;
        event->value.region.old_layer = saved.value.region.old_layer;
        event->value.region.new_layer = saved.value.region.new_layer;
        break;
    }
}

static void test_padding_and_source_normalization(void)
{
    NativeArcadeEventJournal clean;
    NativeArcadeEventJournal poisoned;
    NativeArcadeEventJournal source_clean;
    NativeArcadeEventJournal source_poisoned;
    NativeArcadeActorEvents actor = actor_batch(1);
    NativeArcadeDispatchResult dispatch = dispatch_batch(1);
    NativeArcadeDispatchResult dirty_dispatch;
    ArcadeSupportBodyResult landing = {0};
    NativeArcadeRegionResult region = {
        NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED, 3, 1, 2,
    };
    uint64_t identity;
    size_t i;

    native_arcade_event_journal_power_on(&clean);
    landing.landed = true;
    landing.landing_severity = 13;
    CHECK(native_arcade_event_journal_append_actor(
              &clean, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &actor) &&
              native_arcade_event_journal_append_dispatch(
                  &clean, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0,
                  &dispatch) &&
              native_arcade_event_journal_append_landing(
                  &clean, NATIVE_ARCADE_RAW_PLAYER_LANDING, 0,
                  &landing) &&
              native_arcade_event_journal_append_region(
                  &clean, NATIVE_ARCADE_RAW_PLAYER_REGION, 0, &region) &&
              clean.count == 4,
          "all four padding variants append");
    memcpy(&poisoned, &clean, sizeof(poisoned));
    identity = poisoned.identity;
    for (i = 0; i < poisoned.count; ++i) {
        poison_active_value(&poisoned.entries[i]);
    }
    CHECK(native_arcade_event_journal_identity(&poisoned) == identity,
          "entry padding and inactive union bytes are absent from identity");
    poisoned.identity = native_arcade_event_journal_identity(&poisoned);
    CHECK(native_arcade_event_journal_valid(&poisoned),
          "poisoned padding remains semantically valid");

    native_arcade_event_journal_power_on(&source_clean);
    native_arcade_event_journal_power_on(&source_poisoned);
    memset(&dirty_dispatch, 0xa5, sizeof(dirty_dispatch));
    dirty_dispatch.event_count = 1;
    dirty_dispatch.events[0].type = dispatch.events[0].type;
    dirty_dispatch.events[0].table = dispatch.events[0].table;
    dirty_dispatch.events[0].value = dispatch.events[0].value;
    CHECK(native_arcade_event_journal_append_dispatch(
              &source_clean, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0,
              &dispatch) &&
              native_arcade_event_journal_append_dispatch(
                  &source_poisoned, NATIVE_ARCADE_RAW_PLAYER_DISPATCH, 0,
                  &dirty_dispatch) &&
              source_clean.identity == source_poisoned.identity &&
              native_arcade_event_journal_valid(&source_poisoned),
          "source padding is normalized by field-wise copy");
}

static void test_corruption_fails_closed(void)
{
    NativeArcadeEventJournal journal;
    NativeArcadeEventJournal corrupt;
    NativeArcadeEventJournal before;
    NativeArcadeActorEvents one = actor_batch(1);

    native_arcade_event_journal_power_on(&journal);
    CHECK(native_arcade_event_journal_append_actor(
              &journal, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &one),
          "corruption fixture append");
    memcpy(&corrupt, &journal, sizeof(corrupt));
    corrupt.entries[0].sequence = 2;
    corrupt.identity = native_arcade_event_journal_identity(&corrupt);
    CHECK(!native_arcade_event_journal_valid(&corrupt),
          "re-sealed noncontiguous sequence rejected");
    memcpy(&before, &corrupt, sizeof(before));
    CHECK(!native_arcade_event_journal_append_actor(
              &corrupt, NATIVE_ARCADE_RAW_ACTOR_STREAM, 0, &one) &&
              journal_bytes_equal(&corrupt, &before),
          "corrupt destination rejects append unchanged");

    memcpy(&corrupt, &journal, sizeof(corrupt));
    corrupt.entries[0].producer = NATIVE_ARCADE_RAW_PLAYER_DISPATCH;
    corrupt.identity = native_arcade_event_journal_identity(&corrupt);
    CHECK(!native_arcade_event_journal_valid(&corrupt),
          "re-sealed producer/type mismatch rejected");
    memcpy(&corrupt, &journal, sizeof(corrupt));
    corrupt.reserved = 1;
    corrupt.identity = native_arcade_event_journal_identity(&corrupt);
    CHECK(!native_arcade_event_journal_valid(&corrupt),
          "reserved field is canonical zero");
    memcpy(&corrupt, &journal, sizeof(corrupt));
    corrupt.identity ^= UINT64_C(1);
    CHECK(!native_arcade_event_journal_valid(&corrupt),
          "identity tamper rejected");
}

int main(void)
{
    test_chronology_and_exact_payloads();
    test_noops_and_bad_sources();
    test_source_overflow_and_malformed_batches_are_atomic();
    test_exact_capacity_and_whole_batch_fit();
    test_sequence_wrap_is_atomic();
    test_padding_and_source_normalization();
    test_corruption_fails_closed();
    if (failures != 0) {
        fprintf(stderr, "%d raw-event journal check(s) failed\n", failures);
        return 1;
    }
    puts("native arcade raw-event journal tests passed");
    return 0;
}
