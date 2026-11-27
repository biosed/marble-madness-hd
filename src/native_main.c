#include "audio.h"
#include "audio_engine.h"
#include "hd_gpu.h"
#include "levels.h"
#include "levels_arcade_preview.h"
#include "arcade_input_sdl.h"
#include "native_game.h"
#include "records.h"

#include <SDL3/SDL.h>

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Options {
    bool headless;
    bool autoplay;
    bool benchmark;
    bool fullscreen;
    bool level_explicit;
    bool record_title;
    bool iso_keys;
    bool retro;
    float mouse_sens;
    unsigned level_index;
    int arcade_preview_index;
    unsigned steps;
    unsigned benchmark_frames;
    unsigned record_start_step;
    unsigned record_frames;
    int width;
    int height;
    const char *preview_path;
    const char *record_rgba_path;
    const char *record_wav_path;
    HdPreset preset;
    HdCameraProfile camera_profile;
} Options;

static void usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s [OPTIONS]\n\n"
            "A standalone native Marble Madness-inspired rebuild. No ROM required.\n\n"
            "  --headless          run deterministic game logic without a window\n"
            "  --autoplay          use the native course-following test controller\n"
            "  --level N           select race 1-6 (default 1)\n"
            "  --arcade-preview practice|beginner\n"
            "                     play reviewed terrain with frozen/estimated gaps\n"
            "  --steps N           fixed 120 Hz steps for headless/preview (default 1200)\n"
            "  --width N           initial window width (default 1280)\n"
            "  --height N          initial window height (default 720)\n"
            "  --preview FILE      render a deterministic BMP preview and exit\n"
            "  --record-rgba FILE  render offscreen 60 Hz RGBA frames and exit\n"
            "  --record-wav FILE   write synchronized 48 kHz stereo PCM WAV audio\n"
            "  --record-start-step N  fast-forward N 120 Hz steps before recording\n"
            "  --record-frames N   60 Hz frame count to record (default 300)\n"
            "  --record-title      record the animated title screen instead of gameplay\n"
            "  --fullscreen        use a borderless desktop fullscreen window\n"
            "  --retro             use 1984 arcade pastel isometric style (toggle: V)\n"
            "  --iso-keys          rotate keyboard arrows/WASD 45 deg to isometric grid (toggle: I)\n"
            "  --mouse-sens F      mouse/trackball sensitivity 0.25-3.00 (default: 1.0)\n"
            "  --preset NAME       low, default, or high (default: default)\n"
            "  --camera NAME       arcade, wide, or legacy (default: arcade)\n"
            "  --bench             run the fixed offscreen GPU benchmark and exit\n"
            "  --bench-frames N    benchmark frame count (default 300)\n"
            "  --help              show this help\n",
            program);
}

static bool parse_preset(const char *text, HdPreset *preset)
{
    if (strcmp(text, "low") == 0) {
        *preset = HD_PRESET_LOW;
    } else if (strcmp(text, "default") == 0) {
        *preset = HD_PRESET_DEFAULT;
    } else if (strcmp(text, "high") == 0) {
        *preset = HD_PRESET_HIGH;
    } else {
        return false;
    }
    return true;
}

static bool parse_camera_profile(const char *text, HdCameraProfile *profile)
{
    if (strcmp(text, "arcade") == 0) {
        *profile = HD_CAMERA_ARCADE;
    } else if (strcmp(text, "wide") == 0) {
        *profile = HD_CAMERA_WIDE;
    } else if (strcmp(text, "legacy") == 0) {
        *profile = HD_CAMERA_LEGACY;
    } else {
        return false;
    }
    return true;
}

static bool parse_unsigned(const char *text, unsigned *value)
{
    char *end;
    unsigned long parsed;
    errno = 0;
    parsed = strtoul(text, &end, 10);
    if (errno != 0 || *text == '\0' || *end != '\0' || parsed > 100000000ul) {
        return false;
    }
    *value = (unsigned)parsed;
    return true;
}

static bool parse_sensitivity(const char *text, float *value)
{
    char *end = NULL;
    float parsed;
    errno = 0;
    if (text == NULL || *text == '\0') return false;
    parsed = strtof(text, &end);
    if (errno != 0 || end == text || *end != '\0' || !isfinite(parsed) ||
        parsed < 0.25f || parsed > 3.00f) {
        return false;
    }
    *value = parsed;
    return true;
}

static bool parse_options(int argc, char **argv, Options *options)
{
    int i;
    *options = (Options){
        .mouse_sens = 1.0f,
        .steps = 1200,
        .benchmark_frames = 300,
        .record_frames = 300,
        .width = 1280,
        .height = 720,
        .preset = HD_PRESET_DEFAULT,
        .camera_profile = HD_CAMERA_ARCADE,
        .arcade_preview_index = -1,
    };
    for (i = 1; i < argc; ++i) {
        unsigned parsed;
        if (strcmp(argv[i], "--headless") == 0) {
            options->headless = true;
        } else if (strcmp(argv[i], "--autoplay") == 0) {
            options->autoplay = true;
        } else if (strcmp(argv[i], "--bench") == 0) {
            options->benchmark = true;
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            options->fullscreen = true;
        } else if (strcmp(argv[i], "--retro") == 0) {
            options->retro = true;
        } else if (strcmp(argv[i], "--iso-keys") == 0) {
            options->iso_keys = true;
        } else if (strcmp(argv[i], "--mouse-sens") == 0 && i + 1 < argc) {
            if (!parse_sensitivity(argv[++i], &options->mouse_sens)) {
                fprintf(stderr,
                        "invalid mouse sensitivity (expected 0.25-3.00): %s\n",
                        argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--level") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &parsed) || parsed == 0 ||
                parsed > native_level_count()) {
                fprintf(stderr, "invalid level (expected 1-%zu): %s\n",
                        native_level_count(), argv[i]);
                return false;
            }
            options->level_index = parsed - 1;
            options->level_explicit = true;
        } else if (strcmp(argv[i], "--arcade-preview") == 0 &&
                   i + 1 < argc) {
            const char *name = argv[++i];
            if (options->arcade_preview_index >= 0) {
                fprintf(stderr, "--arcade-preview may be specified only once\n");
                return false;
            }
            if (strcmp(name, "practice") == 0) {
                options->arcade_preview_index = NATIVE_ARCADE_PREVIEW_PRACTICE;
            } else if (strcmp(name, "beginner") == 0) {
                options->arcade_preview_index = NATIVE_ARCADE_PREVIEW_BEGINNER;
            } else {
                fprintf(stderr,
                        "invalid arcade preview (expected practice or beginner): %s\n",
                        name);
                return false;
            }
        } else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->steps)) {
                fprintf(stderr, "invalid step count: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--bench-frames") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->benchmark_frames) ||
                options->benchmark_frames == 0) {
                fprintf(stderr, "invalid benchmark frame count: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
            if (!parse_preset(argv[++i], &options->preset)) {
                fprintf(stderr, "invalid preset (expected low, default, or high): %s\n",
                        argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--camera") == 0 && i + 1 < argc) {
            if (!parse_camera_profile(argv[++i], &options->camera_profile)) {
                fprintf(stderr,
                        "invalid camera profile (expected arcade, wide, or legacy): %s\n",
                        argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &parsed) || parsed < 640 || parsed > 7680) {
                fprintf(stderr, "invalid width: %s\n", argv[i]);
                return false;
            }
            options->width = (int)parsed;
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &parsed) || parsed < 360 || parsed > 4320) {
                fprintf(stderr, "invalid height: %s\n", argv[i]);
                return false;
            }
            options->height = (int)parsed;
        } else if (strcmp(argv[i], "--preview") == 0 && i + 1 < argc) {
            options->preview_path = argv[++i];
        } else if (strcmp(argv[i], "--record-rgba") == 0 && i + 1 < argc) {
            options->record_rgba_path = argv[++i];
        } else if (strcmp(argv[i], "--record-wav") == 0 && i + 1 < argc) {
            options->record_wav_path = argv[++i];
        } else if (strcmp(argv[i], "--record-start-step") == 0 &&
                   i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->record_start_step)) {
                fprintf(stderr, "invalid record start step: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--record-frames") == 0 && i + 1 < argc) {
            if (!parse_unsigned(argv[++i], &options->record_frames) ||
                options->record_frames == 0) {
                fprintf(stderr, "invalid record frame count: %s\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "--record-title") == 0) {
            options->record_title = true;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout, argv[0]);
            exit(0);
        } else {
            fprintf(stderr, "unknown or incomplete option: %s\n", argv[i]);
            return false;
        }
    }
    if ((options->headless ? 1 : 0) + (options->benchmark ? 1 : 0) +
            (options->preview_path != NULL ? 1 : 0) +
            (options->record_rgba_path != NULL ? 1 : 0) > 1) {
        fprintf(stderr,
                "--headless, --bench, --preview, and --record-rgba are mutually exclusive\n");
        return false;
    }
    if (options->record_wav_path != NULL && options->record_rgba_path == NULL) {
        fprintf(stderr, "--record-wav requires --record-rgba\n");
        return false;
    }
    if (options->level_explicit && options->arcade_preview_index >= 0) {
        fprintf(stderr, "--level and --arcade-preview are mutually exclusive\n");
        return false;
    }
    return true;
}

