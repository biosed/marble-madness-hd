#ifndef MARBLE_NATIVE_ARCADE_DISPATCH_TABLES_H
#define MARBLE_NATIVE_ARCADE_DISPATCH_TABLES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native_arcade_dispatch.h"

/*
 * ROM-free immutable descriptors and value state for the 25 script slots at
 * $400A9C on Practice and Beginner.  The names below are inferred.  This
 * module owns only allocation order, stream-window lifetime and the constant
 * spawn fields read by FUN_29CCE; it is not a general object-script VM.
 * FUN_12DFA has no logical-layer input or gate: these records are controlled
 * only by the signed stream-sector windows below.
 *
 * Ordinary stream changes run before player bodies.  Allocation makes a slot
 * active immediately but deliberately retains its old object fields until
 * native_arcade_dispatch_slots_publish_pending() runs at the later script-slot
 * stage.  Full setup clears the pool, applies -2 -> 0 and publishes before the
 * first body.  This preserves the ROM's otherwise easy-to-miss stale-slot
 * transaction without exposing ROM addresses or pointers as identity.
 *
 * Dormant. Production links only the split immutable descriptor-data object;
 * it does not link these lifecycle functions, and NativeGame has no reader.
 * Gate/hatch terrain and Practice bar collision remain with their existing
 * owners; their records are present because they reserve physical slots and
 * therefore determine dispatcher order.
 */
enum {
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MAJOR = 1,
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MINOR = 0,
    /* uint8_t record_index reserves 0xff for no owner. */
    NATIVE_ARCADE_DISPATCH_MAX_RECORDS = 255,
    NATIVE_ARCADE_DISPATCH_RECORD_NONE = 0xff,
};

typedef enum NativeArcadeDispatcherRecordKind {
    /* Gate or hatch: reserves a slot, but terrain owns its effect. */
    NATIVE_ARCADE_DISPATCH_RECORD_TERRAIN = 0,
    /* Practice bar: course collision owns the bounce; sound remains HOLD. */
    NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY = 1,
    /* Tube, flag or zone consumed by native_arcade_dispatch_body(). */
    NATIVE_ARCADE_DISPATCH_RECORD_OBJECT = 2,
} NativeArcadeDispatcherRecordKind;

typedef struct NativeArcadeDispatcherRecord {
    int8_t window_min;
    int8_t window_max;
    int16_t x_word;
    int16_t y_word;
    int16_t z_word;
    uint8_t kind;
    uint8_t tag;
} NativeArcadeDispatcherRecord;

/* Completes the forward declaration in native_arcade_runtime.h. */
typedef struct NativeArcadeDispatcherTable {
    uint64_t identity;
    uint16_t schema_major;
    uint16_t schema_minor;
    uint8_t race;
    uint8_t reserved[3];
    uint32_t record_count;
    const NativeArcadeDispatcherRecord *records;
} NativeArcadeDispatcherTable;

extern const NativeArcadeDispatcherTable native_arcade_dispatcher_practice;
extern const NativeArcadeDispatcherTable native_arcade_dispatcher_beginner;

uint64_t native_arcade_dispatcher_table_identity(
    const NativeArcadeDispatcherTable *table);
/* Structural/self-identity validation for ROM-free source descriptors. */
bool native_arcade_dispatcher_table_valid(
    const NativeArcadeDispatcherTable *table);
/* Exact Practice/Beginner binding gate; a re-sealed mutation is not canonical. */
bool native_arcade_dispatcher_table_canonical(
    const NativeArcadeDispatcherTable *table);

typedef struct NativeArcadeDispatchSlot {
    /* Retained on removal, exactly as the script pool retains these fields. */
    NativeArcadeDispatchObject object;
    /* Semantic record index, never a script pointer.  0xff when inactive. */
    uint8_t record_index;
    /* Active allocation whose constant spawn command has not run yet. */
    bool pending_spawn;
} NativeArcadeDispatchSlot;

