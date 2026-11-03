#include "native_arcade_event_journal.h"

#include <limits.h>
#include <string.h>

_Static_assert(NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY == 710,
               "unexpected exact-transaction raw-event capacity");
_Static_assert(NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY <= UINT16_MAX,
               "journal count no longer fits its fixed-width field");
_Static_assert((int)NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY >=
                   (int)NATIVE_ARCADE_ACTOR_EVENT_CAPACITY,
               "batch scratch must fit actor events");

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

static bool player_producer(NativeArcadeRawProducer producer)
{
    return producer == NATIVE_ARCADE_RAW_PLAYER_DISPATCH ||
           producer == NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT ||
           producer == NATIVE_ARCADE_RAW_PLAYER_SLINKY_CONTACT ||
           producer == NATIVE_ARCADE_RAW_PLAYER_LANDING ||
           producer == NATIVE_ARCADE_RAW_PLAYER_REGION;
}

static bool steelie_producer(NativeArcadeRawProducer producer)
{
    return producer == NATIVE_ARCADE_RAW_STEELIE_THINK ||
           producer == NATIVE_ARCADE_RAW_STEELIE_DISPATCH ||
           producer == NATIVE_ARCADE_RAW_STEELIE_MARBLE_CONTACT ||
           producer == NATIVE_ARCADE_RAW_STEELIE_REMOVE ||
           producer == NATIVE_ARCADE_RAW_STEELIE_LANDING ||
           producer == NATIVE_ARCADE_RAW_STEELIE_FALL;
}

static bool producer_slot_valid(NativeArcadeRawProducer producer, uint8_t slot)
{
    if (producer == NATIVE_ARCADE_RAW_ACTOR_STREAM ||
        producer == NATIVE_ARCADE_RAW_SLINKIES_BODY) {
        return slot == 0;
    }
    if (player_producer(producer)) {
        return slot < NATIVE_ARCADE_PLAYER_SLOTS;
    }
    if (steelie_producer(producer)) {
        return slot < NATIVE_ARCADE_STEELIE_SLOTS;
    }
    return false;
}

static bool actor_producer(NativeArcadeRawProducer producer)
{
    return producer == NATIVE_ARCADE_RAW_ACTOR_STREAM ||
           producer == NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT ||
           producer == NATIVE_ARCADE_RAW_PLAYER_SLINKY_CONTACT ||
           producer == NATIVE_ARCADE_RAW_STEELIE_THINK ||
           producer == NATIVE_ARCADE_RAW_STEELIE_MARBLE_CONTACT ||
           producer == NATIVE_ARCADE_RAW_STEELIE_REMOVE ||
           producer == NATIVE_ARCADE_RAW_STEELIE_LANDING ||
           producer == NATIVE_ARCADE_RAW_STEELIE_FALL ||
           producer == NATIVE_ARCADE_RAW_SLINKIES_BODY;
}

static bool dispatch_producer(NativeArcadeRawProducer producer)
{
    return producer == NATIVE_ARCADE_RAW_PLAYER_DISPATCH ||
           producer == NATIVE_ARCADE_RAW_STEELIE_DISPATCH;
}

static bool actor_event_valid(const NativeArcadeActorEvent *event)
{
    return event->type <= NATIVE_ARCADE_ACTOR_EVENT_STEELIE_DESPAWN;
}

static bool dispatch_event_valid(const NativeArcadeDispatchEvent *event)
{
    return event->type <= NATIVE_ARCADE_DISPATCH_EVENT_AWARD;
}

static bool region_event_valid(const NativeArcadeRegionResult *result)
{
    if (result->record_index < 0 ||
        result->record_index >= NATIVE_ARCADE_REGION_MAX_RECORDS) {
        return false;
    }
    if (result->event == NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED) {
        return result->new_layer != result->old_layer &&
               result->new_layer != NATIVE_ARCADE_REGION_FINISH_LAYER;
    }
    return result->event == NATIVE_ARCADE_REGION_EVENT_FINISH &&
           result->new_layer == NATIVE_ARCADE_REGION_FINISH_LAYER;
}