static bool arcade_preview_selected(const Options *options)
{
    return options->arcade_preview_index >= 0;
}

static const NativeLevel *selected_level(const Options *options)
{
    if (arcade_preview_selected(options)) {
        return native_arcade_preview_level(
            (size_t)options->arcade_preview_index);
    }
    return native_level_by_index(options->level_index);
}

static void report_arcade_preview(const Options *options)
{
    const char *slug;
    const char *gaps;
    if (!arcade_preview_selected(options)) return;
    slug = native_arcade_preview_slug((size_t)options->arcade_preview_index);
    gaps = native_arcade_preview_known_gaps(
        (size_t)options->arcade_preview_index);
    fprintf(stderr,
            "*** ARCADE TERRAIN PREVIEW - NOT EXACT: %s ***\n"
            "known gaps: %s\n"
            "production level registry and exactness flags remain unchanged.\n",
            slug != NULL ? slug : "invalid",
            gaps != NULL ? gaps : "invalid preview selection");
}

static uint32_t headless_demo_input(unsigned step)
{
    if (step < 240) return INPUT_DOWN;
    if (step < 480) return INPUT_RIGHT;
    if (step < 720) return INPUT_DOWN | INPUT_LEFT;
    if (step < 960) return INPUT_LEFT;
    return 0;
}

typedef struct AutoplayState {
    size_t course_route_index;
    unsigned observed_falls;
    bool initialized;
    Vec3 last_position;
    bool has_last_position;
} AutoplayState;

static bool autoplay_course_target(const NativeGame *game,
                                   AutoplayState *state,
                                   float *target_x,
                                   float *target_y,
                                   float *target_z_out)
{
    const NativeCourseAsset *course = game->level->course;
    size_t index;
    float radius;
    float jump_dist = state->has_last_position
        ? hypotf(game->marble_position.x - state->last_position.x,
                 game->marble_position.y - state->last_position.y)
        : 0.0f;
    bool full_arcade =
        game->level->has_arcade_race && game->level->arcade_race >= 1;
    bool fallen = state->observed_falls != game->falls;
    bool jumped = full_arcade && state->has_last_position && jump_dist > 0.85f;
    bool height_shifted = false;

    if (course == NULL || course->route == NULL || course->route_count < 2) {
        return false;
    }
    if (full_arcade && state->initialized && game->grounded &&
        state->course_route_index < course->route_count) {
        float cur_target_z = native_course_q_to_float(
            course->route[state->course_route_index].z_q);
        float marble_contact_z = game->marble_position.z - game->marble_radius;
        if (fabsf(cur_target_z - marble_contact_z) > 1.30f) {
            height_shifted = true;
        }
    }
    /* Re-acquire the closest route node after a fall respawn or teleport/catapult. */
    if (!state->initialized || fallen || jumped || height_shifted) {
        float nearest_distance_squared = INFINITY;
        size_t nearest = 0;
        float marble_contact_z = game->marble_position.z - game->marble_radius;
        for (size_t i = 0; i < course->route_count; ++i) {
            float node_x = native_course_q_to_float(course->route[i].x_q);
            float node_y = native_course_q_to_float(course->route[i].y_q);
            float node_z = native_course_q_to_float(course->route[i].z_q);
            float node_dx = node_x - game->marble_position.x;
            float node_dy = node_y - game->marble_position.y;
            float node_distance_squared =
                node_dx * node_dx + node_dy * node_dy;
            if (fabsf(node_z - marble_contact_z) > 1.2f) {
                node_distance_squared += 1000.0f;
            }
            if ((jumped || height_shifted) && !fallen && state->initialized &&
                i < state->course_route_index) {
                node_distance_squared += 500.0f;
            }
            if (node_distance_squared < nearest_distance_squared) {
                nearest_distance_squared = node_distance_squared;
                nearest = i;
            }
        }
        index = nearest;
        state->observed_falls = game->falls;
        state->initialized = true;
    } else {
        index = state->course_route_index;
        if (index >= course->route_count) index = course->route_count - 1;
    }

    while (index + 1 < course->route_count) {
        const NativeCourseRouteNode *node = &course->route[index];
        const NativeCourseRouteNode *next = &course->route[index + 1];
        float node_x = native_course_q_to_float(node->x_q);
        float node_y = native_course_q_to_float(node->y_q);
        float node_z = native_course_q_to_float(node->z_q);
        float next_x = native_course_q_to_float(next->x_q);
        float next_y = native_course_q_to_float(next->y_q);
        float next_z = native_course_q_to_float(next->z_q);
        float dx = node_x - game->marble_position.x;
        float dy = node_y - game->marble_position.y;
        float seg_x = next_x - node_x;
        float seg_y = next_y - node_y;
        float seg_len = hypotf(seg_x, seg_y);
        bool passed = false;
        radius = native_course_q_to_float(node->radius_q);
        if (dx * dx + dy * dy <= radius * radius) {
            passed = true;
        } else if (game->level->has_arcade_race &&
                   game->level->arcade_race >= 1 &&
                   seg_len > 0.01f && seg_len < 3.5f &&
                   fabsf(next_z - node_z) < 0.75f &&
                   fabsf((game->marble_position.z - game->marble_radius) -
                         node_z) < 0.65f) {
            float tx = seg_x / seg_len;
            float ty = seg_y / seg_len;
            float px = game->marble_position.x - node_x;
            float py = game->marble_position.y - node_y;
            float along = px * tx + py * ty;
            float perp = fabsf(px * -ty + py * tx);
            if (along >= 0.0f && along <= seg_len + 0.20f && perp <= 0.22f) {
                passed = true;
            }
        }
        if (!passed) break;
        ++index;
    }
    state->course_route_index = index;
    *target_x = native_course_q_to_float(course->route[index].x_q);
    *target_y = native_course_q_to_float(course->route[index].y_q);
    if (target_z_out != NULL) {
        *target_z_out = native_course_q_to_float(course->route[index].z_q);
    }
    if (!game->marble_hidden) {
        state->last_position = game->marble_position;
        state->has_last_position = true;
    }
    return true;
}

