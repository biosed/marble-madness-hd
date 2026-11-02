#ifndef MARBLE_RENDER_VIEW_H
#define MARBLE_RENDER_VIEW_H

#include "native_game.h"

#include <stddef.h>

/*
 * Read-only boundary from the deterministic simulation to rendering. The
 * renderer interpolates previous/current transforms and never mutates game
 * state. Event storage remains owned by NativeGame and is valid until the next
 * native_game_update call.
 */
typedef struct RenderView {
    const NativeLevel *level;
    GameMode mode;

    Vec3 previous_marble_position;
    Vec3 marble_position;
    Vec3 marble_velocity;
    Vec3 marble_angular_velocity;
    Quaternion previous_marble_orientation;
    Quaternion marble_orientation;
    float interpolation_alpha;
    float marble_radius;

    float camera_x;
    float camera_y;
    float time_remaining;
    float elapsed;
    float countdown_time;
    float race_start_cue_time;
    float respawn_cue_time;
    float dizzy_time;
    float shatter_time;
    Vec3 shatter_position;
    float finish_time;
    float fall_time;
    unsigned current_surface;
    unsigned falls;
    bool grounded;

    const NativeGameEvent *events;
    size_t event_count;
} RenderView;

static inline RenderView native_game_render_view(const NativeGame *game,
                                                 float interpolation_alpha)
{
    RenderView view = {
        .level = game->level,
        .mode = game->mode,
        .previous_marble_position = game->previous_marble_position,
        .marble_position = game->marble_position,
        .marble_velocity = game->marble_velocity,
        .marble_angular_velocity = game->marble_angular_velocity,
        .previous_marble_orientation = game->previous_marble_orientation,
        .marble_orientation = game->marble_orientation,
        .interpolation_alpha = interpolation_alpha,
        .marble_radius = game->marble_radius,
        .camera_x = game->camera_x,
        .camera_y = game->camera_y,
        .time_remaining = game->time_remaining,
        .elapsed = game->elapsed,
        .countdown_time = game->countdown_time,
        .race_start_cue_time = game->race_start_cue_time,
        .respawn_cue_time = game->respawn_cue_time,
        .dizzy_time = game->dizzy_time,
        .shatter_time = game->shatter_time,
        .shatter_position = game->shatter_position,
        .finish_time = game->finish_time,
        .fall_time = game->fall_time,
        .current_surface = game->current_surface,
        .falls = game->falls,
        .grounded = game->grounded,
        .events = game->events,
        .event_count = game->event_count,
    };
    if (view.interpolation_alpha < 0) view.interpolation_alpha = 0;
    if (view.interpolation_alpha > 1) view.interpolation_alpha = 1;
    return view;
}

#endif

