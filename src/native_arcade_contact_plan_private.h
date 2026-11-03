#ifndef MARBLE_NATIVE_ARCADE_CONTACT_PLAN_PRIVATE_H
#define MARBLE_NATIVE_ARCADE_CONTACT_PLAN_PRIVATE_H

#include "native_arcade_contact_plan.h"

/* Test-only view of the copy-on-write core; production callers use callback. */
bool native_arcade_contact_plan_prepare_whitebox(
    const NativeArcadeContactBinding *binding,
    const NativeArcadeBarrierBody *post_physical_mover,
    NativeArcadeContactPlan *plan,
    NativeArcadeContactResult *result);

#endif
