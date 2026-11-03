#ifndef MARBLE_NATIVE_ARCADE_PROGRESS_FIXTURE_H
#define MARBLE_NATIVE_ARCADE_PROGRESS_FIXTURE_H

#include <stdint.h>

typedef struct ExpectedRegionLine {
    uint8_t horizontal;
    int16_t coordinate;
    int16_t tangent_min;
    int16_t tangent_max;
    uint8_t low_layer;
    uint8_t high_layer;
} ExpectedRegionLine;

/* Independently decoded numeric records from FUN_1365C's race tables. */
static const ExpectedRegionLine expected_practice_regions[] = {
    {1, 60, 43, 54, 0, 1},
    {1, 60, 40, 42, 6, 1},
    {1, 60, 58, 63, 0, 5},
    {1, 70, 50, 63, 1, 2},
    {0, 65, 51, 58, 0, 3},
    {0, 65, 47, 50, 7, 3},
    {1, 63, 72, 79, 3, 0xFF},
    {0, 63, 70, 73, 2, 4},
    {1, 68, 72, 79, 0xFF, 4},
    {0, 71, 64, 67, 5, 0xFF},
};

static const ExpectedRegionLine expected_beginner_regions[] = {
    {1, 25, 15, 18, 0, 1},
    {1, 25, 25, 28, 0, 1},
    {0, 30, 34, 37, 1, 2},
    {1, 37, 37, 54, 2, 3},
    {0, 37, 38, 56, 2, 3},
    {0, 56, 49, 56, 3, 4},
    {1, 55, 60, 64, 4, 5},
    {1, 59, 61, 64, 5, 6},
    {0, 61, 59, 81, 7, 6},
    {0, 68, 74, 79, 6, 8},
    {1, 68, 75, 79, 6, 10},
    {0, 76, 74, 81, 8, 9},
    {1, 83, 78, 82, 9, 11},
    {1, 83, 84, 88, 10, 11},
    {0, 107, 94, 107, 11, 12},
    {1, 108, 110, 113, 12, 0xFF},
};

#define PRACTICE_REGION_SHA256 \
    "64f63fb962a41b7c402d3342ac4204f87333997a922432c2b4029ae83647deb9"
#define BEGINNER_REGION_SHA256 \
    "837b5f657f4760d949645c95cf8749df62fe1bae6a3a909c265310ed6832e460"

#define PRACTICE_REGION_IDENTITY UINT64_C(0x38eea72d3ce4162e)
#define BEGINNER_REGION_IDENTITY UINT64_C(0x96309fa1517ebed9)

#endif
