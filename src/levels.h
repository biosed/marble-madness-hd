#ifndef MARBLE_LEVELS_H
#define MARBLE_LEVELS_H

#include "native_game.h"

#include <stddef.h>

size_t native_level_count(void);
const NativeLevel *native_level_by_index(size_t index);

#endif

