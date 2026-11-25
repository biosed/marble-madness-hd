# Marble Madness: Native HD

A standalone Linux-native rebuild of all six Arcade *Marble Madness* races (`Practice`, `Beginner`, `Intermediate`, `Aerial`, `Silly`, and `Ultimate`) in C11 and SDL3. The shipping executable uses its own deterministic 120 Hz/30 Hz simulation, fixed-point arcade physics, ROM-free compiled course/dynamic data, Vulkan HDR10 renderer (with a 2.5D vector fallback), and 7.1/5.1/stereo/binaural spatial audio engine. It does **not** load, embed, emulate, or require any ROM at build or runtime.

## Build and play

Requirements: a C11 compiler, `pkg-config`, SDL3 development files, Python 3, and `glslc` (for Vulkan shaders).

```sh
make -j8
./build/marble-hd
```

Controls:

- Arrow keys, WASD, or mouse/trackball: roll
- Enter or Space: start / advance to the next race / replay
- Number keys `1`–`6`: select Practice, Beginner, Intermediate, Aerial, Silly, or Ultimate before a race
- `R`: restart the current race
- `Escape`: quit

After finishing a race, pressing Enter or Space advances to the next race and carries remaining seconds forward alongside the next race's time allowance. Selecting a race directly starts with its fixed standalone allowance.

## Verification and preview

```sh
make -j8 check
./build/marble-hd --headless --steps 1200
./build/marble-hd --headless --autoplay --level 6 --steps 30000
```

Render a deterministic offscreen BMP preview without a desktop session:

```sh
SDL_VIDEODRIVER=offscreen ./build/marble-hd \
  --level 1 --steps 480 --preview /tmp/marble-native.bmp
```

CLI options:

- `--level N`: select race `1`–`6` (default `1`)
- `--autoplay`: run the native course-following controller
- `--headless` / `--steps N`: run fixed 120 Hz simulation steps without opening a window
- `--camera arcade|wide|legacy`: select framing profile (default `arcade`)
- `--preset low|default|high`: select Vulkan rendering quality preset
- `--fullscreen`: start borderless fullscreen
- `--bench` / `--bench-frames N`: run the offscreen GPU benchmark
- `--arcade-preview practice|beginner`: run the frozen terrain preview fixtures

## Architecture

- [`data/courses/arcade/`](data/courses/arcade/): tracked ROM-free `marble-course` JSON course geometry and dynamic terrain program sidecars for all six Arcade races (`tools/compile_courses.py` and `tools/course_extract/compile_arcade_courses_dynamic.py` compile them into `build/generated/arcade/`).
- [`src/arcade_physics.c`](src/arcade_physics.c) & [`src/native_arcade_*.c`](src/native_arcade_progress.c): MAME-verified 30 Hz fixed-point physics, region-line progression & mid-air finishes, table-driven respawns, camera stream sectors, Practice/Beginner dispatcher/tube/zone logic, Steelies, and Slinkies.
- [`src/native_game.c`](src/native_game.c): 120 Hz simulation, dynamic terrain overlays, hazard lifecycles (`HazardSpec`), checkpoints, finish roll-through, and deterministic state hashing.
- [`src/hd_gpu.c`](src/hd_gpu.c) & [`shaders/`](shaders/course.frag): Vulkan HDR10 renderer with PBR isometric course geometry, guard bars, marble/Steelie/hazard rendering, shadow maps, and automatic fallback to [`src/native_render.c`](src/native_render.c).
- [`src/audio_engine.c`](src/audio_engine.c) & [`src/audio.c`](src/audio.c): procedural spatial audio engine and soundtrack/cue synthesizer.
- [`src/native_main.c`](src/native_main.c): SDL3 host, input, fixed-timestep loop, autoplay, headless verification, and offscreen BMP preview capture.

## Status

- [x] Completely ROM-free build and runtime across all six Arcade races (`Practice` through `Ultimate`)
- [x] MAME-verified 30 Hz fixed-point physics, region-line progression, table respawns, and live dynamic terrain
- [x] Practice/Beginner live actors & objects (Steelies, Slinkies, T1/T2/T3 tube teleports, slippery bowl, goal flags) and Silly catapult / Intermediate chute / race 3–6 hazards
- [x] Vulkan HDR10 renderer and spatial audio engine
- [x] Full automated unit, compiler, GPU overlay, audio, and 6-race headless smoke suite (`make check`)
