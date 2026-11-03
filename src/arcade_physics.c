#include "arcade_physics.h"

#include <limits.h>
#include <stddef.h>

/* ROM 0x1EEF8, read by FUN_25E7C and FUN_261BC. */
static const uint16_t drag_table[17] = {
    0x0200, 0x0400, 0x0700, 0x0c00, 0x1000, 0x2000,
    0x3000, 0x4000, 0x5000, 0x5000, 0x5000, 0x5000,
    0x5000, 0x5000, 0x5000, 0x5000, 0x5000,
};

static int32_t u32_as_i32(uint32_t value)
{
    if (value <= (uint32_t)INT32_MAX) {
        return (int32_t)value;
    }
    return -1 - (int32_t)(UINT32_MAX - value);
}

static int32_t wrap_add_i32(int32_t left, int32_t right)
{
    return u32_as_i32((uint32_t)left + (uint32_t)right);
}

static int32_t wrap_sub_i32(int32_t left, int32_t right)
{
    return u32_as_i32((uint32_t)left - (uint32_t)right);
}

static int32_t arithmetic_shift_right(int32_t value, unsigned shift)
{
    uint32_t bits;

    if (shift == 0) {
        return value;
    }
    bits = (uint32_t)value >> shift;
    if (value < 0) {
        bits |= UINT32_MAX << (32 - shift);
    }
    return u32_as_i32(bits);
}

static int32_t sign_extend_word(uint16_t value)
{
    return value < UINT16_C(0x8000)
               ? (int32_t)value
               : (int32_t)value - INT32_C(0x10000);
}

static uint32_t absolute_bits(int32_t value)
{
    uint32_t bits = (uint32_t)value;
    return value < 0 ? UINT32_C(0) - bits : bits;
}

static uint16_t divu_word_quotient(uint32_t dividend, uint16_t divisor)
{
    uint32_t quotient;

    if (divisor == 0) {
        return (uint16_t)dividend;
    }
    quotient = dividend / divisor;
    if (quotient > UINT16_MAX) {
        /* 68010 DIVU overflow leaves the destination register unchanged. */
        return (uint16_t)dividend;
    }
    return (uint16_t)quotient;
}

static int32_t scaled_component(int32_t component, uint16_t ratio)
{
    int32_t component_word = sign_extend_word(
        (uint16_t)arithmetic_shift_right(component, 8));
    int32_t ratio_word = sign_extend_word(ratio);
    int32_t product = component_word * ratio_word;
    return arithmetic_shift_right(product, 6);
}

uint32_t arcade_physics_approx_norm(int32_t x, int32_t y)
{
    uint32_t absolute_x = absolute_bits(x);
    uint32_t absolute_y = absolute_bits(y);
    uint32_t major = absolute_x > absolute_y ? absolute_x : absolute_y;
    uint32_t minor = absolute_x > absolute_y ? absolute_y : absolute_x;
    uint32_t minor_term = ((minor >> 3) & UINT16_MAX) * UINT32_C(3);
    return major + minor_term;
}

static int32_t scaled_input_impulse(int32_t impulse,
                                    uint8_t player_state,
                                    int8_t loss_of_control_counter)
{
    int32_t factor;

    if (player_state != 1 && player_state != 5) {
        return impulse;
    }
    factor = 31 - (int32_t)loss_of_control_counter;
    if (player_state == 5 && factor < 4) {
        factor = 4;
    }
    return arithmetic_shift_right(impulse, 8) * factor * 8;
}

void arcade_physics_apply_input(ArcadePlanarBody *body,
                                int8_t trackball_x,
                                int8_t trackball_y,
                                uint8_t player_state,
                                int8_t loss_of_control_counter)
{
    int32_t impulse_x;
    int32_t impulse_y;

    if (body == NULL) {
        return;
    }
    impulse_x = (int32_t)trackball_x * ARCADE_PHYSICS_INPUT_GAIN;
    impulse_y = -(int32_t)trackball_y * ARCADE_PHYSICS_INPUT_GAIN;
    impulse_x = scaled_input_impulse(
        impulse_x, player_state, loss_of_control_counter);
    impulse_y = scaled_input_impulse(
        impulse_y, player_state, loss_of_control_counter);
    body->velocity_x = wrap_add_i32(body->velocity_x, impulse_x);
    body->velocity_y = wrap_add_i32(body->velocity_y, impulse_y);
}

void arcade_physics_cap_velocity(ArcadePlanarBody *body,
                                 uint8_t player_state)
{
    uint32_t magnitude;
    uint32_t cap;
    uint16_t divisor;
    uint16_t ratio;

    if (body == NULL) {
        return;
    }
    magnitude = arcade_physics_approx_norm(
        body->velocity_x, body->velocity_y);
    cap = player_state == 0 ? ARCADE_PHYSICS_NORMAL_SPEED_CAP
                            : ARCADE_PHYSICS_ALTERED_SPEED_CAP;
    if (magnitude <= cap) {
        return;
    }
    divisor = (uint16_t)(magnitude >> 8);
    ratio = divu_word_quotient(cap << 6, divisor);
    body->velocity_x = scaled_component(body->velocity_x, ratio);
    body->velocity_y = scaled_component(body->velocity_y, ratio);
}

