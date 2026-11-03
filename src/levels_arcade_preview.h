#ifndef MARBLE_LEVELS_ARCADE_PREVIEW_H
#define MARBLE_LEVELS_ARCADE_PREVIEW_H

#include "native_game.h"

#include <stddef.h>

typedef enum NativeArcadePreviewLevel {
    NATIVE_ARCADE_PREVIEW_PRACTICE = 0,
    NATIVE_ARCADE_PREVIEW_BEGINNER = 1,
    NATIVE_ARCADE_PREVIEW_COUNT = 2,
} NativeArcadePreviewLevel;

const NativeLevel *native_arcade_preview_level(size_t index);
const char *native_arcade_preview_slug(size_t index);
const char *native_arcade_preview_known_gaps(size_t index);

#endif
