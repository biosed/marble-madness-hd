# Marble Madness: Native HD

[![CI](https://github.com/biosed/marble-madness-hd/actions/workflows/ci.yml/badge.svg)](https://github.com/biosed/marble-madness-hd/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C11](https://img.shields.io/badge/C-C11%20%7C%20-Werror-informational)](Makefile)
[![Renderer](https://img.shields.io/badge/Renderer-SDL3%20%7C%20Vulkan%20HDR10-orange)](render.mk)
[![ROM-Free](https://img.shields.io/badge/Clean--Room-100%25%20ROM--Free-brightgreen)](#rom-free-clean-room-build)

A standalone, **100% ROM-free** native **Linux & Windows** HD rebuild of all six Arcade *Marble Madness* races — **Practice**, **Beginner**, **Intermediate**, **Aerial**, **Silly**, and **Ultimate** — written in C11 and SDL3 with a direct Vulkan HDR10 renderer, deterministic 120 Hz / 30 Hz fixed-point arcade physics, and a 7.1.4 procedural spatial audio engine.

<p align="center">
  <a href="docs/media/gameplay.mp4">
    <img src="docs/media/gameplay-preview.gif" alt="Marble Madness Native HD Gameplay Preview" width="720" />
  </a>
</p>

<p align="center">
  <strong><a href="docs/media/gameplay.mp4">Watch Full 60fps Showcase Video with Procedural Audio (gameplay.mp4)</a></strong>
  &nbsp;&bull;&nbsp;
  <a href="https://github.com/biosed/marble-madness-hd/releases">Download Linux Binary &amp; Video Release</a>
</p>

---

## Screenshots

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/media/shot_title.png" alt="Animated Title Screen" /><br />
      <sub><strong>Title Screen &amp; Race Selector</strong></sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/media/shot_intermediate.png" alt="Intermediate Race Vortex Warp Tubes" /><br />
      <sub><strong>Intermediate Race</strong> &mdash; Wave Deck, Munchers &amp; Vortex Warp Tubes</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/media/shot_silly.png" alt="Silly Race Spikes and Hazards" /><br />
      <sub><strong>Silly Race</strong> &mdash; Acid Ooze, Pyramids &amp; Spring Catapult</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/media/shot_ultimate.png" alt="Ultimate Race Finish" /><br />
      <sub><strong>Ultimate Race</strong> &mdash; Pistons, Hazards &amp; Campaign Finish</sub>
    </td>
  </tr>
</table>

---

## Features

- **All 6 Classic Races**: Practice, Beginner, Intermediate, Aerial, Silly, and Ultimate, playable sequentially in a full campaign with time-carry bonuses and campaign scoring, or selectable individually from the title screen.
- **Deterministic Fixed-Point Simulation**: 120 Hz outer simulation wrapping verified 30 Hz fixed-point arcade ball physics (`src/arcade_physics.c`), authentic slope/edge/lip interaction, region-line progression, bounded local fall-off respawn, and mid-air finish detection.
- **Live Enemies & Interactive Mechanics**: Chasing Black Steelies (including Ultimate's dual Steelies), Slinkies, Marble Munchers, bubbling Acid Ooze, Vacuum cleaners, Pistons, 3D open-bore Vortex Warp Tubes, Silly Race 3D spring catapult, dynamic wave/crushers, and guard bars.
- **Vulkan HDR10 Renderer & 1984 Retro Mode**: Direct SDL3 GPU swapchain negotiating `HDR10_ST2084` (BT.2020) with Neon Space HD shading (`shaders/course.frag`), live-toggleable (`V` / `--retro`) **1984 Arcade Retro Mode** (`shaders/course_retro.frag`) recreating classic matte Escher pastel palettes, shadow mapping, and a software/vector 2.5D fallback (`src/native_render.c`).
- **Procedural 7.1.4 Spatial Audio**: Object-based procedural synthesizer (`src/audio_engine.c`) rendering multi-material marble rolling, spatialized walls/bars, hazard hops/chomps/dissolves, warp cues, and dynamic race scores folded to `stereo`, `5.1`, `7.1`, or `binaural` headphones.
- **Headless CI & Offscreen Tooling**: Bit-deterministic state hashing (`native_game_state_hash`), full 6-level `--autoplay` smoke verification with zero falls, deterministic `--preview` BMP capture, GPU benchmarking, and offline `--record-rgba` / `--record-wav` capture.

---

## Quick Start

### Dependencies

You need a **C11 compiler**, **`pkg-config`**, **Python 3**, **`glslc`** (Vulkan shader compiler from `shaderc`), and **SDL3** (`>= 3.4`).

- **Fedora / Bazzite**:
  ```sh
  sudo dnf install gcc make pkgconfig python3 SDL3-devel glslc
  ```
- **Arch Linux**:
  ```sh
  sudo pacman -S base-devel pkgconf python sdl3 shaderc
  ```
- **Ubuntu / Debian** (with SDL3 & `glslc` installed, or see [`.github/workflows/ci.yml`](.github/workflows/ci.yml) for building SDL3 on Ubuntu 24.04):
  ```sh
  sudo apt-get install build-essential pkg-config python3 libsdl3-dev glslc
  ```
- **Windows (`x86_64` via [MSYS2 UCRT64](https://www.msys2.org/))** (with up-to-date GPU Vulkan drivers installed):
  ```sh
  pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-pkgconf \
    mingw-w64-ucrt-x86_64-shaderc mingw-w64-ucrt-x86_64-sdl3 \
    mingw-w64-ucrt-x86_64-python make
  ```
  Or download the ready-to-run **`marble-hd-win64.zip`** portable archive directly from [GitHub Releases](https://github.com/biosed/marble-madness-hd/releases).

### Build & Run

```sh
git clone https://github.com/biosed/marble-madness-hd.git
cd marble-madness-hd
make -j8
./build/marble-hd        # or ./build/marble-hd.exe on Windows (MSYS2 UCRT64)
```

To build a portable distribution archive (`dist/marble-hd-<arch>.tar.gz` on Linux, `dist/marble-hd-win64.zip` on Windows):

```sh
make dist
```

---

## Controls

| Action | Keyboard | Mouse / Trackball | Gamepad |
| :--- | :--- | :--- | :--- |
| **Roll Marble** | Arrow Keys / `WASD` | Move mouse / spin trackball | Left Stick |
| **Start / Next Race / Replay** | `Enter` or `Space` | &mdash; | `A` (South) |
| **Select Race (on Title)** | `1` &ndash; `6` | &mdash; | `D-Pad Left/Right` or `LB`/`RB` |
| **Pause / Resume** | `P` | &mdash; | `Y` (North) |
| **Restart Race** | `R` | &mdash; | `X` (West) |
| **Toggle Camera (`arcade` / `wide`)** | `C` | &mdash; | `L3` (Left Stick Press) |
| **Toggle Style (`Neon HD` / `1984 Retro`)** | `V` | &mdash; | `R3` (Right Stick Press) |
| **Toggle 45&deg; Isometric Key Mapping** | `I` | &mdash; | &mdash; |
| **Adjust Mouse / Trackball Sensitivity** | `[` / `]` | 0.25x &ndash; 3.00x | &mdash; |
| **Toggle Mute** | `M` | &mdash; | &mdash; |
| **Toggle Fullscreen** | `F11` / `Alt+Enter` | &mdash; | &mdash; |
| **Return to Title (Paused / Clear)** | `Backspace` | &mdash; | `B` (East) |
| **Quit** | `Escape` | &mdash; | &mdash; |

Personal best clear times and high scores are saved automatically in the user preferences folder (`records.txt`).

---

## CLI Options & Verification

```sh
# Run the full compiler, unit, GPU overlay, audio, and 6-race smoke test suite
make -j8 check

# Run deterministic headless autoplay on Race 6 (Ultimate)
./build/marble-hd --headless --autoplay --level 6 --steps 30000

# Render a deterministic offscreen 1080p BMP screenshot without a display server
SDL_VIDEODRIVER=offscreen ./build/marble-hd \
  --level 3 --autoplay --steps 2900 --width 1920 --height 1080 --preview out.bmp

# Regenerate the 60fps showcase video, preview GIF, and screenshots (requires ffmpeg)
python3 scripts/record_gameplay_showcase.py
```

### Runtime Options

| Flag | Description |
| :--- | :--- |
| `--level N` | Select race `1`&ndash;`6` (default: `1`) |
| `--preset low\|default\|high` | Select internal rendering/shadow preset (`default`: 1080p / 2048 shadow) |
| `--camera arcade\|wide\|legacy` | Camera framing profile (default: `arcade`) |
| `--retro` | Start in classic 1984 arcade pastel isometric style (live toggle: `V`) |
| `--iso-keys` | Rotate keyboard `WASD`/Arrows 45&deg; to align with the isometric grid (live toggle: `I`) |
| `--mouse-sens F` | Mouse/trackball sensitivity multiplier `0.25`&ndash;`3.00` (default: `1.0`) |
| `--fullscreen` | Start borderless fullscreen |
| `--autoplay` | Drive the marble with the built-in route-following controller |
| `--headless` / `--steps N` | Run deterministic 120 Hz simulation steps without opening a window |
| `--preview FILE` | Render a deterministic offscreen BMP frame and exit |
| `--record-rgba FILE` / `--record-wav FILE` | Capture offscreen 60 Hz RGBA video and 48 kHz stereo PCM audio |
| `--record-start-step N` / `--record-frames N` / `--record-title` | Control start offset, frame count, and title-screen recording |
| `--bench` / `--bench-frames N` | Run the fixed offscreen GPU frame-time benchmark and exit |
| `--arcade-preview practice\|beginner` | Load frozen terrain preview fixtures |

Environment variables:

- `MARBLE_AUDIO_MODE=stereo|5.1|7.1|binaural` overrides automatic audio channel-layout selection.

---

## Architecture

- [`data/courses/arcade/`](data/courses/arcade/) &mdash; ROM-free `marble-course` JSON geometry and dynamic terrain program sidecars for all six races (compiled at build time by [`tools/compile_courses.py`](tools/compile_courses.py) and [`tools/course_extract/compile_arcade_courses_dynamic.py`](tools/course_extract/compile_arcade_courses_dynamic.py)).
- [`src/arcade_physics.c`](src/arcade_physics.c) &amp; [`src/native_arcade_*.c`](src/native_arcade_progress.c) &mdash; 30 Hz fixed-point physics, region-line progression, table-driven respawns, camera stream sectors, dispatch tables, Steelies, and Slinkies.
- [`src/native_game.c`](src/native_game.c) &mdash; 120 Hz simulation, dynamic terrain overlays, hazard state machines, checkpoints, goal detection, and deterministic state hashing.
- [`src/hd_gpu.c`](src/hd_gpu.c) &amp; [`shaders/`](shaders/course.frag) &mdash; SDL3 GPU / Vulkan HDR10 isometric renderer, shadow mapping, procedural warps/catapults/hazards, HUD, and automatic fallback to [`src/native_render.c`](src/native_render.c).
- [`src/audio_engine.c`](src/audio_engine.c) &amp; [`src/audio.c`](src/audio.c) &mdash; Procedural 7.1.4 spatial synthesizer, event cues, and adaptive race music.
- [`src/native_main.c`](src/native_main.c) &mdash; SDL3 host loop, input normalization, campaign progression, offscreen preview/recording, and CLI entrypoints.

---

## Contributing

Contributions are very welcome!

- Read **[CONTRIBUTING.md](CONTRIBUTING.md)** for build setup, testing, shader/course pipelines, and PR guidelines.
- If you are using or building with AI coding agents, read **[AGENTS.md](AGENTS.md)** for architecture invariants, pinned test contracts, and verification commands.

---

## ROM-Free Clean-Room Build

This repository contains **zero copyrighted Arcade or NES ROM data**. The build, test suite, and game executable never read, bundle, emulate, or require any external ROM image. Optional verification/extraction helpers under [`tools/course_extract/`](tools/course_extract/README.md) operate strictly offline on user-supplied images and are never part of the shipping build.

*Marble Madness* is an original trademark of Atari Games. This project is an independent clean-room reimplementation for preservation, study, and native Linux play.

## License

Released under the [MIT License](LICENSE).
