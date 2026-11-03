#include "native_arcade_dispatch_tables.h"

enum {
    PRACTICE_RECORD_COUNT = 13,
    BEGINNER_RECORD_COUNT = 9,
};

#define RECORD(minimum, maximum, x, y, z, record_kind, object_tag)         \
    {(minimum), (maximum), (x), (y), (z), (record_kind), (object_tag)}

/*
 * Constant spawn commands reached through the Practice dispatcher table, in
 * immutable source order. Coordinates are the high words read by FUN_29CCE:
 * eight words per course cell. Inferred labels do not claim original names.
 */
static const NativeArcadeDispatcherRecord practice_records[] = {
    RECORD(0, 13, 128, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_TERRAIN, 0x11),
    RECORD(0, 13, 192, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(0, 13, 128, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 224, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1C),
    RECORD(0, 13, 128, 224, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1D),
    RECORD(0, 13, 224, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 192, 224, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(0, 13, 272, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 192, 272, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(3, 32, 416, 376, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1F),
    RECORD(3, 32, 384, 408, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1E),
    RECORD(13, 32, 576, 512, 0x3FDC,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
    RECORD(13, 32, 576, 544, 0x3FDC,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
};

/* Constant spawn commands reached through the Beginner dispatcher table. */
static const NativeArcadeDispatcherRecord beginner_records[] = {
    RECORD(13, 40, 488, 448, 0x3F88,
           NATIVE_ARCADE_DISPATCH_RECORD_TERRAIN, 0x03),
    RECORD(20, 47, 512, 624, 0x3F88,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FUNNEL),
    RECORD(20, 47, 536, 624, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FUNNEL_MOUTH),
    RECORD(31, 64, 648, 688, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_A),
    RECORD(31, 64, 696, 688, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_B),
    RECORD(31, 64, 672, 752, 0x3F00,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_MOUTH),
    RECORD(41, 64, 840, 856, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_ZONE),
    RECORD(50, 64, 880, 872, 0x3EF4,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
    RECORD(50, 64, 912, 872, 0x3EF4,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
};

_Static_assert(sizeof(practice_records) / sizeof(practice_records[0]) ==
                   PRACTICE_RECORD_COUNT,
               "Practice record count changed");
_Static_assert(sizeof(beginner_records) / sizeof(beginner_records[0]) ==
                   BEGINNER_RECORD_COUNT,
               "Beginner record count changed");
_Static_assert((int)PRACTICE_RECORD_COUNT <=
                       (int)NATIVE_ARCADE_DISPATCH_SLOTS &&
                   (int)BEGINNER_RECORD_COUNT <=
                       (int)NATIVE_ARCADE_DISPATCH_SLOTS,
               "dispatcher records must fit the physical pool");

const NativeArcadeDispatcherTable native_arcade_dispatcher_practice = {
    UINT64_C(0x83b4e969560f9cc8),
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MAJOR,
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MINOR,
    NATIVE_ARCADE_RACE_PRACTICE,
    {0, 0, 0},
    PRACTICE_RECORD_COUNT,
    practice_records,
};

const NativeArcadeDispatcherTable native_arcade_dispatcher_beginner = {
    UINT64_C(0xc82f6fc37f1d3244),
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MAJOR,
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MINOR,
    NATIVE_ARCADE_RACE_BEGINNER,
    {0, 0, 0},
    BEGINNER_RECORD_COUNT,
    beginner_records,
};

#undef RECORD
