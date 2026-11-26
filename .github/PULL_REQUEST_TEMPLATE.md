## Summary
- What does this PR change and why?

## ROM-Free Verification
- [ ] Zero Arcade or NES ROM files, binaries, or copyrighted images are read, embedded, or required at build or runtime.

## Verification
- [ ] `make -j8 && make -j8 check` passes locally with zero warnings (`-Werror -ffp-contract=off`).
- [ ] If visuals or shaders changed, offscreen preview renders were inspected (`SDL_VIDEODRIVER=offscreen ./build/marble-hd --preview ...`).
