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
        game->level,
        game->mode,
        game->previous_marble_position,
        game->marble_position,
        game->marble_velocity,
        game->marble_angular_velocity,
        game->previous_marble_orientation,
        game->marble_orientation,
        interpolation_alpha,
        game->marble_radius,
        game->camera_x,
        game->camera_y,
        game->time_remaining,
        game->elapsed,
        game->countdown_time,
        game->race_start_cue_time,
        game->respawn_cue_time,
        game->finish_time,
        game->fall_time,
        game->current_surface,
        game->falls,
        game->grounded,
        game->events,
        game->event_count,
    };
    if (view.interpolation_alpha < 0) view.interpolation_alpha = 0;
    if (view.interpolation_alpha > 1) view.interpolation_alpha = 1;
    return view;
}

#endif