static uint32_t autoplay_input(const NativeGame *game, AutoplayState *state)
{
    unsigned surface = game->current_surface;
    float target_x;
    float target_y;
    float dx;
    float dy;
    float distance;
    float desired_x;
    float desired_y;
    float control_x;
    float control_y;
    float horizontal;
    float vertical;
    uint32_t input = 0;
    if (!autoplay_course_target(game, state, &target_x, &target_y, NULL)) {
        if (surface + 1 < game->level->surface_count) {
            const CourseSurface *current = &game->level->surfaces[surface];
            const CourseSurface *next = &game->level->surfaces[surface + 1];
            float next_x = (next->x0 + next->x1) * 0.5f;
            float next_y = (next->y0 + next->y1) * 0.5f;
            float margin_x = fminf(game->marble_radius + 0.15f,
                                   (current->x1 - current->x0) * 0.45f);
            float margin_y = fminf(game->marble_radius + 0.15f,
                                   (current->y1 - current->y0) * 0.45f);
            float transition_x;
            float transition_y;
            float transition_length;

            target_x = fmaxf(current->x0 + margin_x,
                             fminf(current->x1 - margin_x, next_x));
            target_y = fmaxf(current->y0 + margin_y,
                             fminf(current->y1 - margin_y, next_y));
            transition_x = next_x - target_x;
            transition_y = next_y - target_y;
            transition_length = hypotf(transition_x, transition_y);
            if (transition_length > 0.001f) {
                target_x += transition_x / transition_length;
                target_y += transition_y / transition_length;
            }
        } else {
            target_x = game->level->goal.x;
            target_y = game->level->goal.y;
        }
    }
    dx = target_x - game->marble_position.x;
    dy = target_y - game->marble_position.y;
    distance = sqrtf(dx * dx + dy * dy);
    if (distance < 0.001f) distance = 0.001f;
    {
        float speed_cap =
            (game->level->course != NULL &&
             game->level->arcade_physics_enabled &&
             game->level->has_arcade_race &&
             game->level->arcade_race >= 1)
                ? 4.2f
                : 7.0f;
        float speed_damp =
            (game->level->course != NULL &&
             game->level->arcade_physics_enabled &&
             game->level->has_arcade_race &&
             game->level->arcade_race >= 1)
                ? 1.15f
                : 0.95f;
        float desired_mag = fminf(speed_cap, 2.5f + distance * 1.2f);
        desired_x = dx / distance * desired_mag;
        desired_y = dy / distance * desired_mag;
        control_x = desired_x - game->marble_velocity.x * speed_damp;
        control_y = desired_y - game->marble_velocity.y * speed_damp;
    }
    for (size_t i = 0; i < game->level->bumper_count; ++i) {
        const Bumper *bumper = &game->level->bumpers[i];
        float away_x = game->marble_position.x - bumper->x;
        float away_y = game->marble_position.y - bumper->y;
        float away_distance = hypotf(away_x, away_y);
        float influence = game->marble_radius + bumper->radius + 1.3f;
        if (away_distance > 0.001f && away_distance < influence) {
            float avoidance = (influence - away_distance) * 7.0f;
            control_x += away_x / away_distance * avoidance;
            control_y += away_y / away_distance * avoidance;
        }
    }
    for (size_t i = 0; i < game->hazard_count; ++i) {
        const NativeHazardState *hazard = &game->hazards[i];
        float hazard_radius =
            (game->level->hazards != NULL && i < game->level->hazard_count)
                ? game->level->hazards[i].radius
                : (hazard->effective_radius > 0.01f
                       ? hazard->effective_radius
                       : 0.22f);
        bool popup_bumper = hazard->type == HAZARD_POPUP_BUMPER;
        float scale = fmaxf(0.20f, game->marble_radius / 0.72f);
        int point_count = !popup_bumper &&
                                  (hazard->phase == HAZARD_WINDUP ||
                                   hazard->phase == HAZARD_AIRBORNE ||
                                   hazard->phase == HAZARD_DISSOLVE ||
                                   hazard->phase == HAZARD_MOVING)
                              ? 2 : 1;
        if (!hazard->active) continue;
        if (game->level->course != NULL) {
            if (fabsf(game->marble_position.z - hazard->position.z) > 0.85f) {
                continue;
            }
        } else if (hazard->surface_index != surface) {
            continue;
        }
        for (int point = 0; point < point_count; ++point) {
            Vec3 avoid = hazard->position;
            if (point != 0) {
                float path_x = hazard->hop_target.x - hazard->position.x;
                float path_y = hazard->hop_target.y - hazard->position.y;
                float path_length_squared = path_x * path_x + path_y * path_y;
                float path_t = 0;
                if (path_length_squared > 0.000001f) {
                    path_t = ((game->marble_position.x - hazard->position.x) *
                                  path_x +
                              (game->marble_position.y - hazard->position.y) *
                                  path_y) /
                             path_length_squared;
                    path_t = fmaxf(0, fminf(1, path_t));
                }
                avoid.x += path_x * path_t;
                avoid.y += path_y * path_t;
            }
            float away_x = game->marble_position.x - avoid.x;
            float away_y = game->marble_position.y - avoid.y;
            float away_distance = hypotf(away_x, away_y);
            float influence = hazard_radius + game->marble_radius +
                              (popup_bumper ? 1.3f : 2.4f) * scale;
            if (away_distance < influence) {
                float normal_x = 1.0f;
                float normal_y = 0;
                float avoidance = (influence - away_distance) *
                                  (popup_bumper ? 7.0f : 9.0f);
                if (away_distance > 0.001f) {
                    normal_x = away_x / away_distance;
                    normal_y = away_y / away_distance;
                }
                control_x += normal_x * avoidance;
                control_y += normal_y * avoidance;
            }
        }
    }
    for (int s = 0; s < 2; ++s) {
        bool active = s == 0 ? game->steelie_active : game->steelie2_active;
        Vec3 sp = s == 0 ? game->steelie_position : game->steelie2_position;
        float sr = s == 0 ? game->steelie_radius : game->steelie2_radius;
        if (!active || fabsf(game->marble_position.z - sp.z) > 0.85f) continue;
        float away_x = game->marble_position.x - sp.x;
        float away_y = game->marble_position.y - sp.y;
        float away_distance = hypotf(away_x, away_y);
        float influence = sr + game->marble_radius + 0.65f;
        if (away_distance < influence) {
            float nx = away_distance > 0.001f ? away_x / away_distance : 1.0f;
            float ny = away_distance > 0.001f ? away_y / away_distance : 0.0f;
            float avoidance = (influence - away_distance) * 8.0f;
            control_x += nx * avoidance;
            control_y += ny * avoidance;
        }
    }
    horizontal = marble_screen_right(control_x, control_y) /
                 MARBLE_SCREEN_AXIS;
    vertical = marble_screen_down(control_x, control_y) /
               MARBLE_SCREEN_AXIS;
    if (horizontal > 0.35f) input |= INPUT_RIGHT;
    else if (horizontal < -0.35f) input |= INPUT_LEFT;
    if (vertical > 0.35f) input |= INPUT_DOWN;
    else if (vertical < -0.35f) input |= INPUT_UP;
    return input;
}

static bool use_proportional_arcade_autoplay(const Options *options,
                                             const NativeGame *game)
{
    return !arcade_preview_selected(options) && options->autoplay &&
           game->level != NULL && game->level->has_arcade_race &&
           game->level->arcade_race >= 1;
}