static bool event_valid(const NativeArcadeRawEvent *event)
{
    NativeArcadeRawProducer producer;
    if (event->sequence == 0 ||
        event->producer > NATIVE_ARCADE_RAW_SLINKIES_BODY) {
        return false;
    }
    producer = (NativeArcadeRawProducer)event->producer;
    if (!producer_slot_valid(producer, event->slot)) return false;
    switch (event->type) {
    case NATIVE_ARCADE_RAW_EVENT_ACTOR:
        return actor_producer(producer) &&
               actor_event_valid(&event->value.actor);
    case NATIVE_ARCADE_RAW_EVENT_DISPATCH:
        return dispatch_producer(producer) &&
               dispatch_event_valid(&event->value.dispatch);
    case NATIVE_ARCADE_RAW_EVENT_LANDING:
        return producer == NATIVE_ARCADE_RAW_PLAYER_LANDING ||
               producer == NATIVE_ARCADE_RAW_STEELIE_LANDING;
    case NATIVE_ARCADE_RAW_EVENT_REGION:
        return producer == NATIVE_ARCADE_RAW_PLAYER_REGION &&
               region_event_valid(&event->value.region);
    default:
        return false;
    }
}

static uint64_t hash_event(uint64_t hash, const NativeArcadeRawEvent *event)
{
    hash = hash_u64(hash, event->sequence);
    hash = hash_byte(hash, event->type);
    hash = hash_byte(hash, event->producer);
    hash = hash_byte(hash, event->slot);
    switch (event->type) {
    case NATIVE_ARCADE_RAW_EVENT_ACTOR:
        hash = hash_byte(hash, event->value.actor.type);
        hash = hash_byte(hash, event->value.actor.subject);
        return hash_byte(hash, event->value.actor.value);
    case NATIVE_ARCADE_RAW_EVENT_DISPATCH:
        hash = hash_byte(hash, event->value.dispatch.type);
        hash = hash_byte(hash, event->value.dispatch.table);
        return hash_u32(hash, (uint32_t)event->value.dispatch.value);
    case NATIVE_ARCADE_RAW_EVENT_LANDING:
        return hash_byte(hash, event->value.landing.severity);
    case NATIVE_ARCADE_RAW_EVENT_REGION:
        hash = hash_u32(hash, (uint32_t)event->value.region.event);
        hash = hash_u32(hash, (uint32_t)(int32_t)
                                  event->value.region.record_index);
        hash = hash_byte(hash, event->value.region.old_layer);
        return hash_byte(hash, event->value.region.new_layer);
    default:
        return hash;
    }
}

uint64_t native_arcade_event_journal_identity(
    const NativeArcadeEventJournal *journal)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    if (journal == NULL ||
        journal->count > NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY) {
        return 0;
    }
    hash = hash_domain(hash, "native-arcade-raw-event-journal-v1");
    hash = hash_u64(hash, journal->last_sequence);
    hash = hash_u16(hash, journal->schema_major);
    hash = hash_u16(hash, journal->schema_minor);
    hash = hash_u16(hash, journal->count);
    for (i = 0; i < journal->count; ++i) {
        hash = hash_event(hash, &journal->entries[i]);
    }
    return hash;
}

bool native_arcade_event_journal_valid(
    const NativeArcadeEventJournal *journal)
{
    uint64_t first_sequence;
    size_t i;
    if (journal == NULL ||
        journal->schema_major != NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MAJOR ||
        journal->schema_minor != NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MINOR ||
        journal->count > NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY ||
        journal->reserved != 0) {
        return false;
    }
    if (journal->count != 0) {
        if (journal->last_sequence < journal->count) return false;
        first_sequence = journal->last_sequence - journal->count + 1;
        for (i = 0; i < journal->count; ++i) {
            if (journal->entries[i].sequence !=
                    first_sequence + (uint64_t)i ||
                !event_valid(&journal->entries[i])) {
                return false;
            }
        }
    }
    return native_arcade_event_journal_identity(journal) ==
           journal->identity;
}

void native_arcade_event_journal_reset(NativeArcadeEventJournal *journal,
                                       uint64_t last_sequence)
{
    NativeArcadeEventJournal next = {0};
    if (journal == NULL) return;
    next.last_sequence = last_sequence;
    next.schema_major = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MAJOR;
    next.schema_minor = NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MINOR;
    next.identity = native_arcade_event_journal_identity(&next);
    *journal = next;
}

void native_arcade_event_journal_power_on(NativeArcadeEventJournal *journal)
{
    native_arcade_event_journal_reset(journal, 0);
}

