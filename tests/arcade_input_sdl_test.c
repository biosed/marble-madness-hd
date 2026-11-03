/*
 * Drives input through SDL itself under the dummy video driver: pushed events
 * through SDL's queue, real relative mouse mode on a real SDL window, and a
 * virtual gamepad read back through SDL's gamepad API.
 *
 * Not covered here: run_interactive itself, which needs a GPU swapchain, and a
 * desktop's real focus and pointer behaviour.
 */
#include "arcade_input_sdl.h"
#include "levels_arcade_preview.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static NativeGame game;
static ArcadeInteractiveInput arcade;
static NativeInputEvents input;
static SDL_Gamepad *open_pad;

static void start_race(void)
{
    NativeControls idle = {0, 0, 0};
    native_game_init(&game, native_arcade_preview_level(
                                NATIVE_ARCADE_PREVIEW_PRACTICE));
    native_game_start(&game);
    while (game.countdown_time > 0) {
        native_game_update_controls(&game, 1.0f / 120.0f, idle);
    }
    arcade_interactive_init(&arcade);
    memset(&input, 0, sizeof(input));
    input.running = true;
}

/* Through SDL's queue, as run_interactive reads them. */
static void pump(void)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (native_input_handle_event(&input, &arcade, &game, &event)) continue;
        (void)native_input_handle_gamepad_connection(&open_pad, &arcade, &event);
    }
}

static void push_key(SDL_Keycode key, bool down)
{
    SDL_Event event;
    SDL_zero(event);
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.key = key;
    event.key.down = down;
    assert(SDL_PushEvent(&event));
}

static void push_window(Uint32 type, SDL_Window *window)
{
    SDL_Event event;
    SDL_zero(event);
    event.type = type;
    event.window.windowID = SDL_GetWindowID(window);
    assert(SDL_PushEvent(&event));
}

static void push_motion(float x, float y)
{
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.xrel = x;
    event.motion.yrel = y;
    assert(SDL_PushEvent(&event));
}

static void push_button(Uint8 button, bool down)
{
    SDL_Event event;
    SDL_zero(event);
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN
                      : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = button;
    event.button.down = down;
    assert(SDL_PushEvent(&event));
}

static void test_keys(void)
{
    start_race();
    push_key(SDLK_DOWN, true);
    push_key(SDLK_A, true);
    pump();
    assert(input.keyboard == (INPUT_DOWN | INPUT_LEFT));
    (void)arcade_interactive_tick(&arcade, &game, input.keyboard, 0, 0, 0);
    assert(arcade.key.wind == ARCADE_WIND_CHARGE);
    push_key(SDLK_DOWN, false);
    pump();
    assert(input.keyboard == INPUT_LEFT);
    push_key(SDLK_ESCAPE, true);
    pump();
    assert(!input.running);
}

static void test_focus_loss(SDL_Window *window)
{
    int i;
    start_race();
    push_key(SDLK_S, true);
    push_key(SDLK_A, true);
    pump();
    for (i = 0; i < 20; ++i) {
        (void)arcade_interactive_tick(&arcade, &game, input.keyboard, 0, 0, 0);
    }
    push_motion(30, -10);
    pump();
    assert(arcade.key.wind > 0 && arcade.raw_mouse_x != 0);
    assert(game.arcade_trackball_x != 0 || game.arcade_trackball_y != 0);

    push_window(SDL_EVENT_WINDOW_FOCUS_LOST, window);
    pump();
    assert(!arcade.focused);
    assert(input.keyboard == 0);
    assert(arcade.key.wind == 0 && arcade.pad.wind == 0);
    assert(arcade.raw_mouse_x == 0 && arcade.raw_mouse_y == 0);
    assert(game.arcade_trackball_x == 0 && game.arcade_trackball_y == 0);

    /* Presses while away don't stick, including mouse action buttons. */
    push_key(SDLK_S, true);
    push_button(SDL_BUTTON_LEFT, true);
    push_button(SDL_BUTTON_RIGHT, true);
    pump();
    assert(input.keyboard == 0);

    /* Releases remain accepted so stale action state can still clear. */
    input.keyboard = INPUT_START | INPUT_RESTART;
    push_button(SDL_BUTTON_LEFT, false);
    push_button(SDL_BUTTON_RIGHT, false);
    pump();
    assert(input.keyboard == 0);

    /* A second unfocused DOWN cannot latch across focus regain. */
    push_button(SDL_BUTTON_LEFT, true);
    push_button(SDL_BUTTON_RIGHT, true);
    pump();
    assert(input.keyboard == 0);

    push_window(SDL_EVENT_WINDOW_FOCUS_GAINED, window);
    pump();
    assert(arcade.focused);
    assert(input.keyboard == 0);
    push_key(SDLK_S, true);
    pump();
    assert(input.keyboard == INPUT_DOWN);
}

