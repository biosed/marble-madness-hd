# Dormant later-race `FUN_13966` core

Status: exact ROM-free state-machine core, intentionally not a runtime binding
and intentionally absent from `NATIVE_OBJECTS`.

## Boundary

`native_arcade_later_layer_prepare()` copies all shared state and the one-call
raw-event sink into an address-bound opaque plan. It performs the complete
transition only in that scratch. `native_arcade_later_layer_commit()` then
requires the exact state, event and result slots, validates their complete
field-wise identities against the prepared snapshots, and publishes all three
or nothing. A failed commit leaves the plan reusable after an exact stale
source is restored. Plain plan copies, opaque-tail changes, aliases, malformed
Boolean bytes, stale state/event/result slots, capacity exhaustion and sequence
exhaustion fail before publication.

The result contains only the raw arcade command byte and transition facts.
Command interpretation, audio capacity, routing and playback are outside this
module.

## Decoded behavior

- Intermediate race 2 and Ultimate race 5 are exact no-effect branches.
- Silly race 4 emits raw `0x15` once for layer 5 and raw `0x16` once for layer
  6, using latch bits zero and one. It does not write the timer.
- Aerial race 3 emits raw `0x0F` once for layer 20. Layers 7 and 6 share latch
  bit one, emit raw `0x12` once and write timer 60.
- Every Aerial call scans both configured players. Active live layer 4 or 5
  activates the shared pool on the false-to-true edge. The exact 16-bit RNG is
  advanced three times, its low two bits choose one of four canonical variants,
  and all 36 records plus the final grid scratch are initialized from ROM-free
  tables decoded at `0x242C6`, `0x24326/356/386/3B6`, and `0x24406/42A/44E`.
- The true-to-false edge clears record `+2/+4/+5/+6`. Records whose `+2` was
  `-1` remove the first registry descriptor matching kind `0x29` and record
  index, reproducing `FUN_18F46`; record indices, opaque tails, selector, RNG
  and grid scratch remain unchanged.
- The 25 physical script slots are scanned without an early exit. Canonical
  state contains exactly one active tag `B/B/D/B/B/D` object for layers 30--35.
  A state-4 match emits raw `0x47/49/4B/4D/4F/51` and leaves the exact decoded
  tag-B or tag-D VM pointers and counters in state 2. The first transition
  prevents a later same-layer call from matching.
- Muting substitutes command zero but does not suppress the event or state
  transition. Canonical calls emit at most one raw event.

## Evidence and tests

The control flow is decoded from `FUN_13966` at `0x13966`, shared activation at
`0x186AC`, registry deletion at `0x18F46`, and grid scratch at `0x1BB28`. The
test target `native-arcade-later-layer-check` covers every one-shot/repeat,
unrelated latch bits, timer order, all 65,536 RNG seeds and all four variants,
the 36-record tables and final grid, activation/no-op/teardown, first/last
player behavior, first-match/absent registry deletion, all six script layers,
state-4/state-7 entry, TOTAL_FAILURE layer `FF`, mute, capacity/sequence
failure, stale snapshots, storage aliases, copied/tampered plans and retry
without double RNG or event consumption.

## Holds

This module does not establish canonical Intermediate/Aerial/Silly/Ultimate
course or runtime identities. It is not a placement callback, does not enlarge
the event journal, does not route events, and does not touch production state.
Those bindings, the two-entry layer-event journal schedule, router publication,
and live multi-body transaction remain separate owners.
