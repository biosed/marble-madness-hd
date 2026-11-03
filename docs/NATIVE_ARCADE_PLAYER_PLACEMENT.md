# Native arcade player mode-4 placement

Status: dormant exact value owner. It is absent from `NATIVE_OBJECTS`; no live
gameplay, renderer, sound sink or transaction calls it.

`native_arcade_player_placement` composes the reviewed runtime binding,
respawn selector, canonical occupancy snapshot, progress owner, dynamic-runtime
snapshot floor query and player lifecycle sidecar. There is deliberately no
one-shot placement API: every placement crosses a checked prepare/finalize seam
at the exact `FUN_13966` layer-side-effect position.

## One bound race authority

`native_arcade_player_placement_plan_bind()` is the one-time authority gate for
one player-owned plan slot. It calls `native_arcade_runtime_validate()` with
required `DYNAMIC | RESPAWN`, derives the table only from
`runtime->tables->respawn`, and accepts the live `NativeCourseDynamicRuntime`
owner rather than a caller-supplied overlay. The owner's sidecar pointer and
identity must equal the validated arcade runtime's dynamic sidecar. The bound
course/runtime/table/sidecar objects and all of their backing arrays are
immutable for the capability lifetime.

Binding walks and records the complete authority pointer graph: the course
descriptor, name, all ordinary arrays, extension and extension arrays; race
tables, region/respawn/dispatcher descriptors and their bytes/records; the
dynamic sidecar, programs, states, spans, state words, steps, bindings and
variants; and the live dynamic owner. Every retained range must be disjoint
from the destination plan before the capability is written. A fixed 64-range
capacity bounds this proof and fails closed; current canonical Practice and
Beginner need fewer than 48. Preparation then requires the exact same recorded
pointer/size graph and semantic binding values. This moves the exhaustive
immutable-data validation and large-range overlap proof out of the player-body
hot path without weakening atomic publication. The same one-time gate records
the exact plan, body, lifecycle, progress, placement-state, occupancy, result
and callback-scratch slots, their fixed sizes, and proves every slot pairwise
disjoint from every recorded authority range. Preparation and finalization use
bounded exact-pointer checks; callers cannot substitute a copied result over a
copied race table after certification.

Each prepare still copies a fresh current/previous dynamic snapshot internally.
Its exact floor overlay is constructed only from the sealed capability and
owned snapshot, so a forged lookup or `validate_current` function is never an
authority. This proves the canonical course/runtime/dynamic/table pair and
rejects Practice/Beginner cross-wires, mutated-and-resealed descriptors,
malformed courses, sidecar/token swaps and a NULL dynamic owner.

The sealed plan contains the complete by-value dynamic snapshot: sidecar
identity, current/previous publication generations, current/previous geometry
epochs and all 112 current plus 112 previous words. Finalization captures a
fresh snapshot from the same live owner and requires field-wise equality,
including sidecar pointer identity. A word change is rejected even when the
caller fails to advance an epoch; changes to previous words or any generation
are rejected as well.

Normal selector results are checked against the bound table. Their record index
must precede the sentinel and the record's cell-centre words, Q16 positions and
layer must exactly equal the result. `NEAREST` and `FALLBACK` remain distinct
selection sources. `TOTAL_FAILURE` is the one non-record result.

The placement test also pins the verify12 `tp2` `uj_0_20` witness end to end.
Its MAME pre-fall saved progress `(67,57,L3)` selects canonical Practice words
`(532,460,L3)` and the current floor query produces biased Q16 Z
`0x3fdc0000`, i.e. arcade `(66.5,57.5,-36)`. This proves the dormant
runtime-bound plan reaches the authoritative target that the old live native
path missed; it does not supply the enclosing transaction needed to hook that
plan into live gameplay.

## Selector exhaustion is a value

Total selection failure is not an infrastructure failure. The ROM
preinitializes target X/Y to zero and layer to `0xFF`; after both scans are
exhausted, mode 4 consumes those values normally. Its terrain-cache lookup at
the origin takes the zero-fill path, so committed Z is zero independently of
Practice/Beginner corners or dynamic words. The prepared target retains source
`NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE`, record `-1`, X/Y/Z zero and layer
`0xFF`.

The zero-fill consequence does not bypass infrastructure. Full runtime, course
and runtime-snapshot validation must succeed when the plan capability is bound;
preparation and finalization recheck that capability plus a fresh live snapshot
before publication. This remains
different from an unresolved ordinary target floor, which aborts preparation.

## Checked layer-side-effect seam

`native_arcade_player_place_mode4_prepare()` works entirely in a sealed pending
plan. It leaves body, lifecycle, progress, placement state and any eventual
result untouched while it performs the proved prefix:

1. Select and table-check the target from saved progress and fixed-slot
   occupancy.
