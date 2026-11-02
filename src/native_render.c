#include "native_render.h"
#include "hd_gpu.h"

bool native_render_view(SDL_Renderer *renderer, const RenderView *view)
{
    return hd_gpu_render_to_sdl_renderer(renderer, view);
}

bool native_render_frame(SDL_Renderer *renderer, const NativeGame *game)
{
    RenderView view = native_game_render_view(game, 1.0f);
    return hd_gpu_render_to_sdl_renderer(renderer, &view);
}
