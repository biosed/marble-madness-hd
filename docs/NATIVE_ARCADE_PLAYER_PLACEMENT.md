# Native arcade player mode-4 placement

Status: dormant exact value owner. It is absent from `NATIVE_OBJECTS`; no live
gameplay, renderer, sound sink or transaction calls it.

`native_arcade_player_placement` composes the reviewed runtime binding,
respawn selector, canonical occupancy snapshot, progress owner, dynamic-runtime
snapshot floor query and player lifecycle sidecar. There is deliberately no
one-shot placement API: every placement crosses a checked prepare/finalize seam
at the exact `FUN_13966` layer-side-effect position.

## One bound race authority

Preparation accepts a course and `NativeArcadeRuntime`, not an independently
supplied respawn table. It calls `native_arcade_runtime_validate()` with required
`DYNAMIC | RESPAWN`, derives the table only from
`runtime->tables->respawn`, and accepts the live `NativeCourseDynamicRuntime`
owner rather than a caller-supplied overlay. The owner's sidecar pointer and
identity must equal the validated arcade runtime's dynamic sidecar. Preparation
calls `native_course_dynamic_snapshot()` itself and derives the only floor
overlay from `native_course_dynamic_snapshot_overlay_current()` on that owned
copy. A forged lookup or `validate_current` function is therefore not an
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

The zero-fill consequence does not bypass infrastructure. Runtime, course and
runtime-snapshot validation must succeed before the total-failure target is
accepted, and finalization revalidates them before publication. This remains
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
`$D2` has not advanced.

`native_arcade_player_placement_finalize()` requires a non-NULL side-effect
callback for `PLACED` and `RETRIED`. It marks the plan busy against reentry,
invokes the callback synchronously, restores/rejects callback mutation of the
plan or placement inputs, restores the result on every veto or later failure,
and revalidates the seal, unchanged inputs and bound full runtime snapshot. Only
a successful callback permits the tail: select
cue `0x3C` for `$57 == 0x65` or `0x3D` otherwise, clear semantic `$5A` and
recovery activity, enter state 4, wrap-increment `$D2`, and publish all values
plus the result together. `$5F/$60` remain preserved. Callback failure leaves
the pending plan reusable and publishes no cue, field or result prefix.

Before either prepare writes its plan, the plan's storage must be disjoint from
body, lifecycle, progress, placement state, course, arcade runtime, dynamic
runtime and occupancy input storage. Before finalization reads or writes public
values, plan, body, lifecycle, progress, placement state and result ranges must
all be pairwise disjoint. Exact aliases and partial overlaps are rejected. The
portable check compares addresses byte by byte and does not order unrelated C
pointers. Thus consuming a successful plan cannot erase an aliased output.

The plan seal contains only explicit fixed-width semantic fields: binding
identities, every snapshot scalar/word and every owned value field. It does not
hash raw data-pointer or function-pointer object representations, padding, or
operational addresses. Live pointers are instead checked through their
validated semantic bindings and exact sidecar/table relationships. Guarantees
therefore concern semantic mutation, not incidental byte representations.

The callback's external changes must target caller-owned transaction scratch.
If later publication fails, the enclosing transaction discards that scratch;
this module neither guesses nor owns the contents of `FUN_13966`.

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