2. Prove the current floor before changing either prepared live-layer byte.
3. Place prepared X/Y/Z and live layer.
4. Clear velocities, `$56`, support `$36`, surface tag `$58` and `$22/$26`.
5. Reset `$CA`, write the eight decoded `$74/$84` words and clear `$94`.
6. Refresh `$1E/$20`; a changed nonzero projection shifts cleared `$22` to
   `$26`, prior current to `$22`, then installs the new current projection.

`native_arcade_player_placement_plan_view()` exposes read-only prepared body,
lifecycle, progress and placement state for the separately owned side effect in
the caller's transaction scratch. At this point the cue has not been selected,
the semantic `$5A` cursor has not been cleared, state 4 has not been entered and
`$D2` has not advanced. The view also exposes the sealed canonical runtime race,
runtime identity and race-table identity. The current `FUN_13966` audit proves
that Practice race 0 and Beginner race 1 fail its race-4/race-3 gates and have
no side effects. An exact P/B no-op callback can therefore validate these three
view values without trusting caller-supplied race claims. The callback remains
mandatory: later races are not no-ops and this module does not skip the seam.

`native_arcade_player_placement_finalize()` requires a non-NULL side-effect
callback for `PLACED` and `RETRIED`. It marks the plan busy against reentry,
invokes the callback synchronously, restores/rejects callback mutation of the
plan or placement inputs, restores the result on every veto or later failure,
and revalidates the seal, unchanged inputs, authority capability and full live
snapshot. Only
a successful callback permits the tail: select
cue `0x3C` for `$57 == 0x65` or `0x3D` otherwise, clear semantic `$5A` and
recovery activity, enter state 4, wrap-increment `$D2`, and publish all values
plus the result together. `$5F/$60` remain preserved. Callback failure leaves
the pending plan reusable and publishes no cue, field or result prefix. Success
consumes the pending operation but retains the bound authority capability for
the next player body.

At capability binding, all fixed public slots are pairwise disjoint and are
disjoint from every direct and transitively reachable authority range described
above. Exact aliases and partial overlaps are rejected; adjacent ranges are
accepted. The portable overlap check is O(n+m): it compares the right start
with each non-one-past left byte and the left start with each non-one-past right
byte. It never orders unrelated C pointers. The certified plan-slot identity
also makes a byte-for-byte copied capability stale. Each prepare requires the
exact certified input slots; finalization requires the exact certified output
and callback-context slots. Thus binding or consuming a plan cannot erase an
aliased authority or public output.

A plan accepts at most one pending operation. Mode-4 and hold preparation both
reject an existing pending operation before changing any byte, including
same-kind and cross-kind replacement attempts. Binding/rebinding likewise
rejects pending, busy, stale or forged capabilities without discarding the
original operation. A successful finalization consumes only that operation;
the authentic idle capability can then be reused or deliberately rebound.

The optimized test pins complete prepare/finalize body latency for ordinary
placement and both 48/24-body holds with one- and two-player occupancy below
70 microseconds per player, comfortably below one percent of an 8.33 ms body
budget. Exhaustive graph certification is intentionally outside that body-time
measurement.

The plan seal contains only explicit fixed-width semantic fields: binding
identities, authority range sizes, every snapshot scalar/word and every owned
value field. It does not
hash raw data-pointer or function-pointer object representations, padding, or
operational addresses. Live pointers are instead checked for exact equality to
the certified graph and through their semantic sidecar/table relationships.
Guarantees therefore concern semantic mutation, not incidental byte
representations.

The callback context is one of the fixed certified slots and is itself proved
disjoint from every authority and module-owned public output. The callback's
external changes must stay within that caller-owned transaction scratch. If
later publication fails, the enclosing transaction discards the scratch; this
module neither guesses nor owns the contents of `FUN_13966`.

## State-4 hold

Raw `$57 == 0x64` expands to 48 player bodies; `0x65` expands to 24. Each
`hold_prepare()` consumes the caller's fresh canonical occupancy snapshot while
leaving public player values untouched. A nonzero countdown produces a sealed
`HOLDING` plan; a free zero-body location produces `RELEASED`. These transitions
reject a side-effect callback and publish only through finalization.

An occupied zero-body location restores `$57 = 0x65` and prepares the complete
mode-4 prefix using the same event-time occupancy snapshot and unchanged saved
progress quartet. It returns a `RETRIED` plan which requires the layer-effect
callback; no alternate API can publish its cue/state/counter tail. A later body
must receive a newly captured occupancy snapshot, so a freed origin can release.

## Deliberate boundaries

State 7 may prepare mode 4 only after an enclosing transaction has validated
the swallowed-player/Slinky pair. This does not make state 7 valid for the
general lifecycle owner. The module does not schedule Slinky slots, capture
event-time occupancy itself, validate target bijection, implement `FUN_13966`,
journal or route raw events, map audio, or hook `NativeGame`. Those remain
enclosing transaction responsibilities.
