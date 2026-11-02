#ifndef MARBLE_NATIVE_RENDER_H
#define MARBLE_NATIVE_RENDER_H

#include "native_game.h"
#include "render_view.h"

#include <SDL3/SDL.h>

#include <stdbool.h>

bool native_render_frame(SDL_Renderer *renderer, const NativeGame *game);
bool native_render_view(SDL_Renderer *renderer, const RenderView *view);

#endif
