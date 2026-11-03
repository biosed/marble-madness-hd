# Authoritative arcade transaction contract

Status: audited integration design. This document does **not** authorize a
`NativeGame` hook. The executable tests are contract witnesses over reviewed
pure APIs and deterministic scheduler fixtures; because no production
transaction calls them, they are not implementation proof of live ordering.

Current main already contains the dormant canonical dispatcher descriptors,
slot/timer lifecycle and generation-wrap coverage from `b5775ac`/`20e2a14`.
`5b3b275` also seals the per-race dispatcher descriptor into the immutable
runtime binding. Production still links descriptor data only; the contract-test
target explicitly links the dormant lifecycle object so it exercises the real
transition, snapshot and pending-publication APIs without creating a live
reader.

## One owner, one commit

An exact arcade race needs one persistent state owner. It must contain the
stream controller, dynamic runtime, actor pools, per-player progress, per-mover
dispatcher timers, dispatcher-slot lifecycle, spawn generations and a raw
event journal. The player is not stored as a second persistent
`NativeArcadeBody`: import the authoritative Q19/Q16 planar, vertical,
support/stun and progress fields once, run the complete body, and export once.
Steelies remain the two embedded actor bodies.

Each 30 Hz transaction runs on a value working copy. No state becomes visible
to `NativeGame`, rendering or audio until every module call, exact floor query,
state validator and event-routing capacity check succeeds. Failure discards the
working copy and journal. This is required, not defensive ornament: actor
functions can mutate their pool and then set `events.overflowed`, while the
current `NativeGame` event sink silently drops after 32 entries.

"Publish" below always means assignment of the fully validated working state,
not an event callback. A transaction never exposes a half-run player, actor,
stream, dynamic table, timer or generation to a reader.

## Outer 30 Hz order

The following order is supported by the stream/dynamic harness, actor public
contracts, dispatcher body-order decode and occupancy audit.

1. Validate the immutable race descriptor and the source mutable state.
2. Prepare the stream plan from its stored prior projections and current player
   records. Copy a **pre-tick** current/previous 112-word dynamic snapshot.
3. Bind the actor ground resolver to the pre-tick current overlay and apply the
   old-to-new sector edge to `native_arcade_actors_stream`. Steelie and Slinky
   spawns query ground synchronously here. Check the resolver's sticky fault and
   actor-event overflow immediately; either failure rejects the working copy
   before any dynamic tick.
4. On the same stream edge, after the actor pool streamers, run dispatcher-slot
   transition. Allocation is record-order/first-free, occurs before removal,
   sets `active=1`, and retains that physical slot's prior X/Y/Z/tag while
   `pending_spawn` is true. Capture the immutable 25-object player-visible slot
   snapshot now. The decoded call chain has another, separately unowned stream
   stage between actor streaming and slot transition; this contract fixes their
   relative order but does not invent that missing stage.
5. Feed the stream-plan output to the dynamic runtime and execute four 120 Hz
   sub-ticks. Only the fourth executes the 30 Hz object body; that body first
   drains its prior pending patch and then queues this body's owner update.
   Commit the stream plan.
6. Copy a distinct **post-tick** dynamic snapshot and rebind every subsequent
   exact-floor consumer to its current overlay. A real streamed-owner fixture
   proves that pre- and post-tick geometry epochs/floors can differ. The
   player-visible dispatcher-slot snapshot remains the pre-publication value.
7. Run player bodies in array order P0 then P1, using the post-tick floor and
   the one captured dispatcher-slot snapshot.
8. Run Steelie slots B0 then B1 with the same post-tick floor and slot snapshot.
   `native_arcade_steelie_think` runs first; only a true result enters the shared
   marble body.
9. Run physical Slinky slots S0 through S3, after every player and Steelie body,
   on the post-tick floor. `native_arcade_slinky_body_slot` is the checked
   event-time seam; if a slot emits `MARBLE_RESPAWN`, its placement must be
   consumed synchronously from the then-current occupancy before advancing the
   next slot. The four slot batches remain one logical Slinky-body journal
   batch. `native_arcade_slinkies_body` is the byte-equivalent convenience
   wrapper only for callers which do not need that seam.
10. At the later script-slot stage, call
    `native_arcade_dispatch_slots_publish_pending`. This replaces retained
    fields with record constants for the next body; it cannot retroactively
    change the immutable snapshot seen by this body's movers.
11. Refresh stream projections from final player values for the next 30 Hz
    transaction. Validate the complete working state, including
    `native_arcade_swallow_coherence_valid`, and preflight every route. Atomically
    publish gameplay and render snapshots, then release the reserved, cannot-fail
    event batches in chronological order.

