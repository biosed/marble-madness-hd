# Contributing to Marble Madness: Native HD

Thanks for contributing! This project aims to keep all six classic races fast, deterministic, visually crisp, and **100% ROM-free**.

## Clean-Room / ROM-Free Policy

**Never commit, reference, or depend on any copyrighted ROM file, binary extract, or screenshot/sprite sheet derived from proprietary assets.**

- The build (`make`), test suite (`make check`), and runtime binary (`./build/marble-hd`) must remain completely self-contained.
- Only commit procedural generators, original GLSL shaders, C11 engine/game code, compiled-from-scratch geometry/metadata JSON, or original assets.

## Development Setup

Install a C11 compiler (`gcc` or `clang`), `make`, `pkg-config`, `python3`, `glslc`, and SDL3 development headers (`libsdl3-dev` / `SDL3-devel` on Linux, or `mingw-w64-ucrt-x86_64-{gcc,pkgconf,shaderc,sdl3,python}` + `make` in MSYS2 UCRT64 on Windows).

Build and run the full verification suite:

```sh
make -j8
make -j8 check
```

Every commit and pull request must pass `make -j8 check` with zero warnings (`-std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off`).

## Running Targeted Tests

To iterate quickly on a single subsystem without waiting for the entire suite:

```sh
./build/native-game-test        # Core gameplay, warps, respawns, hazards
./build/arcade-physics-test     # 30 Hz fixed-point physics
./build/hd-gpu-overlay-test     # CPU mesh builder & dynamic overlay contracts
./build/audio-engine-test       # Procedural spatial audio & RMS regression pins
SDL_AUDIODRIVER=dummy ./build/audio-smoke
sh tests/native_smoke.sh ./build/marble-hd
```

## Working with Shaders & Courses

- **Shaders (`shaders/*.vert`, `shaders/*.frag`)**: Compiled via `glslc` (see `render.mk`) into `build/shaders/*.spv` and embedded into `build/shaders_embedded.h` by `tools/pack_shaders.py`.
- **Course Data (`data/courses/arcade/*.course.json`)**: If you update course JSONs or generators (`tools/course_extract/build_arcade_courses.py`), regenerate cleanly and confirm `make check` (`tools/compile_courses.py --check`) passes.
- **Visual Verification Without a Desktop Session**:
  ```sh
  SDL_VIDEODRIVER=offscreen ./build/marble-hd \
    --level 3 --autoplay --steps 2900 --width 1280 --height 720 --preview /tmp/check.bmp
  ```

## Code Style & Quality

- Keep functions small, cohesive, and single-purpose. Avoid duplicating logic across helpers.
- Do **not** remove `-Werror` or `-ffp-contract=off` from `Makefile`. Deterministic physics tests depend on consistent IEEE/explicit contraction behavior across x86_64 and compiler versions.
- Prefer C11 standard library primitives over OS-specific extensions unless gated behind SDL3 APIs.
- Preserve existing comments explaining non-obvious physics or hardware invariants.

## Pull Request Checklist

1. Run `make clean && make -j8 && make -j8 check` locally and confirm exit code `0`.
2. If you touched `src/hd_gpu.c` or `shaders/`, capture and inspect offscreen screenshots on affected levels.
3. Confirm `git status` contains zero temporary files, `.nes`/ROM files, or debug artifacts.
4. Summarize your changes and verification results in the PR description.
