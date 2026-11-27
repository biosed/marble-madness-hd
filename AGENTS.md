# AGENTS.md

Operational guide for AI coding agents working on **Marble Madness: Native HD**. Follow every invariant below before editing code, shaders, courses, audio, or tests.

## 1. Hard Rules

1. **100% ROM-Free**: Never open, read, bundle, embed, or require any `.nes`, MAME ROM, or external copyrighted asset in `Makefile`, `render.mk`, `src/`, `tests/`, or `build/`. Ignore any local user ROM files in the workspace.
2. **Never Weaken Build Flags**: `Makefile` compiles with `-std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off`. Keep `-Werror` and `-ffp-contract=off` enabled at all times (`-ffp-contract=off` preserves bit-identical `state_hash` across CPUs/compilers).
3. **Never Alter Pinned Contracts to Hide Breakage**: If a unit test, hash check, RMS check, or mesh probe fails, diagnose the regression rather than relaxing assertions unless the user explicitly requested a breaking behavioral change.

## 2. Build, Test, and Visual Inspection Commands

- **Full build + full verification suite (required before any handoff/commit)**:
  ```sh
  make -j8 && make -j8 check
  ```
- **Targeted fast checks during iteration**:
  ```sh
  make -j8 build/native-game-test && ./build/native-game-test
  make -j8 build/hd-gpu-overlay-test && ./build/hd-gpu-overlay-test
  make -j8 build/audio-engine-test && ./build/audio-engine-test
  make -j8 build/marble-hd && sh tests/native_smoke.sh ./build/marble-hd
  ```
- **Deterministic headless 6-race gameplay check (`mode=2`, `falls=0` required)**:
  ```sh
  for lvl in 1 2 3 4 5 6; do
    ./build/marble-hd --headless --autoplay --level "$lvl" --steps 30000
  done
  ```
- **Headless Vulkan screenshot capture (no display server required)**:
  ```sh
  SDL_VIDEODRIVER=offscreen ./build/marble-hd \
    --level 3 --autoplay --steps 2900 --width 1280 --height 720 --preview /tmp/preview.bmp
  ```
  Useful env vars in `src/hd_gpu.c` for shader/asset visual inspection:
  - `MARBLE_POSE_PREVIEW=<cell_x>,<cell_y>[,<world_z>]`
  - `MARBLE_SPLASH_PREVIEW=...`
  - `MARBLE_FINISH_PREVIEW=...`, `MARBLE_HAZARD_PREVIEW=...`, `MARBLE_DIZZY_PREVIEW=1`

## 3. Repository Architecture & Ownership

| Path | Responsibility | Notes / Constraints |
| :--- | :--- | :--- |
| [`src/arcade_physics.c`](src/arcade_physics.c) | Core 30 Hz fixed-point physics, slopes, edge lips | Keep fixed-point math exact; run `arcade-physics-test` & `beginner-step-rule-test` |
| [`src/native_game.c`](src/native_game.c) | 120 Hz simulation loop, hazards, warps, respawns, `state_hash` | Simulation must never depend on audio, GPU, or wall-clock time |
| [`src/native_arcade_*.c`](src/native_arcade_progress.c) | Region progression, table respawns, stream camera, Steelies, Slinkies, dispatch | Guard against out-of-bounds cell/region reads; verify via `native-arcade-*-test` |
| [`src/render_view.h`](src/render_view.h) | Immutable simulation-to-renderer snapshot (`RenderView`) | Read-only boundary; never cache borrowed pointers or overlays across frames |
| [`src/hd_gpu.c`](src/hd_gpu.c), [`shaders/*`](shaders/course.frag) | SDL3 GPU / Vulkan HDR10 renderer, CPU course mesh builder, HUD | Preserve `level->has_arcade_race` gating on frozen preview tests |
| [`src/native_render.c`](src/native_render.c) | Fallback 2.5D vector renderer | Keep compiling cleanly with `-Werror` |
| [`src/audio_engine.c`](src/audio_engine.c), [`src/audio.c`](src/audio.c) | Procedural 7.1.4 spatial synthesizer & SDL/offline audio bridge | Append new `AeEventType` values **after** existing ordinals; audio must not mutate `NativeGame` |
| [`src/native_main.c`](src/native_main.c) | CLI parser, SDL3 host loop, autoplay controller, offline recording | Keep `--headless`, `--preview`, `--record-rgba`, `--bench` mutually exclusive |
| [`src/records.c`](src/records.c) | Persistent high scores & personal best clear times (`records.txt`) | Standard C11 file I/O with Windows-safe atomic overwrite; verify via `records-test` |
| [`data/courses/arcade/`](data/courses/arcade/) | Tracked ROM-free `marble-course` JSONs + dynamic sidecars | Compiled at build time into `build/generated/arcade/` via `tools/compile_courses.py` |
| [`tests/`](tests/native_game_test.c) | C unit tests, Python compiler checks, `native_smoke.sh` | Update or add targeted unit tests for every new gameplay/audio/mesh invariant |

## 4. Critical Engineering Invariants

1. **Frozen Preview Mesh Probe (`hd-gpu-overlay-test`)**:
   - `tests/hd_gpu_overlay_test.c` pins exact vertex counts, index counts, and content hashes on frozen preview fixtures where `level->has_arcade_race == false`.
   - Any procedural visual enhancement in `src/hd_gpu.c` meant for live races (parapet rails, warp funnels, catapult pads, finish flags, etc.) **must gate on `level != NULL && level->has_arcade_race`** unless intentionally updating frozen preview assets.
2. **Audio Engine Ordinal & RMS Stability (`audio-engine-test`)**:
   - `tests/audio_engine_test.c` pins MAME-calibrated RMS energy levels across `AeEventType` indices.
   - Always append new procedural `AeEventType` cues **after** `AE_EVENT_FALL_STOP` and keep `src/audio.c` read-only with respect to `NativeGame`.
3. **Course Coordinate & Terrain Conventions**:
   - Grid scale is `0.25` world meters per cell (`pos * 4.0f` = cell coordinate).
   - World Z increases **upward** (higher plateaus have larger/less-negative Z than lower floors; floor contacts use `marble_position.z - marble_radius`).
   - Do not synthesize geometry inside raw-zero / sentinel void gaps where no valid surface exists.
4. **Autoplay & Smoke Regression Guard**:
   - `tests/native_smoke.sh` verifies deterministic state hashes and expects all six arcade races to finish under `--autoplay` with `mode=2` (`GAME_FINISHED`) and `falls=0`. Any change to course geometry, hazards, physics, or warp bounds must keep all 6 races passing cleanly.
5. **Non-Cached Borrowed Overlay Views**:
   - `render_view_course_overlay()` validates semantic course hashes and generation epochs (`identity` / `generation`). Never retain pointers into `NativeCourseCornerOverlay` across simulation ticks.

## 5. Definition of Done

Before declaring a task finished:
1. Build and run `make -j8 && make -j8 check` and confirm `exit 0`.
2. If you changed visuals or shaders, inspect at least one offscreen rendered image (`--preview`) or video clip to confirm there are no shader compilation errors, z-fighting, clipping, or HUD regressions.
3. Verify `git status -s` is clean of untracked artifacts (`*.bmp`, `*.rgba`, `*.wav`, `__pycache__/`, ROMs).
