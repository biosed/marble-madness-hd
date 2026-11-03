# Practice + Beginner conversion stage

This ROM-free bundle carries the independently checked arcade Practice and
Beginner physical terrain forward without pretending that either race is a
production `marble-course` asset.

`arcade_practice.course-stage.json` and `arcade_beginner.course-stage.json` contain every
declared physical cell, including all-zero, mixed-zero, and unresolved dynamic
cells. Physical corners use the corrected adjacent-vertex mapping and retain
raw arcade heights alongside the established native terrain transform:
cell anchor `[a*64,b*64]q`, `delta_z_q=(raw_height-0x4000)*8`, and literal raw
zero `-131072q`. Collision possible-plane masks and conservative visible top
candidates are separate. Every dynamic corner names its direct owner in the
runtime terrain table at `$40076E`.

## Reproduce

From the repository root, using the local assembled image whose SHA-256 is
`847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684`:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 \
  tools/course_extract/convert_practice_beginner.py \
  --image /path/to/main68k.bin

PYTHONDONTWRITEBYTECODE=1 python3 \
  tools/course_extract/convert_practice_beginner.py \
  --image /path/to/main68k.bin --check
```

If the old comparison candidates are locally available, their rejection audit
can also be recalculated rather than only checked against the compact tracked
counts and source hashes:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 \
  tools/course_extract/convert_practice_beginner.py \
  --image /path/to/main68k.bin \
  --legacy-candidate-dir ~/marblemadness-reference/candidate_json \
  --check
```

The generator imports the tracked hardened decoder. It writes no ROM, RAM,
playfield, log, disassembly, screenshot, material, or art data.

## What is ready

- Practice: 3,440 physical cells; 20 cells / 48 corner placements depend on
  runtime words 0..8.
- Beginner: 4,644 physical cells; 30 cells / 80 corner placements depend on
  runtime words 0..11.
- Static corners retain the independently checked adjacent-vertex physical
  mapping. Raw zero remains literal zero. Both collision planes remain
  possible independently from the nonzero-corner visible-top candidate.
- Practice P1 `[17,17]` and P2 `[16,18]` both have unresolved dynamic support.
  Beginner P1 `[27,13]` and P2 `[17,13]` are static and nonzero. The status is
  explicit so a coordinate alone cannot be mistaken for a usable spawn.
- The stage files strip the decoder's object list, region lines, inferred
  player band, inferred proxy bars, and all source addresses/codes.

`arcade_practice_beginner.native-map.json` is the next, still review-only,
promotion gate. It pins the conversion manifest, stage artifacts, and dynamic
sidecar review by SHA-256, reserves native terrain patch ID 0 for each course,
maps every reviewed `(a,b)` cell to the native row-major cell ID, and maps all
48/80 dynamic corners to exact native `(patch_id,cell_index,corner_index)`
targets. Reproduce or check it without a ROM:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 \
  tools/course_extract/promote_review_native_map.py

PYTHONDONTWRITEBYTECODE=1 python3 \
  tools/course_extract/promote_review_native_map.py --check
```

The map has no asset content hash, course pointer, material, region, goal,
route, wall, renderer update, or runtime wiring. Its unmapped cells are only
reserved IDs in the rectangular patch address space; this review artifact does
not assign them gameplay or render semantics.

The optional legacy candidate directory is used only for a fail-closed
rejection audit, after each stage artifact has already been built from the
tracked decoder. Core generation needs only the explicit assembled image and
the compact tracked audit fixture.
Injecting the candidate defaults makes all shared cells compare exactly (1,773
Practice; 2,416 Beginner), but also proves why those files cannot ship: they
omit 1,667/2,224 static all-zero physics cells and four Beginner dynamic cells
whose candidate default happens to decode to zero; add 67/41 mixed-zero fringe
cells outside the tracked encoded domain; and bake runtime terrain words.
Source-code occurrence counts also understate adjacent ownership: 12/20
dynamic vertices expand to 20 Practice cells (`A=15..18`, `B=15..19`) and 30
Beginner cells (`A=60..65`, `B=55..59`). Both Practice spawn cells are dynamic.

## Why native compiler output is absent

The exact Practice/Beginner startup, reset, mutation programs, and raw-word
corner variants are now tracked in the separate dynamic review artifact and
implemented by the unwired CPU/data sidecar. The native identity map closes
only the address translation needed to target those corners later. It does not
create the production asset whose immutable content hash the runtime sidecar
must match, and it does not publish live geometry to gameplay or rendering.

Marble/camera/collision scale acceptance, mixed-zero gameplay behavior, final
render topology/fascia, materials, regions, goals/routes, and object/bar/wall
behavior also remain unapproved. Only finish region-crossing lines are known;
Beginner's goal was not crossed in the independent runs. `marble-course` v1.1
can represent the required int32 raw-zero
sentinel and separate render masks once these gates close, but it cannot
truthfully encode unresolved corner values today. Therefore the manifest
records compiler output as blocked and the runtime remains unwired.

For ROM-free integration tests, the reviewed Practice terrain can be expanded
into an explicit 101x101 review fixture at a caller-selected temporary/build
path:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 \
  tools/course_extract/build_practice_review_fixture.py \
  --out build/review/practice.review-fixture.json
```

The wrapper pins the stage, native-map and dynamic-review hashes, preserves all
3,440 physical cells and 6,761 reserved void IDs, and carries the 48 dynamic
native corner targets. Its embedded `marble-course` candidate deliberately has
no route or goal. The production compiler is expected to reject it at that
gate; the fixture is not assigned to a `NativeLevel` and is never written into
the production course directory.

The older files under `~/marblemadness-reference/candidate_json` are comparison
evidence only, never geometry inputs: they bake runtime words, drop parts of
the full physical domain, and include metadata that has not met the production
evidence bar.
