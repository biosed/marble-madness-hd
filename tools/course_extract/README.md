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