static NativeControls autoplay_arcade_controls(const NativeGame *game,
                                               AutoplayState *state)
{
    const NativeCourseAsset *course = game->level->course;
    float target_x = game->level->goal.x;
    float target_y = game->level->goal.y;
    float target_z = game->level->goal.z;
    float dx;
    float dy;
    float distance;
    float speed_cap = 6.2f;
    float desired_mag;
    float control_x;
    float control_y;
    NativeSurfaceSample cur_sample;
    bool have_cur_sample;

    if (game->marble_hidden || game->countdown_time > 0.0f ||
        game->respawn_cue_time > 0.0f) {
        return (NativeControls){0, 0, 0};
    }

    autoplay_course_target(game, state, &target_x, &target_y, &target_z);
    have_cur_sample = native_game_surface_sample_at(
        game, false, game->marble_position.x, game->marble_position.y,
        &cur_sample);

    dx = target_x - game->marble_position.x;
    dy = target_y - game->marble_position.y;
    distance = hypotf(dx, dy);
    if (distance < 0.001f) distance = 0.001f;

    if (game->level->arcade_race == 5 && have_cur_sample) {
        if (cur_sample.dynamic && cur_sample.height < -1.50f) {
            float cell_cx =
                (floorf(game->marble_position.x * 4.0f) + 0.5f) * 0.25f;
            float cell_cy =
                (floorf(game->marble_position.y * 4.0f) + 0.5f) * 0.25f;
            float hold_x = (cell_cx - game->marble_position.x) * 4.0f -
                           game->marble_velocity.x * 2.0f;
            float hold_y = (cell_cy - game->marble_position.y) * 4.0f -
                           game->marble_velocity.y * 2.0f;
            float mag = hypotf(hold_x, hold_y);
            if (mag > 1.0f) {
                hold_x /= mag;
                hold_y /= mag;
            }
            return (NativeControls){hold_x, hold_y, 0};
        } else {
            float look_d = fminf(distance, 0.38f);
            float look_x = game->marble_position.x + (dx / distance) * look_d;
            float look_y = game->marble_position.y + (dy / distance) * look_d;
            NativeSurfaceSample look_sample;
            if (native_game_surface_sample_at(game, false, look_x, look_y,
                                              &look_sample) &&
                look_sample.dynamic &&
                cur_sample.height - look_sample.height > 0.30f) {
                float hold_x = -game->marble_velocity.x * 2.5f;
                float hold_y = -game->marble_velocity.y * 2.5f;
                float mag = hypotf(hold_x, hold_y);
                if (mag > 1.0f) {
                    hold_x /= mag;
                    hold_y /= mag;
                }
                return (NativeControls){hold_x, hold_y, 0};
            }
        }
    } else if (game->level->dynamic_sidecar != NULL && have_cur_sample &&
               !cur_sample.dynamic) {
        float look_d = fminf(distance, 0.50f);
        float look_x = game->marble_position.x + (dx / distance) * look_d;
        float look_y = game->marble_position.y + (dy / distance) * look_d;
        NativeSurfaceSample look_sample;
        NativeSurfaceSample node_sample;
        bool have_look = native_game_surface_sample_at(
            game, false, look_x, look_y, &look_sample);
        bool have_node = native_game_surface_sample_at(
            game, false, target_x, target_y, &node_sample);
        bool blocked =
            (have_look && look_sample.dynamic &&
             (look_sample.height - cur_sample.height > 0.16f ||
              (fabsf(target_z - cur_sample.height) < 0.35f &&
               cur_sample.height - look_sample.height > 0.30f))) ||
            (have_node && distance < 1.15f && node_sample.dynamic &&
             (node_sample.height - cur_sample.height > 0.16f ||
              (fabsf(target_z - cur_sample.height) < 0.35f &&
               cur_sample.height - node_sample.height > 0.30f)));
        if (blocked) {
            float hold_x = -game->marble_velocity.x * 2.2f;
            float hold_y = -game->marble_velocity.y * 2.2f;
            float mag = hypotf(hold_x, hold_y);
            if (mag > 1.0f) {
                hold_x /= mag;
                hold_y /= mag;
            }
            return (NativeControls){hold_x, hold_y, 0};
        }
    }

    /* Slow smoothly before upcoming corners, cliff drops, and Silly catapult pit. */
    if (course != NULL && state->course_route_index + 1 < course->route_count) {
        float path_d = distance;
        float prev_vx = dx / distance;
        float prev_vy = dy / distance;
        float prev_x = target_x;
        float prev_y = target_y;
        float prev_z = target_z;
        if (game->level->arcade_race == 1 &&
            (target_z - (game->marble_position.z - game->marble_radius) <
             -0.55f)) {
            speed_cap = fminf(speed_cap, 2.2f);
        }
        for (size_t k = state->course_route_index + 1;
             k < course->route_count && path_d < 1.85f; ++k) {
            const NativeCourseRouteNode *nxt = &course->route[k];
            float nx = native_course_q_to_float(nxt->x_q);
            float ny = native_course_q_to_float(nxt->y_q);
            float nz = native_course_q_to_float(nxt->z_q);
            float sx = nx - prev_x;
            float sy = ny - prev_y;
            float slen = hypotf(sx, sy);
            if (slen > 0.01f) {
                float ux = sx / slen;
                float uy = sy / slen;
                float dot = prev_vx * ux + prev_vy * uy;
                if (dot < 0.80f) {
                    float base = dot < 0.35f ? 0.90f : 1.35f;
                    float corner_cap =
                        base + 0.75f * fmaxf(0.0f, dot) + 0.80f * path_d;
                    speed_cap = fminf(speed_cap, corner_cap);
                }
                bool ultimate_piston =
                    game->level->arcade_race == 5 &&
                    (fabsf(nz - (-2.125f)) < 0.15f ||
                     fabsf(prev_z - (-2.125f)) < 0.15f);
                if (!ultimate_piston && nz - prev_z < -1.50f) {
                    float cur_speed = hypotf(game->marble_velocity.x,
                                             game->marble_velocity.y);
                    if (path_d < 0.65f && cur_speed > 0.70f) {
                        return (NativeControls){
                            fmaxf(-1.0f, fminf(1.0f, -game->marble_velocity.x * 3.0f)),
                            fmaxf(-1.0f, fminf(1.0f, -game->marble_velocity.y * 3.0f)),
                            0};
                    }
                    float cliff_cap = 0.45f + 0.50f * path_d;
                    speed_cap = fminf(speed_cap, cliff_cap);
                } else if (!ultimate_piston && nz - prev_z < -0.45f) {
                    float drop_cap = 1.15f + 0.70f * path_d;
                    speed_cap = fminf(speed_cap, drop_cap);
                }
                prev_vx = ux;
                prev_vy = uy;
            }
            path_d += slen;
            prev_x = nx;
            prev_y = ny;
            prev_z = nz;
        }
    }
    if (game->level->arcade_race == 4 &&
        fabsf(target_x - 22.125f) < 0.75f &&
        fabsf(target_y - 22.375f) < 0.75f &&
        distance < 1.50f) {
        speed_cap = fminf(speed_cap, 2.0f);
    }

    if (game->level->arcade_race == 5 && have_cur_sample && cur_sample.dynamic) {
        speed_cap = fmaxf(speed_cap, 4.5f);
    }

    desired_mag = fminf(speed_cap, 2.5f + distance * 2.2f);
    control_x = (dx / distance) * desired_mag - game->marble_velocity.x * 1.15f;
    control_y = (dy / distance) * desired_mag - game->marble_velocity.y * 1.15f;

    /* Counteract slope acceleration (inverted on Silly Race's reversed gravity). */
    if (game->grounded && have_cur_sample && cur_sample.normal.z > 0.25f) {
        float slope_sign = (game->level->arcade_race == 4u) ? -1.0f : 1.0f;
        control_x += (-cur_sample.normal.x / cur_sample.normal.z) * 1.5f *
                     slope_sign;
        control_y += (-cur_sample.normal.y / cur_sample.normal.z) * 1.5f *
                     slope_sign;
    }

    for (size_t i = 0; i < game->hazard_count; ++i) {
        const NativeHazardState *hazard = &game->hazards[i];
        float hazard_radius =
            (game->level->hazards != NULL && i < game->level->hazard_count)
                ? game->level->hazards[i].radius
                : (hazard->effective_radius > 0.01f
                       ? hazard->effective_radius
                       : 0.22f);
        float away_x;
        float away_y;
        float away_distance;
        float influence;
        if (!hazard->active ||
            fabsf(game->marble_position.z - hazard->position.z) > 0.85f) {
            continue;
        }
        away_x = game->marble_position.x - hazard->position.x;
        away_y = game->marble_position.y - hazard->position.y;
        away_distance = hypotf(away_x, away_y);
        influence = hazard_radius + game->marble_radius + 0.55f;
        if (away_distance < influence) {
            float nx = away_distance > 0.001f ? away_x / away_distance : 1.0f;
            float ny = away_distance > 0.001f ? away_y / away_distance : 0.0f;
            float avoidance = (influence - away_distance) * 5.5f;
            control_x += nx * avoidance;
            control_y += ny * avoidance;
        }
    }
    for (int s = 0; s < 2; ++s) {
        bool active = s == 0 ? game->steelie_active : game->steelie2_active;
        Vec3 sp = s == 0 ? game->steelie_position : game->steelie2_position;
        float sr = s == 0 ? game->steelie_radius : game->steelie2_radius;
        float away_x;
        float away_y;
        float away_distance;
        float influence;
        if (!active || fabsf(game->marble_position.z - sp.z) > 0.85f) continue;
        away_x = game->marble_position.x - sp.x;
        away_y = game->marble_position.y - sp.y;
        away_distance = hypotf(away_x, away_y);
        influence = sr + game->marble_radius + 0.45f;
        if (away_distance < influence) {
            float nx = away_distance > 0.001f ? away_x / away_distance : 1.0f;
            float ny = away_distance > 0.001f ? away_y / away_distance : 0.0f;
            float avoidance = (influence - away_distance) * 6.0f;
            control_x += nx * avoidance;
            control_y += ny * avoidance;
        }
    }

    {
        float gain = 0.42f;
        float mx = control_x * gain;
        float my = control_y * gain;
        float mag = hypotf(mx, my);
        if (mag > 1.0f) {
            mx /= mag;
            my /= mag;
        }
        return (NativeControls){mx, my, 0};
    }
}

static void step_autoplay_or_demo(const Options *options,
                                  NativeGame *game,
                                  AutoplayState *autoplay,
                                  unsigned step)
{
    if (use_proportional_arcade_autoplay(options, game)) {
        NativeControls controls = autoplay_arcade_controls(game, autoplay);
        NativeSurfaceSample cur_sample;
        if (game->grounded && !game->marble_hidden &&
            game->countdown_time <= 0.0f && game->respawn_cue_time <= 0.0f &&
            native_game_surface_sample_at(
                game, false, game->marble_position.x,
                game->marble_position.y, &cur_sample) &&
            cur_sample.normal.z > 0.25f) {
            float slope_sign =
                (game->level->arcade_race == 4u) ? -1.0f : 1.0f;
            float sx = (-cur_sample.normal.x / cur_sample.normal.z) * slope_sign;
            float sy = (-cur_sample.normal.y / cur_sample.normal.z) * slope_sign;
            float up_dot = sx * controls.move_x + sy * controls.move_y;
            if (up_dot > 0.35f && game->arcade_body_time <= 0.000001f) {
                int16_t extra_tx = (int16_t)lroundf(controls.move_x * 40.0f);
                int16_t extra_ty = (int16_t)lroundf(-controls.move_y * 40.0f);
                native_game_add_trackball_counts(game, extra_tx, extra_ty);
            }
        }
        native_game_update_controls(game, 1.0f / 120.0f, controls);
    } else {
        uint32_t input = options->autoplay
                             ? autoplay_input(game, autoplay)
                             : headless_demo_input(step);
        native_game_update(game, 1.0f / 120.0f, input);
    }
}

