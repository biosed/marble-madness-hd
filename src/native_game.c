#include "native_game.h"

#include <math.h>
#include <string.h>

static const CourseSurface practice_surfaces[] = {
    {0, 0, 8, 6, 14, 0, 0, SURFACE_STONE, {77, 181, 221}},
    {8, 1, 16, 5, 14, -0.50f, 0, SURFACE_STONE, {231, 106, 165}},
    {16, 0, 25, 8, 10, 0, 0, SURFACE_STONE, {236, 171, 73}},
    {18, 8, 23, 16, 10, 0, -0.625f, SURFACE_RUBBER, {112, 208, 146}},
    {14, 16, 25, 23, 5, 0, 0, SURFACE_ICE, {115, 183, 236}},
    {8, 18, 14, 22, 2, 0.50f, 0, SURFACE_STONE, {185, 136, 231}},
    {0, 16, 8, 24, 2, 0, 0, SURFACE_STONE, {238, 117, 94}},
    {1, 24, 7, 32, 2, 0, -0.50f, SURFACE_STONE, {229, 208, 91}},
    {0, 32, 12, 38, -2, 0, 0, SURFACE_GOAL, {102, 224, 170}},
};

static const Bumper practice_bumpers[] = {
    {20.5f, 3.0f, 0.65f, 11.0f, {244, 83, 106}},
    {22.5f, 19.0f, 0.75f, 13.0f, {255, 202, 74}},
    {4.0f, 20.0f, 0.55f, 10.0f, {116, 244, 181}},
};

static const NativeLevel practice_level = {
    "PRACTICE RACE",
    practice_surfaces,
    sizeof(practice_surfaces) / sizeof(practice_surfaces[0]),
    practice_bumpers,
    sizeof(practice_bumpers) / sizeof(practice_bumpers[0]),
    {3.0f, 3.0f, 14.8f},
    {6.0f, 35.0f, -1.2f},
    1.15f,
    75.0f,
};

const NativeLevel *native_practice_level(void)
{
    return &practice_level;
}

static float surface_height(const CourseSurface *surface, float x, float y)
{
    return surface->z + surface->slope_x * (x - surface->x0) +
           surface->slope_y * (y - surface->y0);
}

bool native_level_height(const NativeLevel *level, float x, float y,
                         float *height, unsigned *surface_index)
{
    bool found = false;
    float best = -1000000.0f;
    size_t i;
    for (i = 0; i < level->surface_count; ++i) {
        const CourseSurface *surface = &level->surfaces[i];
        float candidate;
        if (x < surface->x0 - 0.001f || x > surface->x1 + 0.001f ||
            y < surface->y0 - 0.001f || y > surface->y1 + 0.001f) {
            continue;
        }
        candidate = surface_height(surface, x, y);
        if (!found || candidate > best) {
            best = candidate;
            if (surface_index != NULL) {
                *surface_index = (unsigned)i;
            }
            found = true;
        }
    }
    if (found && height != NULL) {
        *height = best;
    }
    return found;
}

void native_game_start(NativeGame *game)
{
    float ground;
    unsigned surface = 0;
    game->mode = GAME_PLAYING;
    game->marble_position = game->level->spawn;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->checkpoint = game->level->spawn;
    game->time_remaining = game->level->time_limit;
    game->elapsed = 0;
    game->fall_time = 0;
    game->finish_time = 0;
    game->falls = 0;
    game->grounded = true;
    if (native_level_height(game->level, game->marble_position.x,
                            game->marble_position.y, &ground, &surface)) {
        game->marble_position.z = ground + game->marble_radius;
        game->current_surface = surface;
    }
    game->camera_x = game->marble_position.x;
    game->camera_y = game->marble_position.y;
}

void native_game_init(NativeGame *game, const NativeLevel *level)
{
    memset(game, 0, sizeof(*game));
    game->level = level;
    game->marble_radius = 0.72f;
    game->mode = GAME_TITLE;
    game->marble_position = level->spawn;
    game->checkpoint = level->spawn;
    game->camera_x = level->spawn.x;
    game->camera_y = level->spawn.y;
}

static void respawn(NativeGame *game)
{
    game->marble_position = game->checkpoint;
    game->marble_velocity = (Vec3){0, 0, 0};
    game->grounded = true;
    game->fall_time = 0;
    ++game->falls;
}

static void update_bumpers(NativeGame *game)
{
    size_t i;
    for (i = 0; i < game->level->bumper_count; ++i) {
        const Bumper *bumper = &game->level->bumpers[i];
        float dx = game->marble_position.x - bumper->x;
        float dy = game->marble_position.y - bumper->y;
        float minimum = game->marble_radius + bumper->radius;
        float distance_squared = dx * dx + dy * dy;
        if (distance_squared < minimum * minimum && distance_squared > 0.00001f) {
            float distance = sqrtf(distance_squared);
            float nx = dx / distance;
            float ny = dy / distance;
            float overlap = minimum - distance;
            game->marble_position.x += nx * overlap;
            game->marble_position.y += ny * overlap;
            game->marble_velocity.x += nx * bumper->impulse;
            game->marble_velocity.y += ny * bumper->impulse;
        }
    }
}

