# Dormant fixed-point player-body transaction

`native_arcade_player_body_transaction` is a copy-on-write owner for the
decoded terrain portion of one arcade player body. It is intentionally absent
from `NATIVE_OBJECTS` and does not replace the current floating-point live
sphere path.

## Owned order

One successful call performs these stages against one by-value
`NativeCourseDynamicSnapshot`:

1. Save all three body-start coordinates, integrate signed fixed-point X/Y
   with defined 32-bit wrap, apply the existing exact global diagonal
   confinement owner, then perform the support-state-specific wrapped Z step.
2. Sample signed high words, cells A/B, fractions FA/FB and the
   `FB >= FA` triangle. Reload the 16-word cache only when A or B changes.
3. Run the in-place `FUN_1C676` terrain classification. Flags and corner bits
   are cleared, active heights are overwritten, inactive height words remain,
   and Z is subtracted from every edge and corner height word.
4. Apply strict terrain reflection. Cardinal midpoint tests are `< 4` and
   `> 4`, clearance is at least four raw height words, a hit restores the
   complete saved axis and uses wrapped 32-bit negation. If either axis is
   restored, exactly one grid-only resample runs; terrain is not reclassified.
5. Invoke the sealed synchronous external-stage seam for independently owned
   physical barriers, contacts, objects and early-removal decisions. That seam
   can use `native_arcade_player_body_external_resample`, but must return a
   grid that exactly describes its final body and must not change body-start
   coordinates or borrowed sampler authority.
6. Call the existing first-match region owner with saved PA/PB and final,
   possibly restored A/B. A layer result is committed only to the local copy;
   finish returns `NATIVE_ARCADE_PLAYER_BODY_FINISH_HOLD` without publication.
7. Resolve floor/support from the final grid/cache/triangle, then call the
   existing terrain-push owner with retained pre-reflection terrain evidence
   and the latest fractions.
8. Rebind and compare every snapshot pointer identity, generation, geometry
   epoch, current word and previous word. Publish the result once, only after
   the complete operation validates.

The cache order is part of the API and test contract:

```text
(NW.P10, N.P00,    HERE.P01, W.P11)
(N.P10,  NE.P00,   E.P01,    HERE.P11)
(HERE.P10, E.P00,  SE.P01,   S.P11)
(W.P10,  HERE.P00, S.P01,    SW.P11)
```

Out-of-range cells and zero-sentinel corners contribute literal zero. The
result keeps the final grid and retained terrain memory in distinct fields and
sets `retained_terrain_provenance`; consumers must not reinterpret the terrain
heights as having been classified at the restored cell.

## Atomic boundary

Input, course, runtime, mutable dynamic runtime, callback scratch and output
ranges must be disjoint. Exact aliases, either direction of partial overlap,
and oversized callback scratch are rejected before dereferencing aliased
state. The portable overlap check uses pointer equality while scanning each
range once; it neither orders unrelated pointers nor hashes pointer or
function-pointer representations.

Every failure leaves the module-owned input and output fields unchanged. A
callback veto, malformed callback mutation, unresolved overlay, runtime
cross-wire, resealed cross-wire, stale live snapshot, finish, or early removal
therefore exposes no partial player state. Callback scratch is explicitly
caller-owned transaction storage and is not rolled back by this module.

## Evidence and remaining HOLDs

The focused suite pins the decoded `a2520_k32` f2554/f2556 and run-up
f2641/f2643 bodies, including the strict reflection miss at midpoint four,
North/East push inclusion at four, retained North/South evidence, the
`0x2400` impulses, same-cell and crossing-cell cache behavior, X/Y/both-axis
restoration, and the restored-cell Practice finish-line case. It also composes
the final layer result directly with `native_arcade_region_departure`.

The following remain enclosing-transaction HOLDs and prevent live hookup:

- pre-terrain input and speed capping;
- physical raw-zero sides, proxy walls, player/Steelie contacts, actor/object
  dispatch and their event-capacity reservation;
- finish script/removal publication, progress save/placement, history refresh,
  lifecycle/journal/router publication and multi-body ordering;
- proof of how a callback implementation binds those independent owners into
  one larger atomic publication.

No qualifying live corner push using an inactive stale height has been
observed. Persistence of the inactive height words is statically decoded and
tested, but that residual behavioral witness is still absent. In particular,
the current Practice raw-zero Y=64 sphere face must not be allowed to preempt
the exact `a2520_k32` terrain reflection path.