Full-stage setup is the corresponding special case: dynamic setup drains its
setup patch first, then the synthetic actor edge uses a snapshot of that
coherent setup state; dispatcher-slot setup performs its specified clear,
`-2 -> 0` transition and pending publication before the first player body.

The initial one-player milestone still uses P0, B0, B1 and all Slinky slots in
that order. P1 remains covered by pure two-player tests, but no second native
controller/camera/HUD/respawn path has been approved.

## One shared marble body

For a normal player or Steelie mover, the reviewed inner order is:

1. Players only: if raw state is 0, 1, 5 or 7 and support is 0, atomically save
   live layer, signed cells and grounded Q16 Z before physics. State 7 then
   takes a frozen swallowed branch and skips integration, dispatcher, contacts,
   region, support and lifecycle tails; that branch is not yet implemented.
2. Save body-start X/Y/Z. Apply the pre-integration floor-gap kill, then
   integrate X/Y/Z.
3. Resolve diagonal confinement and terrain walls.
4. Capture canonical occupancy immediately before dispatcher evaluation and
   adapt it to the dense dispatcher view. Apply dispatcher events in returned
   order; an `end_body` player stops here. Recompute the grid only when
   `grid_dirty`, otherwise retain the returned grid words.
5. Run marble contact. Players then run Slinky contact and first-match region
   departure. A layer change updates the one progress owner; it is not a
   geometric patch layer and has no floor-query input.
6. Query exact floor from the transaction's post-tick dynamic snapshot, resolve
   support, apply the large Z-change airborne rule, then take exactly one air
   branch: landing or fall check, never both.
7. Apply drag only for the grounded result. Publish this mover to the working
   arrays before the next mover starts.

Fresh occupancy therefore has observable publication boundaries: P1 sees P0's
committed body; B0 sees both committed players and both pre-Steelie bodies; B1
sees B0's committed body. The identified player or Steelie is removed from the
dense adapter because dispatcher counts a live Steelie mover separately.
Slinkies are occupants but are not shared-marble dispatcher movers.

The actor ground callback currently has no failure channel. The accepted
interim adapter owns one immutable snapshot and records a sticky query fault in
transaction context; the caller checks it immediately after each actor entry
point and rejects the entire working copy. Its returned dummy height is never
committable. A boolean/out-parameter actor API remains the cleaner successor.
The contract fixture calls the real asset-bound snapshot floor API and proves a
cross-course failure mutates only the discarded actor copy.

## Holds and respawn are different paths

Player dispatcher state 3 is the teleport hold. It runs
`native_arcade_dispatch_hold_body` only: position and velocity remain frozen;
normal integration, occupancy dispatch, contacts, region, support, landing and
drag do not run. A nonzero tag decrements its private `$59` timer. At zero it
clears tag/state, reports `hold_released`, and may emit the funnel/throat award.
A zero tag never releases, matching the decoded ROM. Steelies have no state-3
hold branch; the currently unreachable throat case must fail validation rather
than borrow the player path.

Death/placement state 4 is separate. Ordinary player respawn does not reset
stream, terrain dynamics or actor pools. Selection uses the saved progress
quartet and a fresh fixed-slot occupancy snapshot. Placement queries current
exact floor **before** committing the target live layer. Other bodies continue
during the hold, so hold-end occupancy is captured afresh while the saved
query remains unchanged. The decoded total-failure target `(0,0,layer FF)` is
known, but its downstream gameplay consequence is not; production must keep
that branch on HOLD rather than silently mapping it to the generic checkpoint.

## Events, rollback and presentation

The raw journal must preserve call order across actor stream edges, every
dispatcher result, contacts/landing, Steelie/Slinky bodies and progress/finish.
Do not send raw sound commands through `NativeGameEvent`, and do not infer
gameplay mutations from presentation events. Sound commands, authoritative
gameplay actions and presentation impulses need distinct routing types with one
chronological sequence number.

Each producer writes a fresh local result. After the producer succeeds, the
owner checks its overflow indicator and reserves enough room in the transaction
journal before appending in producer order. If either check fails, the entire
working copy is discarded; no prefix is routed. After the last body, routing
first preflights or reserves every destination queue. Gameplay state is
published only if every destination can accept its complete subsequence; the
reserved batches are released only after that state and its render snapshot are
visible. A sink API which can fail after partially enqueueing is not an
admissible router.

The dormant multi-sink reservation/release boundary is specified in
`NATIVE_ARCADE_EVENT_ROUTER.md`, but no production gameplay, presentation or
raw-audio sink implements it. Live routing therefore remains **HOLD**; the
value router is not approval to approximate a sink with the current
presentation queue.