void arcade_physics_integrate(ArcadePlanarBody *body)
{
    if (body == NULL) {
        return;
    }
    body->position_x = wrap_add_i32(body->position_x, body->velocity_x);
    body->position_y = wrap_add_i32(body->position_y, body->velocity_y);
}

bool arcade_physics_apply_confinement(ArcadePlanarBody *body,
                                      int32_t previous_x,
                                      int32_t previous_y)
{
    int32_t x_high;
    int32_t y_high;
    int32_t strip_position;
    int32_t old_velocity_x;
    int32_t old_velocity_y;
    int32_t tangent;

    if (body == NULL) {
        return false;
    }
    x_high = sign_extend_word(
        (uint16_t)((uint32_t)body->position_x >> 16));
    y_high = sign_extend_word(
        (uint16_t)((uint32_t)body->position_y >> 16));
    strip_position = sign_extend_word((uint16_t)(
        (uint16_t)y_high - (uint16_t)x_high + UINT16_C(0x0088)));
    old_velocity_x = body->velocity_x;
    old_velocity_y = body->velocity_y;
    if (!((strip_position < 4 && old_velocity_x > old_velocity_y) ||
          (strip_position > 0x011c && old_velocity_y > old_velocity_x))) {
        return false;
    }

    body->velocity_x = old_velocity_y;
    body->velocity_y = old_velocity_x;
    tangent = arithmetic_shift_right(
        wrap_add_i32(old_velocity_x, old_velocity_y), 1);
    body->position_x = wrap_add_i32(previous_x, tangent);
    body->position_y = wrap_add_i32(previous_y, tangent);
    return true;
}

static uint32_t interpolated_drag(uint32_t magnitude)
{
    unsigned index = (unsigned)((magnitude >> 15) & UINT32_C(0x0f));
    unsigned fraction = (unsigned)((magnitude >> 12) & UINT32_C(0x07));
    int32_t base = drag_table[index];
    int32_t delta = (int32_t)drag_table[index + 1] - base;
    return (uint32_t)(base + (delta * (int32_t)fraction) / 8);
}

static uint32_t residual_after_drag(uint32_t magnitude,
                                    uint32_t drag,
                                    unsigned multiplier)
{
    uint32_t total = drag * multiplier;
    return total >= magnitude ? 0 : magnitude - total;
}

void arcade_physics_apply_drag(ArcadePlanarBody *body,
                               ArcadeDragMode mode)
{
    uint32_t magnitude;
    uint32_t drag;
    uint32_t primary;
    uint32_t secondary;
    uint16_t divisor;
    uint16_t primary_ratio;
    uint16_t secondary_ratio;

    if (body == NULL) {
        return;
    }
    magnitude = arcade_physics_approx_norm(
        body->velocity_x, body->velocity_y);
    drag = interpolated_drag(magnitude);
    if (magnitude < UINT32_C(0x100)) {
        magnitude = UINT32_C(0x100);
    }

    switch (mode) {
    case ARCADE_DRAG_HIGH:
        primary = residual_after_drag(magnitude, drag, 4);
        secondary = primary;
        break;
    case ARCADE_DRAG_ANISOTROPIC:
        primary = residual_after_drag(magnitude, drag, 5);
        secondary = residual_after_drag(magnitude, drag, 1);
        break;
    case ARCADE_DRAG_BOOST:
        primary = magnitude + (drag >> 2);
        secondary = primary;
        break;
    case ARCADE_DRAG_DEFAULT:
    default:
        primary = residual_after_drag(magnitude, drag, 1);
        secondary = primary;
        break;
    }

    divisor = (uint16_t)(magnitude >> 8);
    primary_ratio = divu_word_quotient(primary << 6, divisor);
    secondary_ratio = mode == ARCADE_DRAG_ANISOTROPIC
                          ? divu_word_quotient(secondary << 6, divisor)
                          : primary_ratio;
    body->velocity_x = scaled_component(body->velocity_x, primary_ratio);
    body->velocity_y = scaled_component(body->velocity_y, secondary_ratio);
}

static int16_t boosted_gradient(int16_t gradient)
{
    int32_t absolute = gradient < 0 ? -(int32_t)gradient : (int32_t)gradient;
    uint16_t bits;

    if (absolute < 0x0c) {
        return gradient;
    }
    bits = (uint16_t)gradient;
    bits = (uint16_t)(bits << 2);
    return (int16_t)sign_extend_word(bits);
}

void arcade_physics_apply_slope(ArcadePlanarBody *body,
                                int16_t gradient_x,
                                int16_t gradient_y,
                                bool reverse_slope)
{
    int32_t impulse_x;
    int32_t impulse_y;

    if (body == NULL) {
        return;
    }
    impulse_x = (int32_t)boosted_gradient(gradient_x) * INT32_C(0x800);
    impulse_y = (int32_t)boosted_gradient(gradient_y) * INT32_C(0x800);
    if (reverse_slope) {
        body->velocity_x = wrap_add_i32(body->velocity_x, impulse_x);
        body->velocity_y = wrap_add_i32(body->velocity_y, impulse_y);
    } else {
        body->velocity_x = wrap_sub_i32(body->velocity_x, impulse_x);
        body->velocity_y = wrap_sub_i32(body->velocity_y, impulse_y);
    }
}