static void test_mouse_events(void)
{
    start_race();
    push_motion(10, 0);
    pump();
    (void)arcade_interactive_tick(&arcade, &game, 0, 0, 0, 0);
    assert(game.arcade_trackball_x == (int)lroundf(marble_world_x(10, 0)));
    assert(game.arcade_trackball_y == (int)lroundf(-marble_world_y(10, 0)));

    /* Oversized motion through the queue is refused before any conversion. */
    start_race();
    push_motion(1e30f, NAN);
    push_motion(40000.0f, 0);
    pump();
    assert(arcade.raw_mouse_x == 0 && arcade.raw_mouse_y == 0);
}

static void test_relative_mode(SDL_Window *window)
{
    start_race();
    assert(SDL_SetWindowRelativeMouseMode(window, false));
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(SDL_GetWindowRelativeMouseMode(window));

    /* Changed behind its back: there's no remembered copy to be fooled by. */
    assert(SDL_SetWindowRelativeMouseMode(window, false));
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(SDL_GetWindowRelativeMouseMode(window));

    /* A change discards motion read in the other mode. */
    assert(SDL_SetWindowRelativeMouseMode(window, false));
    push_motion(30, 30);
    pump();
    assert(arcade.raw_mouse_x != 0);
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(arcade.raw_mouse_x == 0 && arcade.raw_mouse_y == 0);

    /* Steady state leaves unread motion alone. */
    push_motion(30, 30);
    pump();
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(arcade.raw_mouse_x != 0);

    /* Focus lost through the queue releases on the next frame, and back. */
    push_window(SDL_EVENT_WINDOW_FOCUS_LOST, window);
    pump();
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(!SDL_GetWindowRelativeMouseMode(window));
    push_window(SDL_EVENT_WINDOW_FOCUS_GAINED, window);
    pump();
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(SDL_GetWindowRelativeMouseMode(window));

    /* Out of the race. */
    game.mode = GAME_FINISHED;
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(!SDL_GetWindowRelativeMouseMode(window));
    game.mode = GAME_TITLE;
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(!SDL_GetWindowRelativeMouseMode(window));

    /* A set that fails can't stick: this one can't succeed, it just retries. */
    start_race();
    arcade_input_reconcile_mouse(NULL, &game, &arcade);
    arcade_input_reconcile_mouse(NULL, &game, &arcade);
    arcade_input_reconcile_mouse(window, &game, &arcade);
    assert(SDL_GetWindowRelativeMouseMode(window));
    assert(SDL_SetWindowRelativeMouseMode(window, false));
}

static SDL_JoystickID attach_pad(const char *name)
{
    SDL_VirtualJoystickDesc desc;
    SDL_JoystickID id;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = name;
    id = SDL_AttachVirtualJoystick(&desc);
    assert(id != 0);
    return id;
}

/* Wound-up gamepad and keyboard state, so a reset of either would show. */
static void seed_both(void)
{
    arcade.pad.wind = 100;
    arcade.pad.remainder_x = 0.25f;
    arcade.pad.remainder_y = -0.25f;
    arcade.key.wind = 40;
    arcade.key.remainder_x = 0.5f;
    arcade.key.remainder_y = -0.5f;
}

static void assert_key_kept(void)
{
    assert(arcade.key.wind == 40);
    assert(arcade.key.remainder_x == 0.5f);
    assert(arcade.key.remainder_y == -0.5f);
}

static void assert_pad_reset(void)
{
    assert(arcade.pad.wind == 0);
    assert(arcade.pad.remainder_x == 0 && arcade.pad.remainder_y == 0);
}

static void assert_pad_kept(void)
{
    assert(arcade.pad.wind == 100);
    assert(arcade.pad.remainder_x == 0.25f);
    assert(arcade.pad.remainder_y == -0.25f);
}