static bool append_prepared(NativeArcadeEventJournal *journal,
                            NativeArcadeRawEvent *events,
                            size_t count)
{
    size_t i;
    if (!native_arcade_event_journal_valid(journal) ||
        count > (size_t)NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY -
                    (size_t)journal->count ||
        (uint64_t)count > UINT64_MAX - journal->last_sequence) {
        return false;
    }
    if (count == 0) return true;
    for (i = 0; i < count; ++i) {
        events[i].sequence = journal->last_sequence + (uint64_t)i + 1;
        journal->entries[(size_t)journal->count + i] = events[i];
    }
    journal->last_sequence += (uint64_t)count;
    journal->count = (uint16_t)(journal->count + count);
    journal->identity = native_arcade_event_journal_identity(journal);
    return true;
}

bool native_arcade_event_journal_append_actor(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const NativeArcadeActorEvents *events)
{
    NativeArcadeRawEvent prepared[NATIVE_ARCADE_ACTOR_EVENT_CAPACITY] = {{0}};
    size_t i;
    if (!actor_producer(producer) || !producer_slot_valid(producer, slot) ||
        events == NULL || events->overflowed ||
        events->count > NATIVE_ARCADE_ACTOR_EVENT_CAPACITY) {
        return false;
    }
    for (i = 0; i < events->count; ++i) {
        if (!actor_event_valid(&events->items[i])) return false;
        prepared[i].type = NATIVE_ARCADE_RAW_EVENT_ACTOR;
        prepared[i].producer = (uint8_t)producer;
        prepared[i].slot = slot;
        prepared[i].value.actor.type = events->items[i].type;
        prepared[i].value.actor.subject = events->items[i].subject;
        prepared[i].value.actor.value = events->items[i].value;
    }
    return append_prepared(journal, prepared, events->count);
}

bool native_arcade_event_journal_append_dispatch(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const NativeArcadeDispatchResult *result)
{
    NativeArcadeRawEvent
        prepared[NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY] = {{0}};
    size_t i;
    if (!dispatch_producer(producer) ||
        !producer_slot_valid(producer, slot) || result == NULL ||
        result->event_count > NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY) {
        return false;
    }
    for (i = 0; i < result->event_count; ++i) {
        if (!dispatch_event_valid(&result->events[i])) return false;
        prepared[i].type = NATIVE_ARCADE_RAW_EVENT_DISPATCH;
        prepared[i].producer = (uint8_t)producer;
        prepared[i].slot = slot;
        prepared[i].value.dispatch.type = result->events[i].type;
        prepared[i].value.dispatch.table = result->events[i].table;
        prepared[i].value.dispatch.value = result->events[i].value;
    }
    return append_prepared(journal, prepared, result->event_count);
}

bool native_arcade_event_journal_append_landing(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const ArcadeSupportBodyResult *result)
{
    NativeArcadeRawEvent prepared = {0};
    if ((producer != NATIVE_ARCADE_RAW_PLAYER_LANDING &&
         producer != NATIVE_ARCADE_RAW_STEELIE_LANDING) ||
        !producer_slot_valid(producer, slot) || result == NULL) {
        return false;
    }
    if (!result->landed) return native_arcade_event_journal_valid(journal);
    prepared.type = NATIVE_ARCADE_RAW_EVENT_LANDING;
    prepared.producer = (uint8_t)producer;
    prepared.slot = slot;
    prepared.value.landing.severity = result->landing_severity;
    return append_prepared(journal, &prepared, 1);
}

bool native_arcade_event_journal_append_region(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const NativeArcadeRegionResult *result)
{
    NativeArcadeRawEvent prepared = {0};
    if (producer != NATIVE_ARCADE_RAW_PLAYER_REGION ||
        !producer_slot_valid(producer, slot) || result == NULL ||
        result->event < NATIVE_ARCADE_REGION_EVENT_NONE ||
        result->event > NATIVE_ARCADE_REGION_EVENT_FINISH) {
        return false;
    }
    if (result->event == NATIVE_ARCADE_REGION_EVENT_NONE) {
        return native_arcade_event_journal_valid(journal);
    }
    if (!region_event_valid(result)) return false;
    prepared.type = NATIVE_ARCADE_RAW_EVENT_REGION;
    prepared.producer = (uint8_t)producer;
    prepared.slot = slot;
    prepared.value.region.event = result->event;
    prepared.value.region.record_index = result->record_index;
    prepared.value.region.old_layer = result->old_layer;
    prepared.value.region.new_layer = result->new_layer;
    return append_prepared(journal, &prepared, 1);
}