typedef struct NativeArcadeDispatchSlots {
    const NativeArcadeDispatcherTable *table;
    uint64_t table_identity;
    uint64_t generation;
    NativeArcadeDispatchSlot slots[NATIVE_ARCADE_DISPATCH_SLOTS];
} NativeArcadeDispatchSlots;

typedef struct NativeArcadeDispatchSlotSnapshot {
    uint64_t table_identity;
    uint64_t generation;
    NativeArcadeDispatchObject objects[NATIVE_ARCADE_DISPATCH_SLOTS];
} NativeArcadeDispatchSlotSnapshot;

/*
 * Full-stage setup: canonical clear, bind, exact -2 -> 0 allocation, then the
 * setup script drain.  False leaves runtime untouched.
 */
bool native_arcade_dispatch_slots_setup(
    NativeArcadeDispatchSlots *runtime,
    const NativeArcadeDispatcherTable *table);

/*
 * FUN_12DFA on one signed stream-sector change.  It allocates in record order
 * and physical first-free slot order, then removes owners whose old boundary
 * was left.  Pending fields remain retained until publish_pending.  The ROM
 * compares only the supplied boundary values; nonadjacent inputs are accepted
 * but do not sweep or synthesize intermediate sectors.
 */
bool native_arcade_dispatch_slots_transition(
    NativeArcadeDispatchSlots *runtime,
    int8_t previous_sector,
    int8_t current_sector);

/* Later script-slot stage of the same body. */
bool native_arcade_dispatch_slots_publish_pending(
    NativeArcadeDispatchSlots *runtime);

/*
 * External script deletion, needed by the separately owned Practice hatch.
 * False for an invalid or inactive record and leaves runtime untouched.
 */
bool native_arcade_dispatch_slots_delete_record(
    NativeArcadeDispatchSlots *runtime,
    uint8_t record_index);

bool native_arcade_dispatch_slots_valid(
    const NativeArcadeDispatchSlots *runtime);
uint64_t native_arcade_dispatch_slots_hash(
    const NativeArcadeDispatchSlots *runtime);

/* Immutable 25-object value view for one authoritative transaction. */
bool native_arcade_dispatch_slots_snapshot(
    const NativeArcadeDispatchSlots *runtime,
    NativeArcadeDispatchSlotSnapshot *snapshot);
bool native_arcade_dispatch_slot_snapshot_valid(
    const NativeArcadeDispatchSlotSnapshot *snapshot);

/*
 * Raw per-mover $59 owner.  This is deliberately separate from actor pools:
 * two players and two Steelies each retain their own byte, and actor hashes do
 * not acquire a second copy.  Reset timing belongs to the future transaction.
 */
typedef enum NativeArcadeDispatchTimerKind {
    NATIVE_ARCADE_DISPATCH_TIMER_PLAYER = 0,
    NATIVE_ARCADE_DISPATCH_TIMER_STEELIE = 1,
} NativeArcadeDispatchTimerKind;

typedef struct NativeArcadeDispatchTimers {
    uint8_t players[NATIVE_ARCADE_PLAYER_SLOTS];
    uint8_t steelies[NATIVE_ARCADE_STEELIE_SLOTS];
} NativeArcadeDispatchTimers;

void native_arcade_dispatch_timers_power_on(
    NativeArcadeDispatchTimers *timers);
bool native_arcade_dispatch_timer_read(
    const NativeArcadeDispatchTimers *timers,
    NativeArcadeDispatchTimerKind kind,
    uint8_t slot,
    uint8_t *value);
bool native_arcade_dispatch_timer_write(
    NativeArcadeDispatchTimers *timers,
    NativeArcadeDispatchTimerKind kind,
    uint8_t slot,
    uint8_t value);
uint64_t native_arcade_dispatch_timers_hash(
    const NativeArcadeDispatchTimers *timers);

#endif
