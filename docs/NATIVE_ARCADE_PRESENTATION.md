# Native arcade actor presentation boundary

Status: dormant and renderer-neutral. `NativeGame`, `RenderView`, and the GPU
renderer do not consume this module. It is deliberately absent from
`NATIVE_OBJECTS`; only its focused test target builds it.

## Evidence and visibility rules

The actor pools already own exact fixed slots and raw animation state:

- two Steelies, with `active == 2` and state `2` during the 32-frame shatter
  lifetime;
- four Slinkies, with exact animation id/cursor and the table-derived current
  bounding box; and
- one or two caller-owned marble bodies.

The draw decision at ROM `0x26506` is not `state == 3`. It suppresses the
marble/Steelie draw byte when all of these are true:

1. surface tag `$58` is nonzero and is not `0x0A`;
2. the transaction-owned tag timer `$59` is not `0xFF`; and
3. state `$1A` is not 9, 10, or 11.

This is why the state-3 tube hold disappears, but the state number alone is
not a valid presentation predicate. `$59` is not actor-pool state, so the
capture caller must supply one timer per player and Steelie.

Every present player/Steelie body bounds `support` to grounded/edge/airborne
0..2. Caller-owned player `active` is additionally bounded to the exact known
body values 0..3. The raw player state byte remains open deliberately: the
public actor API validates caller-owned players only by slot index, its header
does not enumerate the complete state machine, and the draw evidence itself
requires otherwise unnamed states 9 and 10 plus state 11. Restricting that byte
to the currently named constants would reject exact data.

Slinky state 5 keeps the Slinky visible through its swallow animation. The
captured player enters state 7 and is explicitly not drawn until the actor
finishes the transaction and requests respawn. Steelie state 2 remains present
as a shatter presentation until the actor pool frees its slot. Stream despawn
is absent immediately after the transaction.

The repository has no reviewed Slinky/Steelie sprite extraction, mesh,
orientation rule, material, or HD art mapping. The names themselves remain
inferred. The snapshot therefore publishes exact raw presentation values only;
it does not manufacture a visual state.

## Ownership contract

`native_arcade_presentation_capture` atomically copies one completed body
transaction into fixed order `P0, P1, B0, B1, S0..S3`. A captured candidate
has canonical publication generation zero and canonical zero spawn generation
in every entity; callers cannot nominate either number. It keeps X/Y in Q19
cells and Z in signed 16.16 arcade height. A future renderer-facing adapter,
not this module, owns conversion into world space.

The dispatcher/transaction owner captures only after the actor pool,
caller-owned bodies, and `$59` timers are coherent. The receiving timeline is
the sole owner of the nonzero monotonically increasing publication generation
and every per-slot spawn generation. A render identity is exactly
`{kind, slot, spawn_generation}`. The timeline retains a counter for all eight
fixed slots even while one is absent. It allocates a new incarnation on
absent-to-live, direct source-changing reuse, and reset/level epoch; ordinary
movement and state changes retain it.

It must receive every completed body publication without coalescing across an
actor lifecycle edge; that makes even same-source slot reuse observable as
live-to-absent-to-live.

The value snapshot contains no borrowed pointer or callback. Its identity
hashes every semantic field by name and byte order; struct padding and pointers
are excluded.

The timeline owns previous and current snapshots. An ordinary publication
accepts only an unnumbered candidate for the same race and player count, moves
the exact old current value to previous, and assigns current the next
generation. Publication or needed per-slot allocation wrap fails atomically.
Race/level changes and player-count changes use reset, which advances the
publication generation, gives every present entity a new spawn generation,
and makes previous/current the same publication. Interpolation is permitted
only when both slots are present, visible, and have the same full render
identity. Spawn, despawn, hide/unhide, swallow/respawn visibility changes, and
slot reuse snap to the current pose.

The snapshot records the state-7 player's hidden result and the state-5
Slinky's visible result, but does not publish `NativeArcadeSlinky.target`.
Proving that the swallowed player is the Slinky's selected target remains
delegated to the coherent per-body transaction owner and is a live-integration
HOLD, not an inference made here.

Actor events are intentionally not copied into this boundary. Event routing
and audio ownership remain separate; this module neither consumes nor emits a
sound command.

## HOLD before live rendering

- Do not attach this module to `NativeGame`, `RenderView`, or the renderer
  until the reviewed per-body transaction owner can capture one coherent
  candidate with its fresh occupancy and `$59` values, then publish it through
  the owning timeline without coalescing lifecycle edges.
- Do not claim swallowed-player/Slinky-target coherence until the transaction
  owner proves it at the capture boundary.
- Do not map the exact actor pools onto the mutable legacy hazard/singleton
  Steelie fields.
- Do not choose meshes, sprite tiles, orientation, materials, world-space
  conversion, effects, or HD art without reviewed evidence/design ownership.
- Do not route actor events or sound through this presentation snapshot.
- Reset the timeline explicitly on level/race/player-count change; never
  interpolate across one.