static void update_playing(NativeGame *game, float dt, uint32_t input)
{
    const float diagonal = 0.70710678f;
    float input_x = 0;
    float input_y = 0;
    float ground = 0;
    unsigned surface_index = game->current_surface;
    unsigned previous_surface = game->current_surface;
    bool on_surface;
    float friction;
    float acceleration;
    float speed;

    if ((input & INPUT_UP) != 0) { input_x -= diagonal; input_y -= diagonal; }
    if ((input & INPUT_DOWN) != 0) { input_x += diagonal; input_y += diagonal; }
    if ((input & INPUT_LEFT) != 0) { input_x -= diagonal; input_y += diagonal; }
    if ((input & INPUT_RIGHT) != 0) { input_x += diagonal; input_y -= diagonal; }

    on_surface = native_level_height(game->level, game->marble_position.x,
                                     game->marble_position.y, &ground, &surface_index);
    if (game->grounded && on_surface) {
        const CourseSurface *surface = &game->level->surfaces[surface_index];
        friction = surface->material == SURFACE_ICE ? 0.7f :
                   surface->material == SURFACE_RUBBER ? 3.6f : 2.4f;
        acceleration = surface->material == SURFACE_ICE ? 13.0f : 22.0f;
        game->marble_velocity.x +=
            (input_x * acceleration - surface->slope_x * 22.0f) * dt;
        game->marble_velocity.y +=
            (input_y * acceleration - surface->slope_y * 22.0f) * dt;
        game->marble_velocity.x *= expf(-friction * dt);
        game->marble_velocity.y *= expf(-friction * dt);
        game->marble_position.z = ground + game->marble_radius;
        game->marble_velocity.z = 0;
        game->current_surface = surface_index;
    } else {
        game->grounded = false;
        game->marble_velocity.z -= 18.0f * dt;
        game->fall_time += dt;
    }

    speed = hypotf(game->marble_velocity.x, game->marble_velocity.y);
    if (speed > 16.0f) {
        game->marble_velocity.x *= 16.0f / speed;
        game->marble_velocity.y *= 16.0f / speed;
    }
    game->marble_position.x += game->marble_velocity.x * dt;
    game->marble_position.y += game->marble_velocity.y * dt;
    game->marble_position.z += game->marble_velocity.z * dt;

    on_surface = native_level_height(game->level, game->marble_position.x,
                                     game->marble_position.y, &ground, &surface_index);
    if (on_surface && game->marble_position.z <= ground + game->marble_radius + 0.35f &&
        game->marble_velocity.z <= 0) {
        game->grounded = true;
        game->fall_time = 0;
        game->marble_position.z = ground + game->marble_radius;
        game->marble_velocity.z = 0;
        game->current_surface = surface_index;
        if (surface_index != previous_surface) {
            game->checkpoint = game->marble_position;
        }
    }

    update_bumpers(game);
    if (game->marble_position.z < -14.0f || game->fall_time > 3.0f) {
        respawn(game);
    }

    game->time_remaining -= dt;
    game->elapsed += dt;
    if (game->time_remaining <= 0) {
        game->time_remaining = 0;
        game->mode = GAME_TIME_UP;
    } else {
        float dx = game->marble_position.x - game->level->goal.x;
        float dy = game->marble_position.y - game->level->goal.y;
        if (game->grounded && dx * dx + dy * dy <=
                                  game->level->goal_radius * game->level->goal_radius) {
            game->mode = GAME_FINISHED;
            game->finish_time = game->elapsed;
        }
    }
}

void native_game_update(NativeGame *game, float dt, uint32_t input)
{
    bool start_pressed = (input & INPUT_START) != 0 &&
                         (game->previous_input & INPUT_START) == 0;
    bool restart_pressed = (input & INPUT_RESTART) != 0 &&
                           (game->previous_input & INPUT_RESTART) == 0;
    if (game->mode == GAME_TITLE) {
        if (start_pressed) {
            native_game_start(game);
        }
    } else if (restart_pressed ||
               ((game->mode == GAME_FINISHED || game->mode == GAME_TIME_UP) && start_pressed)) {
        native_game_start(game);
    } else if (game->mode == GAME_PLAYING) {
        update_playing(game, dt, input);
    }
    game->camera_x += (game->marble_position.x - game->camera_x) * fminf(1.0f, dt * 3.5f);
    game->camera_y += (game->marble_position.y - game->camera_y) * fminf(1.0f, dt * 3.5f);
    game->previous_input = input;
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t size)
{
    const uint8_t *bytes = data;
    size_t i;
    for (i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

uint64_t native_game_state_hash(const NativeGame *game)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    hash = hash_bytes(hash, &game->mode, sizeof(game->mode));
    hash = hash_bytes(hash, &game->marble_position, sizeof(game->marble_position));
    hash = hash_bytes(hash, &game->marble_velocity, sizeof(game->marble_velocity));
    hash = hash_bytes(hash, &game->time_remaining, sizeof(game->time_remaining));
    hash = hash_bytes(hash, &game->falls, sizeof(game->falls));
    return hash;
}

