#ifndef MARBLE_NATIVE_ARCADE_EVENT_JOURNAL_H
#define MARBLE_NATIVE_ARCADE_EVENT_JOURNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arcade_physics.h"
#include "native_arcade_actors.h"
#include "native_arcade_dispatch.h"
#include "native_arcade_progress.h"

/*
 * Dormant, ROM-free raw-event boundary for one exact arcade transaction.
 * NativeGame, rendering and audio do not consume it.
 *
 * Entries are value copies.  The journal contains no callback, context, table,
 * owner or sink pointer.  Sound payloads remain raw arcade command bytes; this
 * module neither interprets nor routes them.
 *
 * The fixed capacity is a source-buffer upper bound for the accepted two-player
 * body schedule:
 *
 *   12 actor batches * 32 + 4 dispatcher batches * 80
 *       + 2 progress events + 4 landing events = 710 entries.
 *
 * The actor batches are stream; two player marble contacts; two player Slinky
 * contacts; two Steelie thinks; two Steelie marble contacts; at most one
 * terminal Steelie action per slot (remove, landing or fall); and the one
 * Slinky-pool body.  Each P0/P1/B0/B1 body has one dispatcher result.  Checked
 * capacity remains authoritative even if a future scheduler violates that
 * reviewed call-count bound.
 */
enum {
    NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MAJOR = 1,
    NATIVE_ARCADE_EVENT_JOURNAL_SCHEMA_MINOR = 0,
    NATIVE_ARCADE_EVENT_JOURNAL_ACTOR_BATCHES = 12,
    NATIVE_ARCADE_EVENT_JOURNAL_DISPATCH_BATCHES = 4,
    NATIVE_ARCADE_EVENT_JOURNAL_PROGRESS_EVENTS = 2,
    NATIVE_ARCADE_EVENT_JOURNAL_LANDING_EVENTS = 4,
    NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY =
        NATIVE_ARCADE_EVENT_JOURNAL_ACTOR_BATCHES *
            NATIVE_ARCADE_ACTOR_EVENT_CAPACITY +
        NATIVE_ARCADE_EVENT_JOURNAL_DISPATCH_BATCHES *
            NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY +
        NATIVE_ARCADE_EVENT_JOURNAL_PROGRESS_EVENTS +
        NATIVE_ARCADE_EVENT_JOURNAL_LANDING_EVENTS,
};

/* Producer call site.  slot is checked against the producer's fixed pool. */
typedef enum NativeArcadeRawProducer {
    NATIVE_ARCADE_RAW_ACTOR_STREAM = 0,
    NATIVE_ARCADE_RAW_PLAYER_DISPATCH,
    NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT,
    NATIVE_ARCADE_RAW_PLAYER_SLINKY_CONTACT,
    NATIVE_ARCADE_RAW_PLAYER_LANDING,
    NATIVE_ARCADE_RAW_PLAYER_REGION,
    NATIVE_ARCADE_RAW_STEELIE_THINK,
    NATIVE_ARCADE_RAW_STEELIE_DISPATCH,
    NATIVE_ARCADE_RAW_STEELIE_MARBLE_CONTACT,
    NATIVE_ARCADE_RAW_STEELIE_REMOVE,
    NATIVE_ARCADE_RAW_STEELIE_LANDING,
    NATIVE_ARCADE_RAW_STEELIE_FALL,
    NATIVE_ARCADE_RAW_SLINKIES_BODY,
} NativeArcadeRawProducer;

typedef enum NativeArcadeRawEventType {
    NATIVE_ARCADE_RAW_EVENT_ACTOR = 0,
    NATIVE_ARCADE_RAW_EVENT_DISPATCH,
    NATIVE_ARCADE_RAW_EVENT_LANDING,
    NATIVE_ARCADE_RAW_EVENT_REGION,
} NativeArcadeRawEventType;

typedef struct NativeArcadeRawLandingEvent {
    uint8_t severity;
} NativeArcadeRawLandingEvent;

typedef union NativeArcadeRawEventValue {
    NativeArcadeActorEvent actor;
    NativeArcadeDispatchEvent dispatch;
    NativeArcadeRawLandingEvent landing;
    NativeArcadeRegionResult region;
} NativeArcadeRawEventValue;

typedef struct NativeArcadeRawEvent {
    uint64_t sequence;
    uint8_t type;
    uint8_t producer;
    uint8_t slot;
    NativeArcadeRawEventValue value;
} NativeArcadeRawEvent;

typedef struct NativeArcadeEventJournal {
    uint64_t identity;
    /* Sequence of the last appended entry; may seed an empty transaction. */
    uint64_t last_sequence;
    uint16_t schema_major;
    uint16_t schema_minor;
    uint16_t count;
    uint16_t reserved;
    NativeArcadeRawEvent entries[NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY];
} NativeArcadeEventJournal;

/* Canonical empty journal with sequence zero. */
void native_arcade_event_journal_power_on(NativeArcadeEventJournal *journal);

/*
 * Begin an empty journal after last_sequence.  This is the transaction-to-
 * transaction sequence handoff; UINT64_MAX is valid but cannot accept events.
 */
void native_arcade_event_journal_reset(NativeArcadeEventJournal *journal,
                                       uint64_t last_sequence);

/* Field-wise identity: pointers, inactive union bytes and C padding are absent. */
uint64_t native_arcade_event_journal_identity(
    const NativeArcadeEventJournal *journal);
bool native_arcade_event_journal_valid(
    const NativeArcadeEventJournal *journal);

/*
 * Append a complete producer batch or nothing.  Actor overflow, malformed raw
 * payloads, source mismatch, journal corruption, capacity exhaustion and
 * sequence exhaustion all return false without changing a journal byte.
 *
 * NativeArcadeDispatchResult has no overflow flag: its producer-proved 80-entry
 * capacity is enforced through event_count.  A zero-event valid batch succeeds
 * without changing the journal.
 */
bool native_arcade_event_journal_append_actor(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const NativeArcadeActorEvents *events);
bool native_arcade_event_journal_append_dispatch(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const NativeArcadeDispatchResult *result);

/* Append only an actual landing/region event; NONE is a successful no-op. */
bool native_arcade_event_journal_append_landing(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const ArcadeSupportBodyResult *result);
bool native_arcade_event_journal_append_region(
    NativeArcadeEventJournal *journal,
    NativeArcadeRawProducer producer,
    uint8_t slot,
    const NativeArcadeRegionResult *result);

#endif
