# Native arcade player mode-4 placement

Status: dormant exact value owner. It is absent from `NATIVE_OBJECTS`; no live
gameplay, renderer, sound sink or transaction calls it.

`native_arcade_player_placement` composes the reviewed respawn selector,
canonical occupancy snapshot, progress layer owner, current-overlay floor query
and player lifecycle sidecar. Both public operations are copy-then-commit. A bad
descriptor, stale overlay, unresolved ordinary target floor, malformed state or
bad occupancy changes neither an input value nor the result object.

## Selector exhaustion is a value

The respawn selector's total failure is not an infrastructure failure. The ROM
preinitializes target X/Y to zero and layer to `0xFF`; after both searches are
exhausted, mode 4 consumes those values normally. Its terrain-cache lookup at
the origin takes the zero-fill path, so committed Z is zero independently of
Practice/Beginner corners or dynamic words. The result retains source
`NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE`, record `-1`, X/Y/Z zero and layer
`0xFF`. It still emits the ordinary or special placement cue selected by raw
counter `$57` and increments `$D2`.

This differs from a failed current-overlay floor query for an ordinary target.
That is an infrastructure failure and rolls back. A non-NULL overlay must prove
it is the asset-bound current snapshot even for the zero-fill result; `NULL` is
only the intentionally immutable course path.

## Exact mode-4 field order

The owner proves the following order and values:

1. Select a target using the saved progress quartet and fresh fixed-slot
   occupancy.
2. Prove its current floor before changing either live layer byte.
3. Commit target X/Y/Z and then the selected live layer to both body and
   progress.
4. Clear all velocities, `$56`, support `$36`, surface tag `$58` and history
   longs `$22/$26`.
5. Reset `$CA`; write the decoded eight signed-word values at `$74` and `$84`;
   clear all eight `$94` words.
6. Refresh the packed projection at `$1E/$20` from placed X/Y/Z and the signed
   scroll axis. Because history was just cleared, a changed nonzero projection
   moves the prior current long to `$22` and leaves `$26` zero. Equality with
   the prior current value leaves both history longs zero.
7. Select raw cue `0x3C` for `$57 == 0x65` or `0x3D` otherwise, clear the
   semantic `$5A` cursor and explicit recovery-active bit, enter state 4 and
   increment `$D2` with word wrapping. `$5F/$60` are preserved because mode 4
   does not write them.
   The future live transaction must place the separately held layer-side-effect
   boundary between step 6 and these final effects.

The module returns the placement cue but deliberately does not implement the
separately owned layer-side-effect routine. A future transaction must keep that
call between projection refresh and the returned cue without translating or
duplicating the already-applied placement fact.

## State-4 hold

Raw selector `$57 == 0x64` expands to 48 player bodies; `0x65` expands to 24.
Each body decrements the raw countdown. At zero, the caller-supplied fresh
occupancy snapshot tests the player's current X/Y with the exact strict
`0x70` radius. A free location clears planar velocity and releases to state 0.
An occupied location restores `$57 = 0x65` and synchronously reruns complete
mode 4 using the unchanged saved progress quartet. It may therefore choose a
different checkpoint; a saved layer `0xFF` repeats the decoded origin result.

The hold API owns the countdown and decision fields, not the sprite work done
inside the ROM's presentation routine. No presentation approximation is made.

## Deliberate boundaries

State 7 may enter mode 4 only after an enclosing transaction has validated the
swallowed-player/Slinky pair. This does not make state 7 valid for the general
player lifecycle owner. The module does not schedule Slinky slots, capture
event-time occupancy, validate target bijection, journal or route raw events,
map layer-side-effect sounds, or hook `NativeGame`. Those remain enclosing
transaction responsibilities.
