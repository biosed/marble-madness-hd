# Arcade terrain evidence tools

These tools decode and verify a user-supplied assembled 68010 image. The image,
RAM dumps, playfield dumps, and MAME logs remain local and are not repository
inputs or shipping-game assets.

Generate all six full physical domains and the hash manifest:

```sh
python3 tools/course_extract/arcade_terrain.py \
  --image /path/to/main68k.bin \
  --levels 0,1,2,3,4,5 \
  --out /tmp/arcade-terrain \
  --manifest /tmp/arcade-terrain-manifest.json
```

The physical domain contains one cell for every encoded staggered-grid vertex.
All-zero and mixed-zero quads are retained. `collision_triangle_mask` declares
both physical triangles independently of `visible_top_candidate_mask`, which is
only a conservative rendering candidate. World scale, the player-confinement
band, and inferred bar segments are metadata hypotheses and do not filter or
rewrite the exported geometry.

Runtime-owned terrain words are never defaulted to zero. Static decoding can
prove Intermediate's 66-word ROM copy. Practice references words 0..8,
Beginner 0..11, and Ultimate 0..111; without a matching runtime capture their
dependent corners remain JSON `null`. Each cell's
`dynamic_corner_word_indices` records the exact direct table word that owns
each physical corner in `P00,P10,P11,P01` order, and the manifest hashes those
bindings separately. A log or RAM dump can resolve only the words it actually
contains.

## Reproducibility evidence and limits

The committed manifest was generated from source-image SHA-256
`847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684`.
It contains no source bytes, decoded grids, or log rows. Re-generating it with
the command above must reproduce the per-level source-code, physical-corner,
collision-mask, and render-candidate hashes in
`arcade_terrain_manifest.json`. A different ROM revision is expected to produce
different hashes.

The locally discoverable captures provided these checks:

- Representative playfield/RAM dumps for all six levels matched every encoded
  index: 3,440; 4,644; 4,128; 4,644; 5,117; and 4,300 cells, respectively.
- The Ultimate RAM dump covered all 112 referenced runtime words. The CSV log
  format captured only 66 words per frame, so it cannot prove Ultimate words
  66..111. Those words remain unresolved in the static manifest.
- The explicit aggregate run set checked 69,693 grounded floor frames, 76,294
  16-word sampler frames, and 10 landings with zero mismatches and zero sampled
  unresolved frames. This is observed-path coverage, not exhaustive gameplay
  or renderer proof.

Verify explicit local inputs with:

```sh
python3 tools/course_extract/verify_ram.py \
  --image /path/to/main68k.bin --playfield /path/to/pf.bin \
  --ram /path/to/ram.bin --level 5

python3 tools/course_extract/verify_floor.py \
  --image /path/to/main68k.bin --log /path/to/log.csv --level 5
```

`aggregate.py --help` documents repeatable `LEVEL:RUN[,RUN...]` grouping. It
requires both the image and runs directory explicitly and fails when a named
capture is absent.

## Beginner terrain step rule

`NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS` runs the arcade's own terrain edge
rule from effective cell corners and the marble's Z. There is no per-edge data:
the preview builder only sets the bit, and only for Beginner, whose decoded
course is one origin patch of 64 Q int32 corner cells with a zero sentinel. It
replaces terrain risers, so the two cannot be combined. Words are the ROM's:
8 position words per cell, and raw heights absolute at `0x4000 + Q/8`.

- Edge flags and heights (ROM `0x1C676`): 0 flush, 1 and 2 neighbour high, 3 and
  4 this cell high; the even values have a flat neighbour and read one corner.
  East and South sample the far base, which sets each edge's eighths.
- Reflection (ROM `0x1B5C2`, axis restore `0x1B8B2..0x1B8DE`): a flag 1 or 2
  side fires only strictly inside its half cell, West `fa<4`, South `fb<4`, East
  `fa>4`, North `fb>4`, and only at `h>=4`. Eighth 4 never fires. A flag of 3 or
  4 at `h>=4` fires on the body that enters a higher cell. The corner rule uses
  bits 0..7 with heights H4..H7. Only velocity into the wall reflects: the axis
  restores to its earlier coordinate and that speed reverses, with no radius, no
  end cap and no lower Z limit, so a marble cannot pass under a deck.
