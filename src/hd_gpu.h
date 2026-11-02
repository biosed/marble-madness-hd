#ifndef MARBLE_HD_GPU_H
#define MARBLE_HD_GPU_H

#include "render_view.h"

#include <SDL3/SDL.h>
#include <stdbool.h>

typedef enum HdPreset {
    HD_PRESET_LOW = 0,     /* Stock 24-CU BC-250 fallback (720p internal, 1024 shadow) */
    HD_PRESET_DEFAULT = 1, /* Unlocked BC-250 target (1080p internal, 2048 shadow, native HUD) */
    HD_PRESET_HIGH = 2,    /* Native resolution internal, 2048 shadow */
} HdPreset;

/*
 * Configure HDR10 ST2084 (PQ + BT.2020) output parameters.
 * Defaults: enable_hdr = true (auto-negotiated via SDL_WindowSupportsGPUSwapchainComposition),
 * peak_nits = 800.0f, paper_white_nits = 200.0f (matching KDE SDR brightness).
 * Can also be overridden via MARBLE_HDR=0|1, MARBLE_HDR_PEAK_NITS, MARBLE_HDR_PAPER_WHITE_NITS.
 */
void hd_gpu_set_hdr_config(bool enable_hdr, float peak_nits, float paper_white_nits);
const char *hd_gpu_get_swapchain_composition_name(void);

/*
 * Direct SDL_GPU window swapchain lifecycle (zero CPU readback).
 * Negotiates HDR10_ST2084 (PQ BT.2020) when supported, falling back to SDR.
 * Note: The SDL_Window must NOT have an SDL_Renderer attached.
 */
bool hd_gpu_init_window(SDL_Window *window, HdPreset preset);
bool hd_gpu_render_window(SDL_Window *window, const RenderView *view);

/*
 * Offscreen SDL_GPU rendering for SDL_Renderer bridge and --preview capture (always SDR).
 * Works under SDL_VIDEODRIVER=offscreen as well as desktop windows.
 */
bool hd_gpu_render_to_sdl_renderer(SDL_Renderer *renderer, const RenderView *view);
bool hd_gpu_save_preview_bmp(const RenderView *view, int width, int height,
                             HdPreset preset, const char *bmp_path);

/*
 * Deterministic M1/M5 GPU benchmark on Practice Race (or any NativeLevel).
 * Prints GPU device name, driver info, composition, internal/output resolution,
 * preset, average, 1% low, and worst frame time. Returns false on GPU/pipeline failure.
 */
bool hd_gpu_run_benchmark(const NativeLevel *level, int width, int height,
                          HdPreset preset, unsigned frames);

void hd_gpu_shutdown(void);

#endif
