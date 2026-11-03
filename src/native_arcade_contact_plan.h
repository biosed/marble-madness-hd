#ifndef MARBLE_NATIVE_ARCADE_CONTACT_PLAN_H
#define MARBLE_NATIVE_ARCADE_CONTACT_PLAN_H

#include "native_arcade_event_journal.h"
#include "native_arcade_player_body_transaction.h"
#include "native_arcade_player_lifecycle.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Dormant two-phase owner for the shared P0/P1/B0/B1 marble-contact seam.
 *
 * The body callback may still be followed by region, finish, support and
 * snapshot failures.  Contact therefore runs only on copies here.  Finalize
 * publishes the copied actor/player/lifecycle/journal state after the caller
 * reports a successful body suffix.  This module owns no scheduler, route,
 * renderer, audio sink or NativeGame state.
 */
enum {
    NATIVE_ARCADE_CONTACT_BINDING_BYTES = 512,
    NATIVE_ARCADE_CONTACT_CONTEXT_BYTES = 128,
    NATIVE_ARCADE_CONTACT_PLAN_BYTES = 49152,
    NATIVE_ARCADE_CONTACT_MAX_EVENTS = 15,
};

typedef enum NativeArcadeContactMoverKind {
    NATIVE_ARCADE_CONTACT_MOVER_PLAYER = 0,
    NATIVE_ARCADE_CONTACT_MOVER_STEELIE,
    NATIVE_ARCADE_CONTACT_MOVER_KIND_COUNT,
} NativeArcadeContactMoverKind;

typedef enum NativeArcadeContactBindingStatus {
    NATIVE_ARCADE_CONTACT_BINDING_OK = 0,
    NATIVE_ARCADE_CONTACT_BINDING_INVALID_ARGUMENT,
    NATIVE_ARCADE_CONTACT_BINDING_INVALID_STATE,
    NATIVE_ARCADE_CONTACT_BINDING_STORAGE_OVERLAP,
    NATIVE_ARCADE_CONTACT_BINDING_STORAGE_NOT_EMPTY,
} NativeArcadeContactBindingStatus;

typedef union NativeArcadeContactBinding {
    max_align_t alignment;
    unsigned char opaque[NATIVE_ARCADE_CONTACT_BINDING_BYTES];
} NativeArcadeContactBinding;

typedef union NativeArcadeContactCallbackContext {
    max_align_t alignment;
    unsigned char opaque[NATIVE_ARCADE_CONTACT_CONTEXT_BYTES];
} NativeArcadeContactCallbackContext;

typedef union NativeArcadeContactPlan {
    max_align_t alignment;
    unsigned char opaque[NATIVE_ARCADE_CONTACT_PLAN_BYTES];
} NativeArcadeContactPlan;

typedef enum NativeArcadeContactResultPhase {
    NATIVE_ARCADE_CONTACT_RESULT_EMPTY = 0,
    NATIVE_ARCADE_CONTACT_RESULT_PREPARED,
    NATIVE_ARCADE_CONTACT_RESULT_FINALIZED,
} NativeArcadeContactResultPhase;

typedef struct NativeArcadeContactResult {
    NativeArcadeBarrierBody staged_mover;
    NativeArcadeActorEvents events;
    uint8_t mover_kind;
    uint8_t mover_slot;
    uint8_t hit;
    uint8_t resample_required;
    uint8_t post_contact_resamples;
    uint8_t phase;
} NativeArcadeContactResult;

/* Canonical zero state required by the one-time binding operation. */
void native_arcade_contact_storage_init(
    NativeArcadeContactBinding *binding,
    NativeArcadeContactCallbackContext *context,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result);

/*
 * Certifies the exact in-place transaction slots and their pairwise
 * disjointness.  body_result must be the result slot later used by the exact
 * player-body transaction.  Failure writes none of the four owner objects.
 */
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
    NativeArcadeContactBinding *binding);

/*
 * Exact NativeArcadePlayerBodyExternalStage adapter, lent only by the body-owner
 * composition function below.  A direct invocation has no active private
 * attempt and fails closed.  It first runs the sealed post-terrain physical
 * continuation, then stages shared contact on copies.  A cell-changing contact
 * restore causes exactly one external resample.  Any failure leaves scratch,
 * plan, result and all certified source slots intact.
 */
bool native_arcade_contact_plan_callback(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch);

/*
 * The authenticated composition boundary.  This function, rather than a
 * caller-reported status, invokes the exact body transaction and exact contact
 * callback itself.  Only its successful suffix can arm finalize.  A failed
 * body transaction restores plan, result and body_result byte-for-byte.
 */
NativeArcadePlayerBodyStatus native_arcade_contact_plan_body_transaction(
    const NativeArcadeContactBinding *contact_binding,
    const NativeArcadePlayerBodyBinding *body_binding,
    const NativeArcadePlayerBodyState *body_input);

/*
 * Complete the two-phase publication.  body_status is retained as an explicit
 * fail-closed assertion, but never grants authority: finalize also requires
 * the private completion receipt created only by
 * native_arcade_contact_plan_body_transaction.  Every stale, malformed or
 * failed path leaves all slots and the pending plan byte-identical so the exact
 * call can be retried.
 */
bool native_arcade_contact_plan_finalize(
    const NativeArcadeContactBinding *binding,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result,
    NativeArcadePlayerBodyStatus body_status);

#endif