/* The events SDL itself raises for a device appearing and going. */
static void test_gamepad_hot_plug(void)
{
    SDL_JoystickID first;
    SDL_JoystickID second;

    start_race();
    open_pad = NULL;
    pump();

    /* Connect edge. */
    seed_both();
    first = attach_pad("marble test pad one");
    SDL_UpdateGamepads();
    pump();
    assert(open_pad != NULL);
    assert(SDL_GetGamepadID(open_pad) == first);
    assert_pad_reset();
    assert_key_kept();

    /* Another device coming or going changes nothing about the one being read. */
    seed_both();
    second = attach_pad("marble test pad two");
    SDL_UpdateGamepads();
    pump();
    assert(SDL_GetGamepadID(open_pad) == first);
    assert_pad_kept();
    assert_key_kept();
    assert(SDL_DetachVirtualJoystick(second));
    SDL_UpdateGamepads();
    pump();
    assert(SDL_GetGamepadID(open_pad) == first);
    assert_pad_kept();
    assert_key_kept();

    /* Disconnect edge. */
    assert(SDL_DetachVirtualJoystick(first));
    SDL_UpdateGamepads();
    pump();
    assert(open_pad == NULL);
    assert_pad_reset();
    assert_key_kept();

    /* A different device afterwards inherits nothing. */
    seed_both();
    first = attach_pad("marble test pad three");
    SDL_UpdateGamepads();
    pump();
    assert(open_pad != NULL);
    assert_pad_reset();
    assert_key_kept();
    SDL_CloseGamepad(open_pad);
    open_pad = NULL;
    assert(SDL_DetachVirtualJoystick(first));
    SDL_UpdateGamepads();
    pump();
}

static void test_virtual_gamepad(void)
{
    SDL_JoystickID id;
    SDL_Joystick *joystick;
    SDL_Gamepad *gamepad;
    float x;
    float y;
    uint32_t actions;
    int i;

    id = attach_pad("marble test pad");
    gamepad = SDL_OpenGamepad(id);
    assert(gamepad != NULL);
    joystick = SDL_GetGamepadJoystick(gamepad);
    assert(joystick != NULL);

    start_race();
    /* Inside the deadzone. */
    assert(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 3000));
    SDL_UpdateGamepads();
    x = 0; y = 0; actions = 0;
    native_gamepad_screen_axes(gamepad, &x, &y, &actions);
    assert(x == 0 && y == 0);

    /* Full stick through SDL winds up on the pad's own state. */
    assert(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767));
    SDL_UpdateGamepads();
    for (i = 0; i < 54; ++i) {
        x = 0; y = 0; actions = 0;
        native_gamepad_screen_axes(gamepad, &x, &y, &actions);
        assert(x == 1.0f);
        (void)arcade_interactive_tick(&arcade, &game, 0, x, y, actions);
    }
    assert(arcade.pad.wind == ARCADE_WIND_FULL && arcade.key.wind == 0);

    /* A part-way stick reads proportionally and keeps the wind. */
    assert(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 19660));
    SDL_UpdateGamepads();
    x = 0; y = 0; actions = 0;
    native_gamepad_screen_axes(gamepad, &x, &y, &actions);
    assert(fabsf(x - 0.5238f) < 0.001f);
    (void)arcade_interactive_tick(&arcade, &game, 0, x, y, actions);
    assert(arcade.pad.wind == ARCADE_WIND_FULL);

    /* Buttons. */
    assert(SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true));
    SDL_UpdateGamepads();
    x = 0; y = 0; actions = 0;
    native_gamepad_screen_axes(gamepad, &x, &y, &actions);
    assert((actions & INPUT_START) != 0);

    SDL_CloseGamepad(gamepad);
    assert(SDL_DetachVirtualJoystick(id));
    SDL_UpdateGamepads();
    pump();
}

int main(void)
{
    SDL_Window *window;
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL init: %s\n", SDL_GetError());
        return 1;
    }
    window = SDL_CreateWindow("marble input test", 64, 64, 0);
    assert(window != NULL);
    test_keys();
    test_focus_loss(window);
    test_mouse_events();
    test_relative_mode(window);
    test_gamepad_hot_plug();
    test_virtual_gamepad();
    SDL_DestroyWindow(window);
    SDL_Quit();
    puts("arcade input SDL tests passed");
    return 0;
}
