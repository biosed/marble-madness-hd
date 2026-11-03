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
   physical barriers, contacts, objects and early-removal decisions. The
   provided dormant `native_arcade_player_body_physical_continuation` owns the
   first part of that seam: Practice raw-zero sides and authored proxy boxes.
   It consumes hidden retained-terrain provenance, suppresses only a duplicate
   raw-zero face at an exact terrain midpoint tie, and calls the public grid
   resampler exactly once after a real restore. Beginner is a no-op. A larger
   callback may later compose contacts and objects after this continuation,
   but must return a grid that exactly describes its final body and must not
   change body-start coordinates or borrowed sampler authority.
6. Call the existing first-match region owner with saved PA/PB and final,
   possibly restored A/B. A layer result is committed only to the local copy;
   finish returns `NATIVE_ARCADE_PLAYER_BODY_FINISH_HOLD` without publication.
7. Resolve floor/support from the final grid/cache/triangle, then call the
   existing terrain-push owner with retained pre-reflection terrain evidence
   and the latest fractions.
8. Take fresh fast snapshots and compare every snapshot pointer identity,
   generation, geometry epoch, current word and previous word after the
   callback and immediately before publication. Publish the result once, only
   after the complete operation validates.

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

## Sealed binding and atomic boundary

`native_arcade_player_body_binding_init` is the one-time expensive gate. It
deep-validates the course/runtime/dynamic binding, then captures the complete
transitive immutable authority graph: every course descriptor and backing
array, the extension and its arrays, runtime and mutable dynamic runtime, the
sidecar program/state/span/word/step and corner binding/variant graph, and the
race-table region/respawn/dispatcher descriptors and backing data. Landing is
canonically absent in the currently validated runtime. Graph capacity failure
is explicit and publishes no capability.

The public binding is fixed-size, aligned opaque storage. Its self address,
certified slots, graph and seals exist only in the source-private
representation. Copying the bytes to another handle therefore fails address
binding, while callers cannot name and consistently repair paired seal fields
through the public API.

Binding also validates the fixed-point barrier provider once and stores its
course identity and geometry shape in paired private seals. The hot physical
continuation reconstructs that already-certified provider without repeating
course validation.

The binding certifies exact input, result, binding and optional callback
context slots against one another and against every authority range. Exact
aliases and both directions of partial overlap are rejected; exact adjacency
is accepted. The portable overlap check is O(n+m), using pointer equality
while scanning each range once. It neither orders unrelated pointers nor
hashes pointer or function-pointer representations.

The hot call accepts only those exact slot identities. It field-compares the
top descriptors, replays the bounded graph shape in sealed order before a
nested count can control a loop, and takes a by-value snapshot directly from
the certified dynamic runtime. Cache reload uses a private trusted overlay
lookup after one sampler/capability check, rather than repeating deep sidecar
validation for each of the nine neighbouring cells. The callback sampler is
also incomplete in the public API. Module-owned thread-local state admits only
the exact synchronously borrowed sampler address, and every external resample
checks the exact local snapshot pointer plus a complete current/previous word,
generation and epoch seal. A copied sampler or same-sidecar altered snapshot
is rejected before lookup.

The exact raw-zero suppression face set is never present in public scratch or
context. It is derived before terrain reflection from the exact classified
grid and terrain memory, sealed beside the exact borrowed sampler in nested
module-owned thread-local provenance, and restored across nested callbacks.
The exact post-terrain body is sealed with it; a callback-modified body runs
with no suppression rather than transferring certified faces to a different
contact. Mutating caller terrain bytes or callback grid bytes therefore cannot
forge or broaden suppression. This specifically preserves the `a2520_k32`
f2554 midpoint-four miss while f2556 still reflects before physical
continuation.

Every failure leaves the module-owned input and output fields unchanged. A
callback veto, malformed callback mutation, unresolved overlay, runtime
cross-wire, resealed cross-wire, stale live snapshot, finish, or early removal
therefore exposes no partial player state. Callback scratch is explicitly
caller-owned transaction storage and is not rolled back by this module. Its
certification is intentionally shallow: callback code may mutate only those
certified context bytes and its external scratch. Storing a pointer to
authority in opaque context and mutating through it, or mutating authority via
globals, or ordinary memory corruption of an opaque handle, violates the seam
contract and cannot be recursively policed or rolled back by C range
certification.

## Evidence and remaining HOLDs

The focused suite pins the decoded `a2520_k32` f2554/f2556 and run-up
f2641/f2643 bodies, including the strict reflection miss at midpoint four,
North/East push inclusion at four, retained North/South evidence, the
`0x2400` impulses, same-cell and crossing-cell cache behavior, X/Y/both-axis
restoration, and the restored-cell Practice finish-line case. It also composes
the final layer result directly with `native_arcade_region_departure`.
It also exercises every public slot against representative transitive course,
dynamic and race-table ranges, forged/copied/rebound capabilities, graph
overflow, callback mutation, stale snapshots and exact adjacency. On the
reference optimized test build, 1,000 complete persistent-binding bodies are
required to average below 83.3 microseconds per call, including a worst
callback that performs same-cell and crossing-cell resamples. Binding setup is
excluded from that hot-path bound; its 64 KiB overlap scan has a separate
bounded test.

The same suite composes the sealed physical continuation with both `a2520`
bodies, a standalone current-overlay raw-zero face, both axes of an authored
proxy endpoint cap, Beginner no-op behavior, one-resample accounting,
caller-forged terrain/grid bytes, copied/redirected samplers, stale snapshots
and output rollback. The optimized 1,000-body physical callback has the same
83.3 microsecond bound as the other body paths.

The following remain enclosing-transaction HOLDs and prevent live hookup:

- pre-terrain input and speed capping;
- player/Steelie contacts, actor/object dispatch and their event-capacity
  reservation after the now-owned raw-zero/proxy continuation;
- finish script/removal publication, progress save/placement, history refresh,
  lifecycle/journal/router publication and multi-body ordering;
- proof of how a callback implementation binds those independent owners into
  one larger atomic publication.

No qualifying live corner push using an inactive stale height has been
observed. Persistence of the inactive height words is statically decoded and
tested, but that residual behavioral witness is still absent. The sealed
midpoint provenance now prevents the Practice Y=64 raw-zero sphere face from
preempting the exact `a2520_k32` terrain reflection path; this does not close
the independent missing corner-push witness.
