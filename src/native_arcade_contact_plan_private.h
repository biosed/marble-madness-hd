#ifndef MARBLE_NATIVE_ARCADE_CONTACT_PLAN_PRIVATE_H
#define MARBLE_NATIVE_ARCADE_CONTACT_PLAN_PRIVATE_H

#include "native_arcade_contact_plan.h"

/* Test-only view of the copy-on-write core; production callers use callback. */
bool native_arcade_contact_plan_prepare_whitebox(
    const NativeArcadeContactBinding *binding,
    const NativeArcadeBarrierBody *post_physical_mover,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result);

/* Read-only test witness for the sealed copy-on-write state. */
bool native_arcade_contact_plan_inspect_whitebox(
    const NativeArcadeContactBinding *binding,
    const NativeArcadeContactPlan *plan,
    NativeArcadeActors *actors,
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS],
    NativeArcadePlayerLifecycle
        lifecycles[NATIVE_ARCADE_PLAYER_SLOTS],
    NativeArcadeEventJournal *journal);

typedef enum NativeArcadeContactBodyFaultWhitebox {
    NATIVE_ARCADE_CONTACT_BODY_FAULT_NONE = 0,
    NATIVE_ARCADE_CONTACT_BODY_FAULT_FINISHED,
    NATIVE_ARCADE_CONTACT_BODY_FAULT_INVALID_GRID,
    NATIVE_ARCADE_CONTACT_BODY_FAULT_STALE_SNAPSHOT,
} NativeArcadeContactBodyFaultWhitebox;

/* Real body-owner execution with a test-only post-contact failure injection. */
NativeArcadePlayerBodyStatus
native_arcade_contact_plan_body_transaction_whitebox(
    const NativeArcadeContactBinding *contact_binding,
    const NativeArcadePlayerBodyBinding *body_binding,
    const NativeArcadePlayerBodyState *body_input,
    NativeArcadeContactBodyFaultWhitebox fault,
    NativeCourseDynamicRuntime *stale_dynamic);

#endif