`NATIVE_ARCADE_DISPATCH_EVENT_CAPACITY` is 80 for one call,
`NATIVE_ARCADE_ACTOR_EVENT_CAPACITY` is 32, and `NATIVE_GAME_MAX_EVENTS` is 32.
Thus the current sink is not a proved transaction journal even before multiple
movers are combined. The actor module explicitly demonstrates mutation plus an
overflow flag. The eventual owner must either prove a tighter bound from the
compiled Practice/Beginner dispatcher tables or use a larger checked journal;
in both cases route capacity is checked before publishing state. No gameplay
event may be silently dropped.

Render identity is `{kind, slot, spawn_generation}`. Generation increments on
each absent-to-live transition and is published only with the committed state,
so a despawn/reuse cannot interpolate across identities. The render snapshot is
taken after Slinkies have run. Hidden state-3 players require explicit
presentation ownership; neither the legacy hazards nor a mutable copy of actor
state may stand in for it.

## Lifecycle matrix

Rows and cells marked **owner policy** are integration requirements rather than
decoded behavior. The dormant presentation timeline is now landed; wiring its
reset/publication boundary into the transaction remains **HOLD**.

| Transition | Stream | Dynamic words | Actors/dispatcher slots | Player progress | Tags/generations |
| --- | --- | --- | --- | --- | --- |
| Power-on/new `NativeGame` | power-on | power-on clears | initialize | clear | **owner policy:** clear transaction timers; presentation timeline power-on |
| **Owner-policy boundary:** direct race setup/restart | setup, submitted counter cleared | setup retains the global word table/generation, rebuilds owners and drains setup patches | reinitialize and apply synthetic `-2 -> 0` stream edge | live layer 0; saved quartet preserved by setup rule | **owner policy:** clear mover timers; capture the coherent post-Slinky candidate and call `timeline_reset` |
| **Owner-policy boundary:** course advance | setup, submitted counter carried | retain the global word table/generation, bind next sidecar, rebuild owners and drain setup patches | reinitialize for next race | live layer 0; saved quartet preserved | **owner policy:** clear mover timers; capture the coherent post-Slinky candidate and call `timeline_reset` |
| Ordinary player respawn | unchanged | unchanged | unchanged and still ticking | reuse saved quartet; commit selected live layer after floor | only that player's placement/hold state changes |
| One 30 Hz body | prepare/commit, then final projection refresh | pre-tick snapshot; four sub-ticks; post-tick snapshot | actor stream; slot transition/snapshot; players; Steelies; Slinkies; pending-slot publication | save/depart/place at the ordered points above | **owner policy:** publish only on atomic commit |

The exact distinction between process power-on and a user-created fresh game is
already represented by `native_game_init`; implementation must not accidentally
carry runtime state between separate game objects.

The word-table/counter/progress cells in this matrix are proved by the current
runtime and binding tests. Timer clearing is required per-race ownership. The
landed presentation owner requires `timeline_reset` on race or player-count
boundaries and `timeline_publish` otherwise; the future transaction must pair
that publication atomically with gameplay. An ordinary respawn never takes
either full-setup row or resets the timeline.

## Remaining gates before a live hook

1. The dormant transaction owner must value-own the already-landed dispatcher
   slots and P0/P1/B0/B1 timers, validate them against the descriptor already
   sealed into the immutable race binding, and apply the ordered lifecycle
   calls above. No dispatcher import or descriptor-binding successor remains.
2. The production owner must implement the specified sticky actor-floor fault
   context (or replace the callback with a boolean/out-parameter API); a dummy
   height without an immediately checked fault is forbidden.
3. The dormant raw-event union and checked chronological 710-entry capacity are
   specified in `NATIVE_ARCADE_EVENT_JOURNAL.md`. It remains outside production.
   The dormant all-or-nothing router is specified in
   `NATIVE_ARCADE_EVENT_ROUTER.md`; production reservation sinks are still
   missing, and the current 32-entry presentation sink is not one.
4. The stable swallowed-player/Slinky relation and checked per-slot event-time
   seam are now explicit dormant actor APIs. A later player or Steelie may
   ordinarily hit the state-7 target without releasing it; a qualifying crush
   publishes the exact state-2 SHATTER body/lifecycle while its canonical
   state-5 owner remains. Owner completion then consumes mode-4 placement
   synchronously and publishes target/owner state 4/3. Live capture remains
   HOLD on the state-7 save/frozen player branch, that ordered contact and
   placement composition, and one enclosing gameplay/presentation transaction.
   Presentation must not duplicate the Slinky target.
5. Practice bar sound, finish/Wand ownership and total-failure consequence must
   remain separate decisions.

The smallest safe implementation successor is a dormant copy-on-write
transaction core which owns both dynamic snapshots, sticky floor status, the
state and raw journal; consumes the landed validated dispatcher table and
presentation-generation owner; and replays one synthetic Beginner
P0/B0/B1/Slinky body. `NativeGame` hookup follows only after that core passes
exact ordering, rollback and hash twins.
