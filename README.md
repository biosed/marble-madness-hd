# Marble Madness: Native HD

A standalone Linux-native marble racing game and clean rebuild foundation. The
shipping executable has its own game logic, physics, course data, input, camera
and resolution-independent renderer. It does **not** load, embed, emulate, or
require a NES ROM.

The old cartridge can be used privately as a behavioral reference while the
original races are reconstructed, but it is outside the runtime and build
pipeline.

## Build and play

Requirements: a C11 compiler, `pkg-config`, and SDL3 development files.

```sh
make
./build/marble-hd
```

Controls:

- Arrow keys or WASD: roll
- Enter or Space: start/replay
- Number keys 1-6: select Practice, Beginner, Intermediate, Aerial, Silly or
  Ultimate before a race
- R: restart the race
- Escape: quit

After a successful race, Enter or Space advances to the next course. Unused
seconds carry forward and the next course's fixed time allowance is added, as
in the original campaign flow. Selecting a course directly starts it without a
carry bonus.

The simulation runs at a deterministic 120 Hz independently of rendering.

## Verification and preview

```sh
make check
./build/marble-hd --headless --steps 1200
./build/marble-hd --headless --autoplay --level 6 --steps 30000
```

Create a deterministic preview without a desktop session:

```sh
SDL_VIDEODRIVER=dummy ./build/marble-hd \
  --steps 600 --preview /tmp/marble-native.bmp
```

Reviewed arcade-terrain previews are kept separate from the six placeholder
races and carry an in-game **NOT EXACT** label:

```sh
./build/marble-hd --arcade-preview practice
./build/marble-hd --arcade-preview beginner
```

The default `--camera arcade` profile matches the arcade marble's measured
on-screen scale and floor-depth pitch. Use `--camera wide` for the
user-requested 30% pull-back at the same pitch or `--camera legacy` to
reproduce the previous fixed-distance framing.

## Architecture

- [`src/native_game.c`](src/native_game.c): native physics, state, surfaces,
  bumpers, checkpoints, goal and deterministic state hashing.
- [`src/native_render.c`](src/native_render.c): temporary vector 2.5D renderer
  operating directly at the window's physical resolution.
- [`src/native_main.c`](src/native_main.c): SDL host, input, fixed-timestep
  loop, headless tests and preview capture.
- [`docs/HD_RENDERER.md`](docs/HD_RENDERER.md): Super-HD graphics boundary and
  graphics-agent coordination direction.

## Current status

- [x] completely ROM-free primary build
- [x] standalone native game state and fixed-step physics
- [x] ramps, platforms, ice/rubber materials, falling and checkpoints
- [x] bumpers, timer, finish area and restart flow
- [x] scalable vector isometric renderer and high-DPI window
- [x] deterministic headless regression tests
- [x] six connected native races: Practice through Ultimate
- [ ] refine layouts and special mechanics against original-race references
- [ ] production Super-HD renderer/assets from the graphics workstream
- [ ] sound, music, menus and two-player mode