- Lip (ROM `0x160F6`, table `0x2398C`): a flag 1 or 2 side with `0<=h<=3` inside
  its half cell holds Z at `[0,0,1,2]` below the edge, by the distance in eighths,
  unless the marble arrived from the opposite side of the cell.

The evaluator reads only the low 16 bits of each input word and each effective
corner, compares them as signed words, and wraps height arithmetic modulo 2^16,
as the 68010 does. The gameplay wrappers fail
closed: a world position or Z with no 16-bit word gets no reflection and no lip.

Replaying logged MAME bodies, driven by input only, through the production C
gave no flag, height or corner disagreement and no false reflection either way:
Beginner 271,786 compared bodies, 15,331 reflections; Practice 55,771 compared
bodies, 4,047 reflections. Bodies beside Beginner's moving terrain or in the ROM's
band-limit strip are excluded. Practice does not enable the rule; it keeps its
risers and proxies.

Known limits, each deliberate:

- Diagonal lip bits and the void-edge lip are left out. So is any lip exclusion
  for a marble that is airborne: the native support query has no such state.
- The separate `+/-0x2400` eighth-4 impulse is not added: no handler or order
  has been proved for it.
- The frozen preview has no dynamic B2 `y=56` wall. The rule reads the corner
  overlay, and that behaviour is tested at the course layer only.
- Beginner motion stays legacy, so a stopped axis steps back one 1/120 s tick
  rather than to the arcade's 30 Hz body start, and native Z is not ROM Z.
- The lip's arrival exclusion takes the previous cell from the support query's
  preferred face, which is where the marble last stood: one 1/120 s tick back
  on the ground. The arcade's is one 30 Hz body back, so the native exclusion
  needs about four times the speed to reach the half cell in one step. In the
  air the game keeps that face until the next contact, unlike the ROM's
  (`0x12202`), so a landing beside the last contact can skip one tick of lift. A
  face more than one cell away is ignored. Matching the arcade would need
  `native_game.c` to pass the body start.
- The lift is stateless. The ROM's lip state machine (`0x163A0..0x16650`,
  `0x163F6`, `0x12450`), with its remembered cell, sink and fall rules, is not
  ported: the marble is held only while the support query still finds a lip. A
  held marble's Z can therefore snap back to the floor word. At word (523,549),
  Z -136.375, moving west, the ROM has `h=3` and passes, while native has `h=4`
  and reflects. Likewise, native opens the x=65 ramp tip only at eighths 6 and
  7, while a live marble carried along the tip at held Z crossed at y=68.47.
- The player-confinement band (`0x122E0..0x12326`,
  `4 <= y_word - x_word + 0x88 <= 0x11C`) is not ported, so no restore or slide
  happens at its limit, and a marble can leave the band and fall.
- Mixed-zero cells are not snapped to a floor word in the native Z, where the ROM
  computes the floor numerically; the replay covers the evaluator only, since it
  feeds in ROM Z, and it does not exercise the native Z conversion.
- Side faces are not rendered by this rule, so low-side wedges remain visible.

## Practice/Beginner dynamic owners

The reviewed mutable-terrain evidence is reproducible from the same assembled
image plus the user-supplied Atari System 1 BIOS archive:

```sh
python3 tools/course_extract/extract_dynamic_owners.py \
  --image /path/to/main68k.bin --bios-zip /path/to/atarisy1.zip \
  --out /tmp/dynamic_owners.json
```

The expected report SHA-256 is
`ed5e5fab09ee1eeb68cdafe38f5484601896fb0ec9557305ab4f115b6f2fb58c`;
its canonical semantic SHA-256 is
`d79b77acb7cb916a3c4727b140512fdaa989139c5056081cd8812b7faed51246`.
Promote only that exact report into the ROM-free tracked semantic sidecar:

```sh
python3 tools/course_extract/promote_dynamic_owners.py \
  --image /path/to/main68k.bin --evidence /tmp/dynamic_owners.json \
  --stage-dir data/courses/review \
  --out data/courses/review/arcade_practice_beginner.dynamic.json --check
```

