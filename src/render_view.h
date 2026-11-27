#ifndef MARBLE_RENDER_VIEW_H
#define MARBLE_RENDER_VIEW_H

#include "native_game.h"

#include <stddef.h>

/*
 * Read-only boundary from the deterministic simulation to rendering. The
 * renderer interpolates previous/current transforms and never mutates game
 * state. Event, hazard, and wave storage remain owned by NativeGame and are
 * valid until the next simulation update. Course overlay contexts are also
 * borrowed from NativeGame. Callers must not cache any borrowed pointer or
 * overlay view across updates or level changes.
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
    float time_carried;
    float time_bonus;
    bool has_next_race;
    float next_time_bonus;
    float elapsed;
    float countdown_time;
    float race_start_cue_time;
    float respawn_cue_time;
    float dizzy_time;
    float shatter_time;
    Vec3 shatter_position;
    float finish_time;
    float fall_time;

    const NativeHazardState *hazards;
    size_t hazard_count;
    float hazard_capture_time;
    float hazard_capture_duration;
    unsigned capturing_hazard;
    bool player_captured;

    const NativeWaveRampState *wave_ramps;
    size_t wave_ramp_count;

    /*
     * Optional fail-closed views over mutable course geometry. Identity and
     * generation are the semantic sidecar identity / change-only geometry
     * epoch, never a pointer or owner-publication counter. The immutable asset
     * tuple lets the renderer reject a stale view after a level transition.
     * The current view is authoritative for mesh generation. Previous is
     * published for timing/future work, not alpha-lerped: visibility and
     * topology may change between snapshots.
     */
    NativeCourseCornerOverlay course_overlay_current;
    NativeCourseCornerOverlay course_overlay_previous;
    uint64_t course_overlay_asset_hash;
    uint32_t course_overlay_course_id;
    uint16_t course_overlay_version_major;
    uint16_t course_overlay_version_minor;
    const uint64_t *course_overlay_live_identity;
    const uint64_t *course_overlay_live_generation;
    bool course_overlays_valid;

    bool steelie_active;
    bool steelie_chasing;
    bool steelie_grounded;
    Vec3 previous_steelie_position;
    Vec3 steelie_position;
    Vec3 steelie_velocity;
    Vec3 steelie_angular_velocity;
    Quaternion previous_steelie_orientation;
    Quaternion steelie_orientation;
    float steelie_radius;
    unsigned steelie_surface;
    bool steelie2_active;
    Vec3 previous_steelie2_position;
    Vec3 steelie2_position;
    float steelie2_radius;
    bool marble_hidden;

    unsigned current_surface;
    unsigned falls;
    bool grounded;
    uint32_t score;
    uint32_t best_score;
    float best_race_time;
    bool new_record;
    bool paused;
    bool audio_muted;
    const char *hud_toast;
    float hud_toast_alpha;

    const NativeGameEvent *events;
    size_t event_count;
} RenderView;

static inline const NativeCourseCornerOverlay *render_view_course_overlay(
    const RenderView *view, const NativeCourseAsset *course,
    bool previous)
{
    const NativeCourseCornerOverlay *current;
    const NativeCourseCornerOverlay *prior;
    if (view == NULL || view->level == NULL || course == NULL ||
        view->level->course != course || !view->course_overlays_valid ||
        view->course_overlay_asset_hash != course->content_hash ||
        view->course_overlay_course_id != course->course_id ||
        view->course_overlay_version_major != course->version_major ||
        view->course_overlay_version_minor != course->version_minor) {
        return NULL;
    }
    current = &view->course_overlay_current;
    prior = &view->course_overlay_previous;
    if (current->context == NULL || current->lookup == NULL ||
        current->identity == 0 || prior->context == NULL ||
        prior->context != current->context || prior->lookup == NULL ||
        prior->identity != current->identity) {
        return NULL;
    }
    if (!previous &&
        ((view->course_overlay_live_identity == NULL) !=
             (view->course_overlay_live_generation == NULL) ||
         (view->course_overlay_live_identity != NULL &&
          (*view->course_overlay_live_identity != current->identity ||
           *view->course_overlay_live_generation != current->generation)))) {
        return NULL;
    }
    return previous ? prior : current;
}

