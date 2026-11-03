# Native arcade raw-event journal

Status: dormant value module. It is not part of `NATIVE_OBJECTS`, has no
`NativeGame` reader and owns no sink.

`native_arcade_event_journal` is the chronological transaction-local store for
the raw outputs which already have reviewed value producers:

- `NativeArcadeActorEvents`, including raw sound-command bytes, with the actor
  producer's `overflowed` flag checked before any entry is copied;
- the event subsequence of each `NativeArcadeDispatchResult`, whose producer has
  a source-proved 80-entry capacity and no overflow flag;
- an actual `ArcadeSupportBodyResult` landing with its exact severity; and
- an actual `NativeArcadeRegionResult` layer-change or finish result.

Every entry carries one monotonic sequence number and the exact producer call
site/physical slot. Thus actor events raised by stream, player contacts,
Steelie think/contact/remove/landing/fall and the Slinky-pool body remain
distinguishable without interpreting their payload. Dispatcher, landing and
progress records use separate union tags. No callback, context, table, owner or
sink pointer occurs in an entry or in its field-wise identity. Inactive union
bytes, addresses and C padding do not participate in identity.

The 710-entry capacity is the sum of the existing producer capacities over the
accepted two-player transaction schedule: twelve 32-entry actor batches, four
80-entry dispatcher batches, two progress events and four landing events. The
checked append path remains authoritative: a malformed source, actor overflow,
source/slot mismatch, capacity shortage or sequence exhaustion leaves every
journal byte unchanged. A future owner which adds a producer or call must first
revise this proof or accept transaction rejection; it may not truncate.

The journal does not infer effects from raw values. In particular, an actor or
dispatcher sound byte remains a raw byte, a dispatcher award/removal remains
the exact dispatcher event, and a finish remains an exact progress result.
`NativeGameEvent` is not a raw-event adapter.

## Exact remaining holds

The following are still **HOLD**, not hidden behind this module:

1. There is no all-or-nothing multi-sink router or reservation token. A future
   router must classify separate authoritative-gameplay, audio-command and
   presentation subsequences, preflight the complete subsequence of every
   destination, and guarantee that release cannot partially fail.
2. `NativeGame`'s 32-entry presentation queue is neither a destination
   reservation API nor a journal. It silently drops at capacity and must not be
   used as the router preflight.
3. Raw sound-command mapping and the audio destination's capacity/ownership are
   intentionally absent. No Practice bar command or other missing sound
   semantics are invented here.
4. Gameplay and the coherent post-Slinky render snapshot must be published
   before reserved batches are released. No live copy-on-write transaction
   owner currently performs that publication boundary.
5. Finish/Wand ownership, swallowed-player/Slinky-target coherence and the
   total-respawn-failure consequence remain unresolved transaction policies.

Until those contracts exist, the journal is useful only to the dormant exact
transaction successor and focused tests. It must stay outside production and
must not be attached directly to audio, rendering or `NativeGame`.
