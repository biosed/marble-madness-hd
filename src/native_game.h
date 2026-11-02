#ifndef MARBLE_NATIVE_GAME_H
#define MARBLE_NATIVE_GAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Vec3 {
    float x;
    float y;
    float z;
} Vec3;

typedef struct Rgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} Rgb;

typedef enum SurfaceMaterial {
    SURFACE_STONE,
    SURFACE_ICE,
    SURFACE_RUBBER,
    SURFACE_GOAL,
} SurfaceMaterial;

typedef struct CourseSurface {
    float x0;
    float y0;
    float x1;
    float y1;
    float z;
    float slope_x;
    float slope_y;
    SurfaceMaterial material;
    Rgb color;
} CourseSurface;

typedef struct Bumper {
    float x;
    float y;
    float radius;
    float impulse;
    Rgb color;
} Bumper;

typedef struct NativeLevel {
    const char *name;
    const CourseSurface *surfaces;
    size_t surface_count;
    const Bumper *bumpers;
    size_t bumper_count;
    Vec3 spawn;
    Vec3 goal;
    float goal_radius;
    float time_limit;
} NativeLevel;

typedef enum GameMode {
    GAME_TITLE,
    GAME_PLAYING,
    GAME_FINISHED,
    GAME_TIME_UP,
} GameMode;

enum NativeInput {
    INPUT_UP = 1u << 0,
    INPUT_DOWN = 1u << 1,
    INPUT_LEFT = 1u << 2,
    INPUT_RIGHT = 1u << 3,
    INPUT_START = 1u << 4,
    INPUT_RESTART = 1u << 5,
};

typedef struct NativeGame {
    const NativeLevel *level;
    GameMode mode;
    Vec3 marble_position;
    Vec3 marble_velocity;
    Vec3 checkpoint;
    float marble_radius;
    float time_remaining;
    float elapsed;
    float fall_time;
    float finish_time;
    float camera_x;
    float camera_y;
    unsigned current_surface;
    unsigned falls;
    uint32_t previous_input;
    bool grounded;
} NativeGame;

const NativeLevel *native_practice_level(void);
void native_game_init(NativeGame *game, const NativeLevel *level);
void native_game_start(NativeGame *game);
void native_game_update(NativeGame *game, float dt, uint32_t input);
bool native_level_height(const NativeLevel *level, float x, float y,
                         float *height, unsigned *surface_index);
uint64_t native_game_state_hash(const NativeGame *game);

#endif

