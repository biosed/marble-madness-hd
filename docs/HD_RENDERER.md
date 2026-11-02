# Super-HD renderer boundary

The production game is native and ROM-free. Graphics consume semantic gameplay
state rather than NES tiles, sprites, CHR data or a 256×240 framebuffer.

## Runtime flow

```
NativeGame + NativeLevel
          |
          +-- marble transform, velocity and radius
          +-- course surfaces, slopes and materials
          +-- bumpers, goal, camera, timer and mode
          |
          v
Super-HD renderer / asset pipeline
```

`NativeGame` updates at a deterministic 120 Hz. Rendering may interpolate
between simulation states and draw at any physical resolution. Visual changes
must not change collision coordinates unless a separate gameplay mode
explicitly opts into that behavior.

## Data available now

The graphics side can read:

- marble position, velocity, radius, grounded state and fall state;
- camera focus, race mode, elapsed/remaining time and falls;
- rectangular course meshes with independent corner heights via X/Y slopes;
- stone, ice, rubber and goal materials;
- bumper positions, radii, impulses and design colors;
- spawn, checkpoint and goal transforms.

This is enough for smooth 2.5D or full-3D presentation: PBR materials, a real
rolling sphere, shadows, reflections, particles, post-processing and widescreen
camera framing.

## Temporary renderer

`src/native_render.c` is a ROM-free vector vertical slice, not the final art
direction. It draws actual surface geometry and a shaded sphere at the window's
native resolution. It exists so physics and course construction remain
playable while the graphics agent develops `src/hd_renderer.*` and
`assets/hd/`.

Generate a deterministic visual reference:

```sh
SDL_VIDEODRIVER=dummy ./build/marble-hd \
  --steps 600 --preview /tmp/marble-native.bmp
```

## Production direction

- Treat semantic names/materials as asset identifiers, not hashes of old art.
- Prefer authored meshes and textures with physically based materials.
- Interpolate visual transforms between fixed simulation frames.
- Keep UI resolution-independent and safe at 16:9, ultrawide and 4:3.
- Use camera framing/background extensions instead of exposing invalid gameplay
  regions outside the authored course.
- Keep a simple vector/fallback renderer so missing production assets never
  block gameplay development.

