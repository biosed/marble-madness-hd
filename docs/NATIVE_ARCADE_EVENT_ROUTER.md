# Native arcade raw-event router

Status: dormant two-phase value/operational boundary. It is not part of
`NATIVE_OBJECTS`, has no `NativeGame`, renderer or audio-engine reader, and
does not publish gameplay.

The router closes one narrow transaction requirement: every entry in a valid
`NativeArcadeEventJournal` is classified, every complete destination
subsequence is reserved, and no batch is released until the caller has
published its gameplay state and coherent post-Slinky presentation snapshot.
There is no 32-entry truncation path.

## Classification

Classification uses event types only. Payload values remain unchanged.

| Raw event | Route |
| --- | --- |
| Actor or dispatcher `SOUND` | raw-audio command |
| Actor `AWARD`, `MARBLE_RESPAWN` | authoritative gameplay action |
| Dispatcher remove/kill/award | authoritative gameplay action |
| Landing severity or region result | authoritative gameplay action |
| Actor wobble/shatter/spawn/despawn | presentation impulse |

The raw-audio route does **not** map a command byte to a clip, voice, spatial
position or mixer action. That remains the audio owner's contract. The
presentation route is also not the coherent presentation snapshot: the future
transaction owner publishes that snapshot before calling router release.

`NativeArcadeEventRoutePlan` retains source chronology and a route byte for
every event. Validation reconstructs the complete journal, checks its semantic
identity, and rejects a re-sealed wrong classification. Plans and reservation
tickets contain no pointers.

## Reservation protocol

Each nonempty destination supplies three operational callbacks:

1. `reserve` atomically accepts the complete chronological subsequence and
   returns an opaque sink token, or returns false while retaining nothing;
2. `cancel` is a void/cannot-fail rollback for a successful reservation; and
3. `release` is a void/cannot-fail publication of the complete reserved batch.

The router reserves gameplay, raw audio and presentation in that fixed order.
If a later reservation fails, every earlier one is cancelled in reverse order
and every router/ticket byte is restored. Empty routes need no binding and call
no callback. A sink whose reserve can partially succeed, or whose cancel or
release can fail, is not admissible.

On successful reserve the router owns one generation-stamped ticket. Stale,
double, cross-generation and post-release/cancel tickets fail without invoking
a sink. Generation exhaustion fails before any callback. Callback/context
pointers and opaque sink tokens are stored only in the operational lease; they
are excluded from the pointer-free route-state identity.

First initialization is checked and requires zero-initialized router storage.
`native_arcade_event_router_power_on` is not a reset escape hatch. The separate
reset operation accepts only a valid idle router and retains its generation;
both operations therefore fail while any sink callback is running. Release and
cancel dispatch from an immutable local lease snapshot, so a reentrant callback
cannot suppress a later destination callback by mutating the public wrapper.

The required host order is:

1. build the complete journal and route plan;
2. reserve all nonempty route subsequences;
3. publish the validated gameplay working copy and coherent presentation
   snapshot under the host's enclosing atomic boundary; and
4. call `native_arcade_event_router_release` with the returned ticket.

If step 3 cannot publish, the host calls `native_arcade_event_router_cancel`
instead. The router deliberately cannot guess or perform step 3.

## Remaining holds

- No production sink implements this reservation interface yet.
- Raw sound-command interpretation and audio capacity ownership remain with the
  audio owner.
- The shared player body, swallowed-target coherence, total-respawn-failure
  consequence and the enclosing gameplay/presentation publication are still
  unresolved.
- A live `NativeGame` hook remains forbidden until those owners are reviewed.
