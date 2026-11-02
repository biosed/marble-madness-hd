#include "levels.h"

#include "levels_aerial_silly.h"
#include "levels_beginner_intermediate.h"
#include "levels_ultimate.h"

typedef const NativeLevel *(*LevelFactory)(void);

static const LevelFactory level_factories[] = {
    native_practice_level,
    native_beginner_level,
    native_intermediate_level,
    native_aerial_level,
    native_silly_level,
    native_ultimate_level,
};

size_t native_level_count(void)
{
    return sizeof(level_factories) / sizeof(level_factories[0]);
}

const NativeLevel *native_level_by_index(size_t index)
{
    if (index >= native_level_count()) {
        return NULL;
    }
    return level_factories[index]();
}