static inline RenderView native_game_render_view(const NativeGame *game,
                                                 float interpolation_alpha)
{
    const NativeCourseDynamicRuntime *runtime = &game->course_dynamic;
    const NativeCourseDynamicSidecar *sidecar = runtime->sidecar;
    const NativeCourseAsset *course =
        game->level != NULL ? game->level->course : NULL;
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
        .time_carried = game->time_carried,
        .time_bonus = game->time_bonus,
        .has_next_race = false,
        .next_time_bonus = 0,
        .elapsed = game->elapsed,
        .countdown_time = game->countdown_time,
        .race_start_cue_time = game->race_start_cue_time,
        .respawn_cue_time = game->respawn_cue_time,
        .dizzy_time = game->dizzy_time,
        .shatter_time = game->shatter_time,
        .shatter_position = game->shatter_position,
        .finish_time = game->finish_time,
        .fall_time = game->fall_time,
        .hazards = game->hazards,
        .hazard_count = game->hazard_count,
        .hazard_capture_time = game->hazard_capture_time,
        .hazard_capture_duration = game->hazard_capture_duration,
        .capturing_hazard = game->capturing_hazard,
        .player_captured = game->player_captured,
        .wave_ramps = game->wave_ramps,
        .wave_ramp_count = game->wave_ramp_count,
        .steelie_active = game->steelie_active,
        .steelie_chasing = game->steelie_chasing,
        .steelie_grounded = game->steelie_grounded,
        .previous_steelie_position = game->previous_steelie_position,
        .steelie_position = game->steelie_position,
        .steelie_velocity = game->steelie_velocity,
        .steelie_angular_velocity = game->steelie_angular_velocity,
        .previous_steelie_orientation = game->previous_steelie_orientation,
        .steelie_orientation = game->steelie_orientation,
        .steelie_radius = game->steelie_radius,
        .steelie_surface = game->steelie_surface,
        .steelie2_active = game->steelie2_active,
        .previous_steelie2_position = game->previous_steelie2_position,
        .steelie2_position = game->steelie2_position,
        .steelie2_radius = game->steelie2_radius,
        .marble_hidden = game->marble_hidden,
        .current_surface = game->current_surface,
        .falls = game->falls,
        .grounded = game->grounded,
        .events = game->events,
        .event_count = game->event_count,
    };
    if (course != NULL && sidecar != NULL &&
        runtime->sidecar_identity != 0 &&
        runtime->sidecar_identity == sidecar->identity &&
        sidecar->asset_content_hash == course->content_hash &&
        sidecar->course_id == course->course_id &&
        sidecar->asset_version_major == course->version_major &&
        sidecar->asset_version_minor == course->version_minor &&
        runtime->owner_count == sidecar->program_count) {
        view.course_overlay_current =
            native_course_dynamic_overlay_current(runtime);
        view.course_overlay_previous =
            native_course_dynamic_overlay_previous(runtime);
        view.course_overlay_asset_hash = sidecar->asset_content_hash;
        view.course_overlay_course_id = sidecar->course_id;
        view.course_overlay_version_major = sidecar->asset_version_major;
        view.course_overlay_version_minor = sidecar->asset_version_minor;
        view.course_overlay_live_identity = &runtime->sidecar_identity;
        view.course_overlay_live_generation = &runtime->geometry_epoch;
        view.course_overlays_valid =
            view.course_overlay_current.identity == sidecar->identity &&
            view.course_overlay_previous.identity == sidecar->identity;
    }
    if (view.interpolation_alpha < 0) view.interpolation_alpha = 0;
    if (view.interpolation_alpha > 1) view.interpolation_alpha = 1;
    return view;
}

#endif

