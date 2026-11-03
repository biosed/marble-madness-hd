# Native arcade player lifecycle value owner

Status: dormant exact value module. It is deliberately absent from
`NATIVE_OBJECTS`; no `NativeGame`, renderer, audio sink or live transaction
reads it.

`native_arcade_player_lifecycle` owns only the player values missing from
`NativeArcadeBody`: signed word `$20`, opaque longs `$22/$26`, the animation
cursor `$5A`, animation tick/rate `$5F/$60`, and an explicit recovery-active
bit. The last bit is essential: a fresh severity-zero landing has counters
`$56/$57 == 0/0` but remains in recovery for two following state-1 tails.

The raw `$5A` pointer is not retained. It is represented portably as a reviewed
sequence identity plus an entry index. This admits every cursor position in the
four sequences this lifecycle uses and rejects an index past its terminator.
The full animation body, including shatter sprite progression and its other raw
fields, is outside this owner.

The module does not embed another persistent player body. Every operation takes
the caller's `NativeArcadeBody` and lifecycle sidecar together, validates both,
works on copies, then publishes body, sidecar and result in one commit. The
explicit `native_arcade_player_lifecycle_stun_value` projection is the only
bridge to `ArcadeStunState`. It maps body counters `$56/$57` and the separate
active bit without inferring activity from the counters.

## Exact transitions

- The pre-integration floor gap is a wrapped signed-long subtraction and kills
  only when it is strictly greater than `0x100000`. It resets both Practice /
  Beginner sound channels, raises command `0x46`, sets `$57 = 0x65`, then takes
  placement mode 4. That special counter selects placement cue `0x3C`.
- Landing adds severity to `$57`, saturating at 127. The signed midpoint split
  is the existing `arcade_physics_add_stun` value boundary. A recoverable fresh
  landing selects the recovery-entry cursor, tick zero, rate two and command
  `0x39`; relanding in state 1 preserves those animation fields. Both paths
  then raise the common landing commands `0x46`, `0x5D`.
- A fatal landing consults signed word `$20`: inclusive `[-15, 239]` shatters;
  every other word places. Fatal state 1 or 5 first resets commands `0x3A`,
  `0x3B` and selects the recovery-reset cursor. Shatter then selects its own
  cursor, resets `$5F`, sets `$60 = 2` and raises command `0x38`. It preserves
  ordinary player `$18`; old state 6 has already changed `$18` to 3. Placement
  sets `$57 = 0x64`, so its cue is `0x3D`.
- The height-fall path additionally requires airborne support and a floor
  strictly below the player. The wrapped saved-ground minus current-Z distance
  must be strictly greater than `0x800000`. It uses `$57 = 0x64` and cue `0x3D`.
- State 1 decrements target first, then moves level toward that target. Reaching
  level zero clears state/cursor and raises reset commands before the exact
  orientation-body action. State 5 decrements only `$56`, with the same ordered
  completion. A state-5 body starting at zero completes immediately.
- A dispatcher hold can replace state 1 or 5 without clearing `$5A`; state-1
  recovery is treated as suspended while state 3 owns the body. A checked
  post-dispatch hold release clears `$22`, `$26` and that semantic recovery
  activity, but preserves the stale raw animation cursor exactly. Dispatcher
  award events remain in the dispatcher result and are not duplicated here.

Placement is a typed synchronous action because checkpoint selection, exact
floor lookup and live layer are owned elsewhere. The returned body contains all
placement fields this module owns (zero velocities, counters/tag/support and
hold longs, state 4), while X/Y/Z/layer remain their input placeholders until
the future transaction executes that action. Such a value is not publishable
on its own.

## Action capacity and later journal work

`NativeArcadePlayerActionResult` contains the external calls in exact execution
order and validates the entire sequence for its transition. Its exact maximum
is six actions: a fatal state-1/state-5 placement produces two reset commands,
placement mode 4, its cue, and the two landing commands. All producers use a
fresh local result; capacity or validation failure publishes no prefix and
changes no input value.

This result is independent of `native_arcade_event_journal`. The current
710-entry proof contains no lifecycle producer and is unchanged. In the
accepted two-player body schedule, lifecycle actions contribute at most six
entries per player, hence at most twelve per 30 Hz transaction. A successor
which journals these actions needs a distinct lifecycle-action union member and
must revise the schedule bound from 710 to at least 722 before hookup; transition
metadata, if stored as an additional entry rather than entry metadata, requires
a separate larger proof.

## Deliberate boundaries

There is no fixed-point barrier approximation, shared-body scheduler, placement
selector, state-7 swallowed animation, shatter animation body, sink mapping or
live hookup here. The outer transaction still owns exact floor queries,
checkpoint selection, Beginner layer bonus, state-branch ordering and atomic
publication. Calls on unsupported states, inactive players, malformed semantic
cursors/counters, a malformed dispatcher result, or the wrong tail fail closed.
