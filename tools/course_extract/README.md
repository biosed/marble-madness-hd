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

## Practice/Beginner dynamic owners

The reviewed mutable-terrain evidence is reproducible from the same assembled
image plus the user-supplied Atari System 1 BIOS archive:

```sh
python3 tools/course_extract/extract_dynamic_owners.py \
  --image /path/to/main68k.bin --bios-zip /path/to/atarisy1.zip \
  --out /tmp/dynamic_owners.json
```

The expected report SHA-256 is
`a0f4b7f67a8ed0f19d1199854c5376905dfb34f03d7fd9ff2c250c9942e10d33`;
its canonical semantic SHA-256 is
`442289c30e38b2f21cf7fe7899cc04f4cccb9fe2e7e6835f2da3649a2aa7fd0d`.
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
arithmetic shift. Eligible players drive that camera/playfield axis through
the signed high word of their packed `+0x20` progress field. For Beginner the
controller selects the minimum eligible `int16(y_high - x_high + 0x88)`; the
packed low word contains Z/cross-axis screen placement but is not read by the
stream controller.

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

The existing local MAME traces corroborate the unchanged owner state vectors,
generic patch writer, and timing (Beginner apex-to-apex cycles are 146--148
display frames around the exact 73-object-body program). They did not log
`$40097C` or an upper-bound crossing, so the verified 68010 instruction path,
not the trace, is the authority for the stream formula and inclusive bound.