Neither tool writes ROM, RAM, screenshot, or MAME-log bytes into the output.

The report now closes the arcade `stream_position` evidence gate without
substituting the native camera. The compared value is a signed stream sector:

```text
int8(asr32(int16(playfield_scroll_axis) -
             int16(level_descriptor.word_0x10), 4))
```

The axis is kept sign-extended at `$40097C` (runtime low word `$40097E`), so
one sector is 16 raw axis units and negative values round down through an
arithmetic shift. The controller reads the signed word at player `+0x20`. It
is the low word of the packed projection whose long starts at `+0x1E`; it is
not the high word of a long starting at `+0x20`. `FUN_1B9CC` writes:

```text
player.+0x1e = int16(y_q19_high - x_q19_high + 0x88)
player.+0x20 = int16(axis + projected_z_high + 0x54 -
                     asr32(sign_extend16(x_q19_high) +
                           sign_extend16(y_q19_high), 1))
```

Normally `projected_z_high` is the signed high word of player Z. It is two
units higher only when the player byte at `+0x58` is `0x2f`, `0x30`, or
`0x31`, bit zero of `x_q19_high` is set, and the 68010 signed absolute X
velocity is strictly greater than `0x4000`. The similar `FUN_199D6` projection
is not a player writer: its two absolute-long callers iterate the object pool
at `$401890`.

The controller chooses the minimum eligible `+0x20` word for Practice and
Beginner. Its low/high dead-band thresholds are 72 and 168, step magnitudes
are 1, 2, and 4 raw units, and its asymmetric strict thresholds, hysteresis,
fallback target, modulo-512 phase, and inclusive axis bounds are recorded in
the sidecar. A rejected bound move restores the old phase and axis rather than
partially clamping. When inactive it polls on submitted-frame-counter multiples
of eight; when active it runs every 30-Hz ordinary object body. Because the
controller call precedes player physics in that body, it consumes the stored
prior-body projection, then that body's projection uses the updated axis.

Arcade X and Y are signed Q19 longs. Their signed high words locate collision
cells with `a = asr16(x_high,3)` and `b = asr16(y_high,3)` and retain subcell
fractions `x_high & 7`, `y_high & 7`. For the reviewed native Q24.8 cell
anchors `[a*64,b*64]`, identical axes and origin imply
`x_high = asr32(native_q_x,3)` and likewise for Y: negative conversion rounds
down, never toward zero. A cell `(a,b)` alone loses the subcell fraction and
does not supply Z, eligibility, or persistent controller state, so it cannot
drive an exact native implementation. The sidecar therefore continues to set
`native_stream_position_wired=false`.

Owner bounds are inclusive at both ends. Beginner is resident in sectors
`[13,40]`, not `[13,40)`: spawn occurs when the new sector equals either bound
and the old sector was outside the interval; deletion occurs only when a bound
is crossed outward. On ordinary bodies the prior terrain patch drains before
streaming and object update, so a newly queued patch is copied on the next
body. Full setup instead streams, updates, and drains in one setup call.

Every proved full-stage setup entry reinitializes the axis first, including
course advance and the new-race/re-entry path. The synthetic Practice/Beginner
setup transition is sector `-2 -> 0`; it spawns Practice's `[0,13]` owner but
not Beginner's `[13,40]` owner. Setup clears object slots and render queues,
not the dynamic word table, so old words remain frozen until a later owner
patch overwrites them. The exact cabinet-flow label for the alternate setup
caller remains deliberately unnamed. The promoted sidecar marks this arcade
mapping proved while leaving `native_stream_position_wired=false`; native code
must not approximate it from marble coordinates.

Local normal-setup MAME RAM vectors independently cross-check the player
projection formula without tracking RAM or log bytes: Practice
`x=140,y=140,z=16384,axis=-16144` produces and observes `+0x20 = 184`, and
Beginner `x=220,y=108,z=16378,axis=-16152` produces and observes `146`. The
existing traces also corroborate the unchanged owner state vectors, generic
patch writer, and timing (Beginner apex-to-apex cycles are 146--148 display
frames around the exact 73-object-body program). They did not capture a live
upper-bound crossing, so the fail-closed 68010 instruction path is the
authority for the inclusive owner bound.