static int run_headless(const Options *options)
{
    NativeGame game;
    AutoplayState autoplay = {0};
    const NativeLevel *level = selected_level(options);
    unsigned step;
    native_game_init(&game, level);
    native_game_start(&game);
    for (step = 0; step < options->steps; ++step) {
        step_autoplay_or_demo(options, &game, &autoplay, step);
        if (options->autoplay && game.mode != GAME_PLAYING) {
            ++step;
            break;
        }
    }
    if (arcade_preview_selected(options)) {
        printf("level=preview-%s name=\"%s\" steps=%u mode=%d "
               "position=%.4f,%.4f,%.4f radius=%.4f "
               "time=%.4f countdown=%.4f go=%.4f falls=%u "
               "state_hash=%016llx\n",
               native_arcade_preview_slug(
                   (size_t)options->arcade_preview_index),
               game.level->name, step, game.mode,
               game.marble_position.x, game.marble_position.y,
               game.marble_position.z, game.marble_radius,
               game.time_remaining, game.countdown_time,
               game.race_start_cue_time, game.falls,
               (unsigned long long)native_game_state_hash(&game));
    } else {
        printf("level=%u name=\"%s\" steps=%u mode=%d position=%.4f,%.4f,%.4f "
               "time=%.4f countdown=%.4f go=%.4f falls=%u "
               "state_hash=%016llx\n",
               options->level_index + 1, game.level->name, step, game.mode,
               game.marble_position.x, game.marble_position.y,
               game.marble_position.z, game.time_remaining,
               game.countdown_time, game.race_start_cue_time, game.falls,
               (unsigned long long)native_game_state_hash(&game));
    }
    return 0;
}

static float estimate_stage_progress_main(const NativeGame *game)
{
    if (game == NULL || game->level == NULL) return 0.0f;
    if (game->mode == GAME_FINISHED) return 1.0f;
    if (game->level->course != NULL &&
        game->level->course->route != NULL &&
        game->level->course->route_count >= 2) {
        const NativeCourseAsset *course = game->level->course;
        float mx = game->marble_position.x;
        float my = game->marble_position.y;
        float mz = game->marble_position.z - game->marble_radius;
        float total_arc = 0.0f;
        float best_arc = 0.0f;
        float best_d2 = 1e30f;
        size_t k;

        for (k = 0; k + 1 < course->route_count; ++k) {
            const NativeCourseRouteNode *n0 = &course->route[k];
            const NativeCourseRouteNode *n1 = &course->route[k + 1];
            float x0 = native_course_q_to_float(n0->x_q);
            float y0 = native_course_q_to_float(n0->y_q);
            float z0 = native_course_q_to_float(n0->z_q);
            float x1 = native_course_q_to_float(n1->x_q);
            float y1 = native_course_q_to_float(n1->y_q);
            float z1 = native_course_q_to_float(n1->z_q);
            float vx = x1 - x0;
            float vy = y1 - y0;
            float seg_len = hypotf(vx, vy);
            float seg_w = fminf(seg_len, 2.5f);
            float denom = vx * vx + vy * vy;
            float t = 0.0f;
            float px, py, pz, dx, dy, dz, d2;
            if (denom > 1e-6f) {
                t = ((mx - x0) * vx + (my - y0) * vy) / denom;
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
            }
            px = x0 + t * vx;
            py = y0 + t * vy;
            pz = z0 + t * (z1 - z0);
            dx = mx - px;
            dy = my - py;
            dz = mz - pz;
            d2 = dx * dx + dy * dy + 0.18f * dz * dz;
            if (d2 < best_d2) {
                best_d2 = d2;
                best_arc = total_arc + t * seg_w;
            }
            total_arc += seg_w;
        }
        return total_arc > 1e-4f
                   ? fminf(1.0f, fmaxf(0.0f, best_arc / total_arc))
                   : 0.0f;
    }
    return 0.0f;
}

static uint32_t race_finish_bonus_points(size_t level_index,
                                         float time_remaining,
                                         uint32_t arcade_bonus_score,
                                         unsigned falls)
{
    static const uint32_t race_clear_bonus[6] = {
        2000u, 5000u, 10000u, 15000u, 20000u, 50000u,
    };
    size_t idx = level_index < 6u ? level_index : 5u;
    uint32_t secs = (uint32_t)floorf(fmaxf(0.0f, time_remaining));
    uint32_t no_fall_bonus = falls == 0u ? 5000u : 0u;
    return race_clear_bonus[idx] + secs * 1000u + 10000u + no_fall_bonus +
           arcade_bonus_score;
}

static RenderView build_offscreen_render_view(const Options *options,
                                              const NativeGame *game,
                                              float best_progress)
{
    RenderView view = native_game_render_view(game, 1.0f);
    if (!arcade_preview_selected(options) &&
        options->level_index + 1 < native_level_count()) {
        view.has_next_race = true;
        view.next_time_bonus =
            native_level_by_index(options->level_index + 1)->time_limit;
    }
    if (game->mode == GAME_FINISHED) {
        view.score = race_finish_bonus_points(
            options->level_index, game->time_remaining,
            game->arcade_bonus_score, game->falls);
    } else {
        view.score = (uint32_t)(best_progress * 100.0f + 0.5f) * 100u +
                     game->arcade_bonus_score;
    }
    return view;
}