void arcade_physics_planar_step(ArcadePlanarBody *body,
                                const ArcadePlanarStep *step)
{
    if (body == NULL || step == NULL) {
        return;
    }
    if (step->airborne) {
        arcade_physics_begin_planar_body(
            body, step, ARCADE_SUPPORT_AIRBORNE);
        return;
    }
    arcade_physics_begin_planar_body(
        body, step, ARCADE_SUPPORT_GROUNDED);
    arcade_physics_finish_planar_body(
        body, step, ARCADE_SUPPORT_GROUNDED);
}

void arcade_physics_begin_planar_body(ArcadePlanarBody *body,
                                      const ArcadePlanarStep *step,
                                      ArcadeSupportState support_state)
{
    int32_t previous_x;
    int32_t previous_y;

    if (body == NULL || step == NULL) {
        return;
    }
    previous_x = body->position_x;
    previous_y = body->position_y;
    if (support_state != ARCADE_SUPPORT_AIRBORNE &&
        step->input_enabled) {
        arcade_physics_apply_input(body, step->trackball_x, step->trackball_y,
                                   step->player_state,
                                   step->loss_of_control_counter);
    }
    arcade_physics_cap_velocity(body, step->player_state);
    arcade_physics_integrate(body);
    arcade_physics_apply_confinement(body, previous_x, previous_y);
}

void arcade_physics_finish_planar_body(ArcadePlanarBody *body,
                                       const ArcadePlanarStep *step,
                                       ArcadeSupportState support_state)
{
    if (body == NULL || step == NULL ||
        support_state != ARCADE_SUPPORT_GROUNDED) {
        return;
    }
    arcade_physics_apply_drag(body, step->drag_mode);
    arcade_physics_apply_slope(body, step->gradient_x, step->gradient_y,
                               step->reverse_slope);
}

int32_t arcade_physics_apply_gravity(int32_t velocity_z)
{
    int32_t next = wrap_sub_i32(velocity_z, ARCADE_PHYSICS_GRAVITY_STEP);
    if (next < -ARCADE_PHYSICS_TERMINAL_FALL_SPEED) {
        next = -ARCADE_PHYSICS_TERMINAL_FALL_SPEED;
    }
    return next;
}

void arcade_physics_vertical_air_step(ArcadeVerticalBody *body)
{
    if (body == NULL) {
        return;
    }
    body->velocity_z = arcade_physics_apply_gravity(body->velocity_z);
    body->position_z = wrap_add_i32(body->position_z, body->velocity_z);
}

void arcade_physics_vertical_edge_step(ArcadeVerticalBody *body)
{
    if (body == NULL) {
        return;
    }
    body->position_z = wrap_add_i32(body->position_z, body->velocity_z);
}

uint8_t arcade_physics_landing_severity(int32_t grounded_z,
                                        int32_t landing_z)
{
    uint32_t difference = absolute_bits(
        wrap_sub_i32(grounded_z, landing_z));
    uint32_t severity = difference >> 15;
    return severity > UINT8_MAX ? UINT8_MAX : (uint8_t)severity;
}

bool arcade_physics_add_stun(ArcadeStunState *stun, uint8_t severity)
{
    unsigned target;
    int difference;
    int midpoint;

    if (stun == NULL) {
        return false;
    }
    target = (unsigned)stun->target + severity;
    if (target > 127u) {
        target = 127u;
    }
    stun->target = (uint8_t)target;
    stun->active = true;
    difference = (int)stun->target - (int)stun->level;
    midpoint = (int)stun->level +
               (difference >= 0 ? difference / 2
                                : -((-difference + 1) / 2));
    return midpoint <= 31;
}

void arcade_physics_step_stun(ArcadeStunState *stun)
{
    if (stun == NULL || !stun->active) {
        return;
    }
    if (stun->target > 0) {
        --stun->target;
    }
    if (stun->target >= stun->level) {
        ++stun->level;
    } else if (stun->level > 0) {
        --stun->level;
    }
    if (stun->level == 0) {
        stun->active = false;
    }
}

void arcade_physics_finish_stun_body(ArcadeStunState *stun,
                                     bool landing_added,
                                     bool was_active)
{
    if (!landing_added || was_active) {
        arcade_physics_step_stun(stun);
    }
}

unsigned arcade_physics_stun_visible_bodies(const ArcadeStunState *stun)
{
    ArcadeStunState remaining;
    unsigned bodies = 0;

    if (stun == NULL) {
        return 0;
    }
    remaining = *stun;
    while (remaining.active && bodies < 256u) {
        ++bodies;
        arcade_physics_step_stun(&remaining);
    }
    return bodies;
}
