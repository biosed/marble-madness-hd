# Exact fixed-point arcade barriers

`native_arcade_barrier` is the dormant fixed-point boundary between the shared
marble body and the decoded Practice/Beginner course barriers. It is not linked
into `marble-hd` and has no `NativeGame`, scheduler, renderer, audio or dynamic
runtime ownership.

The caller validates an immutable course once, then passes one immutable
**current** dynamic-overlay view and one post-integration body to each resolve.
X/Y position and velocity remain signed Q19 cells; Z position and velocity
remain signed Q16 raw-height values. Terrain/proxy decisions read the signed
high words seen by the 68010; retained raw-zero sides use the authoritative
full Q19 footprint and Q16 contact plane. Every restored axis copies the
complete saved body-start long and wrapped negation preserves all 32 velocity
bits. No float conversion is present.

The fixed order is the order documented for the shared body:

1. Run the exact terrain-step evaluator. A rule acts only when its velocity
   points into the rule, then restores that complete body-start axis and
   negates its complete velocity long.
2. On Practice, resolve retained physical raw-zero sides from the resulting
   body. A side exists only between a visible collidable high edge and an
   invisible collidable neighbor whose four current-overlay corners are the
   decoded zero sentinel. Its normal distance is `[0, 4 words)`, its tangent
   interval is strictly within four words of the cell edge, and the
   interpolated high edge must clear the Q16 contact plane by at least four
   raw-height words. Only low-to-high velocity responds. The complete saved
   normal axis is restored and the complete velocity long is negated
   immediately in row/column/side order, so each later side observes every
   earlier restore.
3. On Practice, scan the paired authored-wall proxy boxes from the resulting
   body. Bounds are exclusive. The authored wall axis always restores; the
   first/last eight-word endpoint caps add the tangent axis only for the
   decoded inward velocity sign. Accumulate axes across all boxes, then restore
   and negate each selected axis once.

The result separates terrain, raw-zero and proxy restore masks, reports their
union, and sets `grid_dirty` exactly when either X or Y was restored. The
caller must then recompute the body grid before dispatcher evaluation.

The player-body owner also uses a source-private post-terrain entry point. Its
exact suppressed-face identities are not a public barrier policy: they come
only from sealed retained-terrain provenance in the active body transaction.
This lets an exact midpoint terrain face keep authority over its duplicate
full-Q19 raw-zero footprint, while all standalone raw-zero sides and authored
proxies retain the same implementation and order. The public
`native_arcade_barrier_resolve` supplies no suppressed faces and is
behaviorally unchanged.

This provider deliberately does not run generic `CourseSurface` or floating
sphere-face collision. It accepts the current single-patch exact-support
contract, Beginner terrain steps, and Practice's paired proxy walls. Layered
patches, solid undersides, wall columns, unpaired authored walls and other
courses return typed unsupported results. A missing, stale, cross-course or
unresolved current overlay also fails closed. Provider initialization and body
resolution are copy-on-write: no output prefix is published on failure.

Live integration remains a HOLD for the future shared body and enclosing
copy-on-write transaction owner. This module supplies only its barrier step.