static int run_preview(const Options *options)
{
    NativeGame game;
    RenderView view;
    AutoplayState autoplay = {0};
    unsigned step;
    int result = 1;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    native_game_init(&game, selected_level(options));
    native_game_start(&game);
    for (step = 0; step < options->steps; ++step) {
        step_autoplay_or_demo(options, &game, &autoplay, step);
    }
    view = build_offscreen_render_view(
        options, &game, estimate_stage_progress_main(&game));
    if (!hd_gpu_save_preview_bmp(&view, options->width, options->height,
                                 options->preset, options->preview_path)) {
        fprintf(stderr, "preview capture failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    result = 0;

cleanup:
    hd_gpu_shutdown();
    SDL_Quit();
    return result;
}

static void put_le16(uint8_t *dst, uint16_t v)
{
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
}

static void put_le32(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
    dst[2] = (uint8_t)((v >> 16) & 0xffu);
    dst[3] = (uint8_t)((v >> 24) & 0xffu);
}

static bool write_wav_header(FILE *fp, uint32_t sample_rate, uint16_t channels,
                             uint32_t data_bytes)
{
    uint8_t hdr[44];
    uint16_t block_align = (uint16_t)(channels * 2u);
    uint32_t byte_rate = sample_rate * (uint32_t)block_align;
    memcpy(hdr + 0, "RIFF", 4);
    put_le32(hdr + 4, 36u + data_bytes);
    memcpy(hdr + 8, "WAVEfmt ", 8);
    put_le32(hdr + 16, 16u);
    put_le16(hdr + 20, 1u);
    put_le16(hdr + 22, channels);
    put_le32(hdr + 24, sample_rate);
    put_le32(hdr + 28, byte_rate);
    put_le16(hdr + 32, block_align);
    put_le16(hdr + 34, 16u);
    memcpy(hdr + 36, "data", 4);
    put_le32(hdr + 40, data_bytes);
    return fwrite(hdr, 1, sizeof(hdr), fp) == sizeof(hdr);
}

static bool write_pcm16_stereo(FILE *fp, const float *stereo, size_t frames)
{
    int16_t pcm[2048];
    size_t offset = 0;
    while (offset < frames) {
        size_t chunk = frames - offset;
        if (chunk > 1024u) chunk = 1024u;
        for (size_t i = 0; i < chunk * 2u; ++i) {
            float s = stereo[offset * 2u + i];
            if (s > 1.0f) s = 1.0f;
            if (s < -1.0f) s = -1.0f;
            pcm[i] = (int16_t)lroundf(s * 32767.0f);
        }
        if (fwrite(pcm, sizeof(int16_t), chunk * 2u, fp) != chunk * 2u) {
            return false;
        }
        offset += chunk;
    }
    return true;
}

static int run_record(const Options *options)
{
    NativeGame game;
    AutoplayState autoplay = {0};
    NativeAudio *audio = NULL;
    FILE *rgba_fp = NULL;
    FILE *wav_fp = NULL;
    uint8_t *rgba_buf = NULL;
    float audio_step_buf[(AE_RATE / 120) * 2];
    const size_t audio_step_frames = (size_t)(AE_RATE / 120);
    const size_t frame_bytes =
        (size_t)options->width * (size_t)options->height * 4u;
    uint32_t wav_data_bytes = 0;
    float best_progress = 0.0f;
    unsigned step = 0;
    int result = 1;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    rgba_buf = malloc(frame_bytes);
    if (rgba_buf == NULL) {
        fprintf(stderr, "out of memory allocating RGBA frame buffer\n");
        goto cleanup;
    }
    rgba_fp = fopen(options->record_rgba_path, "wb");
    if (rgba_fp == NULL) {
        fprintf(stderr, "cannot open %s for writing\n",
                options->record_rgba_path);
        goto cleanup;
    }
    if (options->record_wav_path != NULL) {
        wav_fp = fopen(options->record_wav_path, "wb");
        if (wav_fp == NULL) {
            fprintf(stderr, "cannot open %s for writing\n",
                    options->record_wav_path);
            goto cleanup;
        }
        if (!write_wav_header(wav_fp, (uint32_t)AE_RATE, 2u, 0u)) {
            fprintf(stderr, "failed writing WAV header\n");
            goto cleanup;
        }
        audio = native_audio_create_offline();
        if (audio == NULL) {
            fprintf(stderr, "failed to create offline audio engine\n");
            goto cleanup;
        }
    }

    native_game_init(&game, selected_level(options));
    if (!options->record_title) {
        native_game_start(&game);
        for (step = 0; step < options->record_start_step; ++step) {
            step_autoplay_or_demo(options, &game, &autoplay, step);
            best_progress = fmaxf(best_progress,
                                  estimate_stage_progress_main(&game));
            if (audio != NULL) {
                native_audio_update(audio, &game);
                native_audio_render_offline(audio, audio_step_buf,
                                            audio_step_frames);
            }
        }
    } else if (audio != NULL) {
        native_audio_update(audio, &game);
    }

    for (unsigned frame = 0; frame < options->record_frames; ++frame) {
        RenderView view;
        if (!options->record_title) {
            for (int sub = 0; sub < 2; ++sub, ++step) {
                step_autoplay_or_demo(options, &game, &autoplay, step);
                best_progress = fmaxf(best_progress,
                                      estimate_stage_progress_main(&game));
                if (audio != NULL) {
                    native_audio_update(audio, &game);
                    native_audio_render_offline(audio, audio_step_buf,
                                                audio_step_frames);
                    if (!write_pcm16_stereo(wav_fp, audio_step_buf,
                                            audio_step_frames)) {
                        fprintf(stderr, "failed writing WAV PCM samples\n");
                        goto cleanup;
                    }
                    wav_data_bytes +=
                        (uint32_t)(audio_step_frames * 2u * sizeof(int16_t));
                }
            }
            view = build_offscreen_render_view(options, &game, best_progress);
        } else {
            if (audio != NULL) {
                for (int sub = 0; sub < 2; ++sub) {
                    native_audio_update(audio, &game);
                    native_audio_render_offline(audio, audio_step_buf,
                                                audio_step_frames);
                    if (!write_pcm16_stereo(wav_fp, audio_step_buf,
                                            audio_step_frames)) {
                        fprintf(stderr, "failed writing WAV PCM samples\n");
                        goto cleanup;
                    }
                    wav_data_bytes +=
                        (uint32_t)(audio_step_frames * 2u * sizeof(int16_t));
                }
            }
            view = build_offscreen_render_view(options, &game, 0.0f);
            view.elapsed = (float)frame / 60.0f;
        }
        if (!hd_gpu_render_rgba_frame(&view, options->width, options->height,
                                      options->preset, rgba_buf)) {
            fprintf(stderr, "RGBA frame render failed at frame %u\n", frame);
            goto cleanup;
        }
        if (fwrite(rgba_buf, 1, frame_bytes, rgba_fp) != frame_bytes) {
            fprintf(stderr, "failed writing RGBA frame %u\n", frame);
            goto cleanup;
        }
    }

    if (wav_fp != NULL) {
        if (fseek(wav_fp, 0, SEEK_SET) != 0 ||
            !write_wav_header(wav_fp, (uint32_t)AE_RATE, 2u, wav_data_bytes)) {
            fprintf(stderr, "failed finalizing WAV header\n");
            goto cleanup;
        }
    }
    result = 0;

cleanup:
    if (wav_fp != NULL) fclose(wav_fp);
    if (rgba_fp != NULL) fclose(rgba_fp);
    free(rgba_buf);
    native_audio_destroy(audio);
    hd_gpu_shutdown();
    SDL_Quit();
    return result;
}

static int run_benchmark(const Options *options)
{
    bool ok;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    ok = hd_gpu_run_benchmark(selected_level(options),
                              options->width, options->height,
                              options->preset, options->benchmark_frames);
    if (!ok) {
        fprintf(stderr, "GPU benchmark failed: %s\n", SDL_GetError());
    }
    hd_gpu_shutdown();
    SDL_Quit();
    return ok ? 0 : 1;
}

static int level_index_for_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_1: return 0;
    case SDLK_2: return 1;
    case SDLK_3: return 2;
    case SDLK_4: return 3;
    case SDLK_5: return 4;
    case SDLK_6: return 5;
    default: return -1;
    }
}

static SDL_Gamepad *open_first_gamepad(void)
{
    SDL_Gamepad *gamepad = NULL;
    SDL_JoystickID *gamepads;
    int count = 0;
    int i;

    gamepads = SDL_GetGamepads(&count);
    for (i = 0; i < count && gamepad == NULL; ++i) {
        gamepad = SDL_OpenGamepad(gamepads[i]);
    }
    SDL_free(gamepads);
    return gamepad;
}

static void mapped_keyboard_axes(uint32_t keyboard, bool iso_keys,
                                 float *key_right_out, float *key_down_out)
{
    float kx = arcade_key_axis(keyboard, INPUT_RIGHT, INPUT_LEFT);
    float ky = arcade_key_axis(keyboard, INPUT_DOWN, INPUT_UP);
    if (kx != 0.0f && ky != 0.0f) {
        kx *= MARBLE_SCREEN_AXIS;
        ky *= MARBLE_SCREEN_AXIS;
    }
    if (iso_keys) {
        float rx = (kx - ky) * MARBLE_SCREEN_AXIS;
        float ry = (kx + ky) * MARBLE_SCREEN_AXIS;
        *key_right_out = rx;
        *key_down_out = ry;
    } else {
        *key_right_out = kx;
        *key_down_out = ky;
    }
}

static NativeControls legacy_controls(uint32_t keyboard, bool iso_keys,
                                      float pad_x, float pad_y, float mouse_x,
                                      float mouse_y, uint32_t actions)
{
    float kx = 0.0f;
    float ky = 0.0f;
    mapped_keyboard_axes(keyboard, iso_keys, &kx, &ky);
    return native_controls_from_screen(mouse_x + pad_x + kx,
                                       mouse_y + pad_y + ky, actions);
}

static void rumble_for_events(SDL_Gamepad *gamepad, const NativeGame *game)
{
    float low = 0;
    float high = 0;
    Uint32 duration = 0;
    size_t i;
    if (gamepad == NULL) return;

    for (i = 0; i < game->event_count; ++i) {
        const NativeGameEvent *event = &game->events[i];
        float strength;
        switch (event->type) {
        case GAME_EVENT_IMPACT:
            strength = fminf(1.0f, event->strength / 14.0f);
            low = fmaxf(low, strength * 0.75f);
            high = fmaxf(high, strength);
            duration = duration > 90 ? duration : 90;
            break;
        case GAME_EVENT_BUMPER_HIT:
            strength = fminf(1.0f, event->strength / 10.0f);
            low = fmaxf(low, strength);
            high = fmaxf(high, strength * 0.7f);
            duration = duration > 120 ? duration : 120;
            break;
        case GAME_EVENT_FALL:
            low = fmaxf(low, 0.65f);
            high = fmaxf(high, 0.25f);
            duration = duration > 180 ? duration : 180;
            break;
        case GAME_EVENT_FINISH:
            low = fmaxf(low, 0.40f);
            high = fmaxf(high, 0.55f);
            duration = duration > 220 ? duration : 220;
            break;
        case GAME_EVENT_DIZZY:
            low = fmaxf(low, 0.30f);
            high = fmaxf(high, 0.45f);
            duration = duration > 160 ? duration : 160;
            break;
        case GAME_EVENT_SHATTER:
            low = fmaxf(low, 0.85f);
            high = fmaxf(high, 1.0f);
            duration = duration > 260 ? duration : 260;
            break;
        case GAME_EVENT_HAZARD_PHASE:
            if (event->hazard_phase == HAZARD_CAPTURE) {
                low = fmaxf(low, 0.80f);
                high = fmaxf(high, 0.65f);
                duration = duration > 220 ? duration : 220;
            } else if (event->hazard_phase == HAZARD_AIRBORNE ||
                       event->hazard_phase == HAZARD_MOVING ||
                       event->hazard_phase == HAZARD_DISSOLVE) {
                low = fmaxf(low, 0.15f);
                high = fmaxf(high, 0.28f);
                duration = duration > 55 ? duration : 55;
            }
            break;
        case GAME_EVENT_SURFACE_CHANGE:
        case GAME_EVENT_CHECKPOINT:
            break;
        }
    }
    if (duration != 0) {
        SDL_RumbleGamepad(gamepad, (Uint16)(low * 65535.0f),
                          (Uint16)(high * 65535.0f), duration);
    }
}

