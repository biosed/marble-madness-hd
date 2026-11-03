#ifndef ARCADE_INPUT_SDL_H
#define ARCADE_INPUT_SDL_H

/*
 * SDL events, gamepad reads and relative mouse mode for interactive play, apart
 * from run_interactive so tests/arcade_input_sdl_test.c can drive them.
 */

#include <SDL3/SDL.h>

#include "arcade_input_windup.h"

typedef struct NativeInputEvents {
    uint32_t keyboard;
    float legacy_mouse_x;
    float legacy_mouse_y;
    bool running;
} NativeInputEvents;

static inline void native_input_key(NativeInputEvents *state, SDL_Keycode key,
                                    bool down)
{
    uint32_t bit = 0;
    switch (key) {
    case SDLK_ESCAPE:
        if (down) state->running = false;
        return;
    case SDLK_UP: case SDLK_W: bit = INPUT_UP; break;
    case SDLK_DOWN: case SDLK_S: bit = INPUT_DOWN; break;
    case SDLK_LEFT: case SDLK_A: bit = INPUT_LEFT; break;
    case SDLK_RIGHT: case SDLK_D: bit = INPUT_RIGHT; break;
    case SDLK_RETURN: case SDLK_SPACE: bit = INPUT_START; break;
    case SDLK_R: bit = INPUT_RESTART; break;
    default: return;
    }
    if (down) state->keyboard |= bit;
    else state->keyboard &= ~bit;
}

/* Returns whether the event was one of these; the rest stay with the caller. */
static inline bool native_input_handle_event(NativeInputEvents *state,
                                             ArcadeInteractiveInput *arcade,
                                             NativeGame *game,
                                             const SDL_Event *event)
{
    switch (event->type) {
    case SDL_EVENT_QUIT:
        state->running = false;
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        arcade_interactive_set_focus(arcade, game, false);
        /* A key let go while unfocused never reports its release. */
        state->keyboard = 0;
        return true;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        arcade_interactive_set_focus(arcade, game, true);
        return true;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (arcade->focused || event->type == SDL_EVENT_KEY_UP) {
            native_input_key(state, event->key.key,
                             event->type == SDL_EVENT_KEY_DOWN);
        }
        return true;
    case SDL_EVENT_MOUSE_MOTION:
        if (game->level->arcade_physics_enabled) {
            arcade_interactive_add_mouse(arcade, event->motion.xrel,
                                         event->motion.yrel);
        } else {
            state->legacy_mouse_x = fmaxf(-1.0f, fminf(1.0f,
                state->legacy_mouse_x + event->motion.xrel * 0.025f));
            state->legacy_mouse_y = fmaxf(-1.0f, fminf(1.0f,
                state->legacy_mouse_y + event->motion.yrel * 0.025f));
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        uint32_t bit = event->button.button == SDL_BUTTON_LEFT
                           ? INPUT_START :
                       event->button.button == SDL_BUTTON_RIGHT
                           ? INPUT_RESTART : 0;
        if (arcade->focused || event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
            if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                state->keyboard |= bit;
            } else {
                state->keyboard &= ~bit;
            }
        }
        return true;
    }
    default:
        return false;
    }
}

/*
 * Opens the first gamepad and follows it. Only the edges of the gamepad being read
 * reset gamepad state; another pad coming or going changes nothing. Returns whether
 * the event was a connection event.
 */
static inline bool native_input_handle_gamepad_connection(
    SDL_Gamepad **gamepad, ArcadeInteractiveInput *arcade,
    const SDL_Event *event)
{
    if (event->type == SDL_EVENT_GAMEPAD_ADDED) {
        if (*gamepad == NULL) {
            *gamepad = SDL_OpenGamepad(event->gdevice.which);
            arcade_interactive_pad_changed(arcade);
        }
        return true;
    }
    if (event->type == SDL_EVENT_GAMEPAD_REMOVED) {
        if (*gamepad != NULL &&
            event->gdevice.which == SDL_GetGamepadID(*gamepad)) {
            SDL_CloseGamepad(*gamepad);
            *gamepad = NULL;
            arcade_interactive_pad_changed(arcade);
        }
        return true;
    }
    return false;
}

/*
 * Compares SDL's actual state each frame, with no remembered copy, so a failed
 * set is retried and a mode changed elsewhere is put right. A trackball has no
 * edge, so the mouse is captured during a race.
 */
static inline void arcade_input_reconcile_mouse(SDL_Window *window,
                                                const NativeGame *game,
                                                ArcadeInteractiveInput *input)
{
    bool wanted = arcade_interactive_capture_wanted(game, input->focused);
    if (SDL_GetWindowRelativeMouseMode(window) != wanted) {
        (void)SDL_SetWindowRelativeMouseMode(window, wanted);
        input->raw_mouse_x = 0;
        input->raw_mouse_y = 0;
    }
}

/* Gamepad only; the keyboard's axes are composed separately. */
static inline void native_gamepad_screen_axes(SDL_Gamepad *gamepad,
                                              float *screen_x, float *screen_y,
                                              uint32_t *actions)
{
    if (gamepad == NULL) return;
    *screen_x += arcade_pad_axis_from_raw(
        SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX));
    *screen_y += arcade_pad_axis_from_raw(
        SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY));
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) {
        *screen_x -= 1;
    }
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) {
        *screen_x += 1;
    }
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP)) {
        *screen_y -= 1;
    }
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) {
        *screen_y += 1;
    }
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START) ||
        SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH)) {
        *actions |= INPUT_START;
    }
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_BACK)) {
        *actions |= INPUT_RESTART;
    }
}

#endif