static void build_records_path(char *dst, size_t cap)
{
    char *pref;
    if (dst == NULL || cap == 0) return;
    dst[0] = '\0';
    pref = SDL_GetPrefPath("marble-hd", "marble-hd");
    if (pref == NULL) return;
    snprintf(dst, cap, "%srecords.txt", pref);
    SDL_free(pref);
}

static void show_hud_toast(const char **toast_out,
                           double *timer_out,
                           const char *msg)
{
    *toast_out = msg;
    *timer_out = 2.0;
}

static int run_interactive(const Options *options)
{
    SDL_Window *window = NULL;
    SDL_Gamepad *gamepad = NULL;
    NativeAudio *audio = NULL;
    NativeGame game;
    NativeInputEvents input = {0, 0, 0, true};
    size_t selected_level_index = options->level_index;
    ArcadeInteractiveInput arcade_input;
    NativeRecords records;
    char records_path[1024];
    HdCameraProfile camera_profile = options->camera_profile;
    HdVisualStyle visual_style = options->retro ? HD_STYLE_RETRO_1984
                                                : HD_STYLE_NEON_HD;
    bool iso_keys = options->iso_keys;
    float mouse_sens = options->mouse_sens;
    bool is_fullscreen = options->fullscreen;
    uint32_t campaign_score = 0;
    float best_progress = 0.0f;
    bool finish_scored = false;
    bool run_new_record = false;
    bool paused = false;
    bool prev_hidden_rumble = false;
    const char *hud_toast = NULL;
    double hud_toast_timer = 0.0;
    char sens_toast_buf[48];
    uint64_t previous_time;
    double accumulator = 0;
    int result = 1;

    native_records_init(&records);
    records_path[0] = '\0';

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    build_records_path(records_path, sizeof(records_path));
    if (records_path[0] != '\0') {
        (void)native_records_load(&records, records_path);
    }
    window = SDL_CreateWindow(
        arcade_preview_selected(options)
            ? "ARCADE TERRAIN PREVIEW - NOT EXACT"
            : "Marble Madness: Native HD",
        options->width, options->height,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
            (options->fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    if (window == NULL) {
        fprintf(stderr, "window creation failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    if (!hd_gpu_init_window(window, options->preset)) {
        fprintf(stderr, "GPU initialization failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    fprintf(stderr, "renderer: SDL_GPU direct swapchain (%s)\n",
            hd_gpu_get_swapchain_composition_name());
    gamepad = open_first_gamepad();
    audio = native_audio_create();
    if (audio == NULL) {
        fprintf(stderr, "audio disabled: %s\n", SDL_GetError());
    }
    native_game_init(&game, selected_level(options));
    arcade_interactive_init(&arcade_input);
    previous_time = SDL_GetTicksNS();

    while (input.running) {
        SDL_Event event;
        uint64_t now;
        double elapsed;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_KEY_DOWN) {
                int selected = level_index_for_key(event.key.key);
                if (!event.key.repeat &&
                    (event.key.key == SDLK_F11 ||
                     (event.key.key == SDLK_RETURN &&
                      (event.key.mod & SDL_KMOD_ALT) != 0))) {
                    is_fullscreen = !is_fullscreen;
                    if (SDL_SetWindowFullscreen(window, is_fullscreen)) {
                        show_hud_toast(&hud_toast, &hud_toast_timer,
                                       is_fullscreen ? "FULLSCREEN ON"
                                                     : "FULLSCREEN OFF");
                    } else {
                        is_fullscreen = !is_fullscreen;
                    }
                    continue;
                } else if (!event.key.repeat && event.key.key == SDLK_M) {
                    bool muted = !native_audio_is_muted(audio);
                    native_audio_set_muted(audio, muted);
                    show_hud_toast(&hud_toast, &hud_toast_timer,
                                   muted ? "AUDIO MUTED" : "AUDIO ON");
                    continue;
                } else if (!event.key.repeat && event.key.key == SDLK_C) {
                    camera_profile = (camera_profile == HD_CAMERA_WIDE)
                                         ? HD_CAMERA_ARCADE
                                         : HD_CAMERA_WIDE;
                    hd_gpu_set_camera_profile(camera_profile);
                    show_hud_toast(&hud_toast, &hud_toast_timer,
                                   camera_profile == HD_CAMERA_WIDE
                                       ? "CAMERA: WIDE"
                                       : "CAMERA: ARCADE");
                    continue;
                } else if (!event.key.repeat && event.key.key == SDLK_V) {
                    visual_style = (visual_style == HD_STYLE_RETRO_1984)
                                       ? HD_STYLE_NEON_HD
                                       : HD_STYLE_RETRO_1984;
                    hd_gpu_set_visual_style(visual_style);
                    show_hud_toast(&hud_toast, &hud_toast_timer,
                                   visual_style == HD_STYLE_RETRO_1984
                                       ? "STYLE: RETRO 1984"
                                       : "STYLE: NEON HD");
                    continue;
                } else if (!event.key.repeat && event.key.key == SDLK_I) {
                    iso_keys = !iso_keys;
                    show_hud_toast(&hud_toast, &hud_toast_timer,
                                   iso_keys ? "CONTROLS: ISO 45"
                                            : "CONTROLS: STANDARD");
                    continue;
                } else if (!event.key.repeat &&
                           (event.key.key == SDLK_LEFTBRACKET ||
                            event.key.key == SDLK_RIGHTBRACKET)) {
                    float step_s =
                        (event.key.key == SDLK_RIGHTBRACKET) ? 0.25f : -0.25f;
                    mouse_sens = fmaxf(0.25f, fminf(3.00f, mouse_sens + step_s));
                    snprintf(sens_toast_buf, sizeof(sens_toast_buf),
                             "MOUSE SENS: %.2fX", mouse_sens);
                    show_hud_toast(&hud_toast, &hud_toast_timer,
                                   sens_toast_buf);
                    continue;
                } else if (!arcade_preview_selected(options) &&
                           selected >= 0 &&
                           (size_t)selected < native_level_count() &&
                           game.mode != GAME_PLAYING) {
                    selected_level_index = (size_t)selected;
                    campaign_score = 0;
                    best_progress = 0.0f;
                    finish_scored = false;
                    run_new_record = false;
                    paused = false;
                    native_game_init(
                        &game, native_level_by_index(selected_level_index));
                    input.keyboard = 0;
                } else if (event.key.key == SDLK_P && !event.key.repeat &&
                           game.mode == GAME_PLAYING) {
                    paused = !paused;
                    if (paused) input.keyboard = 0;
                } else if (event.key.key == SDLK_BACKSPACE &&
                           !event.key.repeat &&
                           (paused || game.mode != GAME_PLAYING)) {
                    paused = false;
                    campaign_score = 0;
                    best_progress = 0.0f;
                    finish_scored = false;
                    run_new_record = false;
                    native_game_init(
                        &game, native_level_by_index(selected_level_index));
                    input.keyboard = 0;
                }
            }
            if (event.type == SDL_EVENT_MOUSE_MOTION && mouse_sens != 1.0f) {
                SDL_Event scaled_event = event;
                scaled_event.motion.xrel *= mouse_sens;
                scaled_event.motion.yrel *= mouse_sens;
                if (native_input_handle_event(&input, &arcade_input, &game,
                                              &scaled_event)) {
                    continue;
                }
            } else if (native_input_handle_event(&input, &arcade_input, &game,
                                                 &event)) {
                continue;
            }
            if (native_input_handle_gamepad_connection(&gamepad, &arcade_input,
                                                       &event)) {
                continue;
            }
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                gamepad != NULL &&
                event.gbutton.which == SDL_GetGamepadID(gamepad)) {
                if (event.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH &&
                    game.mode == GAME_PLAYING) {
                    paused = !paused;
                    if (paused) input.keyboard = 0;
                } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK) {
                    camera_profile = (camera_profile == HD_CAMERA_WIDE)
                                         ? HD_CAMERA_ARCADE
                                         : HD_CAMERA_WIDE;
                    hd_gpu_set_camera_profile(camera_profile);
                    show_hud_toast(&hud_toast, &hud_toast_timer,
                                   camera_profile == HD_CAMERA_WIDE
                                       ? "CAMERA: WIDE"
                                       : "CAMERA: ARCADE");
                } else if (event.gbutton.button ==
                           SDL_GAMEPAD_BUTTON_RIGHT_STICK) {
                    visual_style = (visual_style == HD_STYLE_RETRO_1984)
                                       ? HD_STYLE_NEON_HD
                                       : HD_STYLE_RETRO_1984;
                    hd_gpu_set_visual_style(visual_style);
                    show_hud_toast(&hud_toast, &hud_toast_timer,
                                   visual_style == HD_STYLE_RETRO_1984
                                       ? "STYLE: RETRO 1984"
                                       : "STYLE: NEON HD");
                } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST &&
                           (paused || game.mode != GAME_PLAYING)) {
                    paused = false;
                    campaign_score = 0;
                    best_progress = 0.0f;
                    finish_scored = false;
                    run_new_record = false;
                    native_game_init(
                        &game, native_level_by_index(selected_level_index));
                    input.keyboard = 0;
                } else if (!arcade_preview_selected(options) &&
                           game.mode != GAME_PLAYING) {
                    if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ||
                        event.gbutton.button ==
                            SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) {
                        selected_level_index =
                            (selected_level_index + native_level_count() - 1) %
                            native_level_count();
                        campaign_score = 0;
                        best_progress = 0.0f;
                        finish_scored = false;
                        run_new_record = false;
                        native_game_init(
                            &game, native_level_by_index(selected_level_index));
                    } else if (event.gbutton.button ==
                                   SDL_GAMEPAD_BUTTON_DPAD_RIGHT ||
                               event.gbutton.button ==
                                   SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) {
                        selected_level_index =
                            (selected_level_index + 1) % native_level_count();
                        campaign_score = 0;
                        best_progress = 0.0f;
                        finish_scored = false;
                        run_new_record = false;
                        native_game_init(
                            &game, native_level_by_index(selected_level_index));
                    }
                }
            }
        }
        now = SDL_GetTicksNS();
        elapsed = (double)(now - previous_time) / 1000000000.0;
        previous_time = now;
        if (elapsed > 0.1) elapsed = 0.1;
        accumulator += elapsed;
        if (hud_toast_timer > 0.0) {
            hud_toast_timer = fmax(0.0, hud_toast_timer - elapsed);
            if (hud_toast_timer <= 0.0) hud_toast = NULL;
        }
        if (paused && game.mode == GAME_PLAYING) {
            if (SDL_GetWindowRelativeMouseMode(window)) {
                (void)SDL_SetWindowRelativeMouseMode(window, false);
                arcade_input.raw_mouse_x = 0;
                arcade_input.raw_mouse_y = 0;
            }
        } else {
            arcade_input_reconcile_mouse(window, &game, &arcade_input);
        }
        while (accumulator >= 1.0 / 120.0) {
            float pad_x = 0;
            float pad_y = 0;
            uint32_t actions = input.keyboard & (INPUT_START | INPUT_RESTART);
            NativeControls controls;
            native_gamepad_screen_axes(gamepad, &pad_x, &pad_y, &actions);
            if (gamepad != NULL &&
                SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_WEST)) {
                actions |= INPUT_RESTART;
            }
            if (game.level->arcade_physics_enabled) {
                float key_x = 0.0f;
                float key_y = 0.0f;
                mapped_keyboard_axes(input.keyboard, iso_keys, &key_x, &key_y);
                controls = arcade_interactive_tick_axes(
                    &arcade_input, &game, key_x, key_y, pad_x, pad_y, actions);
            } else {
                controls = legacy_controls(input.keyboard, iso_keys, pad_x,
                                           pad_y, input.legacy_mouse_x,
                                           input.legacy_mouse_y, actions);
            }
            bool start_edge =
                (controls.actions & INPUT_START) != 0 &&
                (game.previous_input & INPUT_START) == 0;
            bool restart_edge =
                (controls.actions & INPUT_RESTART) != 0 &&
                (game.previous_input & INPUT_RESTART) == 0;
            if (paused && game.mode == GAME_PLAYING) {
                if (restart_edge) {
                    paused = false;
                    best_progress = 0.0f;
                    finish_scored = false;
                    run_new_record = false;
                    native_game_start_with_carry(&game, game.time_carried);
                    game.previous_input = controls.actions;
                }
                accumulator -= 1.0 / 120.0;
                continue;
            }
            if (!arcade_preview_selected(options) &&
                game.mode == GAME_FINISHED && start_edge) {
                if (selected_level_index + 1 < native_level_count()) {
                    ++selected_level_index;
                    native_game_advance_level(
                        &game, native_level_by_index(selected_level_index));
                } else {
                    selected_level_index = 0;
                    campaign_score = 0;
                    native_game_init(&game, native_level_by_index(0));
                }
                best_progress = 0.0f;
                finish_scored = false;
                run_new_record = false;
                prev_hidden_rumble = game.marble_hidden;
                game.previous_input = controls.actions;
                accumulator -= 1.0 / 120.0;
                continue;
            }
            if ((game.mode == GAME_TITLE && start_edge) ||
                (game.mode == GAME_TIME_UP && start_edge) ||
                restart_edge) {
                if (game.mode == GAME_TITLE) {
                    campaign_score = 0;
                }
                best_progress = 0.0f;
                finish_scored = false;
                run_new_record = false;
            }
            native_game_update_controls(&game, 1.0f / 120.0f, controls);
            best_progress = fmaxf(best_progress,
                                  estimate_stage_progress_main(&game));
            if (game.mode == GAME_FINISHED && !finish_scored) {
                uint32_t race_pts = race_finish_bonus_points(
                    selected_level_index, game.time_remaining,
                    game.arcade_bonus_score, game.falls);
                bool new_time = false;
                bool new_score = false;
                campaign_score += race_pts;
                finish_scored = true;
                if (!arcade_preview_selected(options) &&
                    native_records_update_race(&records, selected_level_index,
                                               game.finish_time, race_pts,
                                               campaign_score, &new_time,
                                               &new_score)) {
                    run_new_record = true;
                    if (records_path[0] != '\0') {
                        (void)native_records_save(&records, records_path);
                    }
                }
            }
            rumble_for_events(gamepad, &game);
            if (gamepad != NULL && game.marble_hidden != prev_hidden_rumble &&
                game.shatter_time <= 0.0f && !game.player_captured) {
                SDL_RumbleGamepad(gamepad, (Uint16)(0.35f * 65535.0f),
                                  (Uint16)(0.60f * 65535.0f), 110);
            }
            prev_hidden_rumble = game.marble_hidden;
            native_audio_update(audio, &game);
            input.legacy_mouse_x *= expf(-8.0f / 120.0f);
            input.legacy_mouse_y *= expf(-8.0f / 120.0f);
            accumulator -= 1.0 / 120.0;
        }
        {
            RenderView view = native_game_render_view(
                &game, (float)(accumulator / (1.0 / 120.0)));
            view.paused = paused;
            view.audio_muted = native_audio_is_muted(audio);
            view.hud_toast = hud_toast;
            view.hud_toast_alpha =
                hud_toast != NULL
                    ? fminf(1.0f, (float)hud_toast_timer * 1.4f)
                    : 0.0f;
            if (!arcade_preview_selected(options) &&
                selected_level_index < NATIVE_RECORDS_RACE_COUNT) {
                view.best_score = records.best_campaign_score;
                view.best_race_time =
                    records.best_race_time[selected_level_index];
                view.new_record =
                    (game.mode == GAME_FINISHED && run_new_record);
            }
            view.score = campaign_score +
                         (finish_scored
                              ? 0u
                              : (uint32_t)(best_progress * 100.0f + 0.5f) *
                                    100u +
                                    game.arcade_bonus_score);
            if (!arcade_preview_selected(options) &&
                selected_level_index + 1 < native_level_count()) {
                view.has_next_race = true;
                view.next_time_bonus =
                    native_level_by_index(selected_level_index + 1)->time_limit;
            }
            if (!hd_gpu_render_window(window, &view)) {
                fprintf(stderr, "rendering failed: %s\n", SDL_GetError());
                goto cleanup;
            }
        }
    }
    result = 0;

cleanup:
    native_audio_destroy(audio);
    if (gamepad != NULL) SDL_CloseGamepad(gamepad);
    hd_gpu_shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}

int main(int argc, char **argv)
{
    Options options;
    if (!parse_options(argc, argv, &options)) {
        usage(stderr, argv[0]);
        return 2;
    }
    hd_gpu_set_camera_profile(options.camera_profile);
    hd_gpu_set_visual_style(options.retro ? HD_STYLE_RETRO_1984
                                          : HD_STYLE_NEON_HD);
    report_arcade_preview(&options);
    if (options.headless) return run_headless(&options);
    if (options.benchmark) return run_benchmark(&options);
    if (options.preview_path != NULL) return run_preview(&options);
    if (options.record_rgba_path != NULL) return run_record(&options);
    return run_interactive(&options);
}

