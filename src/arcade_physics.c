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

bool arcade_physics_height_fall(ArcadeSupportState support_state,
                                int32_t grounded_z, int32_t current_z)
{
    return support_state == ARCADE_SUPPORT_AIRBORNE &&
           wrap_sub_i32(grounded_z, current_z) > INT32_C(0x800000);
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

static int16_t wrap_sub_i16(int16_t left, int16_t right)
{
    uint16_t bits = (uint16_t)((uint16_t)left - (uint16_t)right);
    return bits < UINT16_C(0x8000)
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int16_t arithmetic_shift_right_word(int16_t value, unsigned shift)
{
    uint16_t bits = (uint16_t)value >> shift;
    if (value < 0) {
        bits |= (uint16_t)(UINT16_MAX << (16 - shift));
    }
    return sign_extend_word(bits);
}

static int16_t absolute_word(int16_t value)
{
    uint16_t bits = (uint16_t)value;
    if (value < 0) bits = (uint16_t)(UINT16_C(0) - bits);
    return sign_extend_word(bits);
}

static int32_t absolute_long_wrapped(int32_t value)
{
    return value < 0 ? u32_as_i32(UINT32_C(0) - (uint32_t)value) : value;
}

uint8_t arcade_physics_support_edge_mask(
    const ArcadeSupportTerrain *terrain,
    int16_t x_word, int16_t y_word,
    int16_t body_start_x_word, int16_t body_start_y_word)
{
    int16_t a;
    int16_t b;
    int16_t previous_a;
    int16_t previous_b;
    int16_t delta_a;
    int16_t delta_b;
    int fa;
    int fb;
    uint8_t mask = 0;

    if (terrain == NULL) return 0;
    a = arithmetic_shift_right_word(x_word, 3);
    b = arithmetic_shift_right_word(y_word, 3);
    previous_a = arithmetic_shift_right_word(body_start_x_word, 3);
    previous_b = arithmetic_shift_right_word(body_start_y_word, 3);
    delta_a = wrap_sub_i16(previous_a, a);
    delta_b = wrap_sub_i16(previous_b, b);
    fa = (int)((uint16_t)x_word & UINT16_C(7));
    fb = (int)((uint16_t)y_word & UINT16_C(7));

    if (terrain->edge_flag[0] >= 1 && terrain->edge_flag[0] < 3 &&
        fa < 4 && delta_a != 1 &&
        terrain->edge_height[0] > -1 && terrain->edge_height[0] < 4) {
        mask |= UINT8_C(1) << 0;
    }
    if (terrain->edge_flag[1] >= 1 && terrain->edge_flag[1] < 3 &&
        fb > 4 && delta_b != -1 &&
        terrain->edge_height[1] > -1 && terrain->edge_height[1] < 4) {
        mask |= UINT8_C(1) << 1;
    }
    if (terrain->edge_flag[2] >= 1 && terrain->edge_flag[2] < 3 &&
        fa > 4 && delta_a != -1 &&
        terrain->edge_height[2] > -1 && terrain->edge_height[2] < 4) {
        mask |= UINT8_C(1) << 2;
    }
    if (terrain->edge_flag[3] >= 1 && terrain->edge_flag[3] < 3 &&
        fb < 4 && delta_b != 1 &&
        terrain->edge_height[3] > -1 && terrain->edge_height[3] < 4) {
        mask |= UINT8_C(1) << 3;
    }
    if ((terrain->corner_bits & (UINT8_C(1) << 0)) != 0 &&
        fa < 4 && fb > 4 && delta_a == -1 && delta_b == 1 &&
        terrain->corner_height[0] < 4) {
        mask |= UINT8_C(1) << 4;
    }
    if ((terrain->corner_bits & (UINT8_C(1) << 1)) != 0 &&
        fa > 4 && fb > 4 && delta_a == 1 && delta_b == 1 &&
        terrain->corner_height[1] < 4) {
        mask |= UINT8_C(1) << 5;
    }
    if ((terrain->corner_bits & (UINT8_C(1) << 2)) != 0 &&
        fa > 4 && fb < 4 && delta_a == 1 && delta_b == -1 &&
        terrain->corner_height[2] < 4) {
        mask |= UINT8_C(1) << 6;
    }
    if ((terrain->corner_bits & (UINT8_C(1) << 3)) != 0 &&
        fa < 4 && fb < 4 && delta_a == -1 && delta_b == -1 &&
        terrain->corner_height[3] < 4) {
        mask |= UINT8_C(1) << 7;
    }
    return mask;
}

static bool terrain_push_edge_flag_qualifies(uint8_t flag)
{
    const int value = flag < UINT8_C(0x80)
                          ? (int)flag
                          : (int)flag - INT32_C(0x100);
    return value != 0 && value < 3;
}

void arcade_physics_apply_terrain_push(
    ArcadePlanarBody *body, const ArcadeSupportTerrain *terrain,
    int16_t x_word, int16_t y_word)
{
    static const int32_t push_table[4] = {
        INT32_C(0x3000), INT32_C(0x2c00),
        INT32_C(0x2800), INT32_C(0x2400),
    };
    const unsigned fa = (unsigned)((uint16_t)x_word & UINT16_C(7));
    const unsigned fb = (unsigned)((uint16_t)y_word & UINT16_C(7));

    if (body == NULL || terrain == NULL) {
        return;
    }

    /* ROM order: west, north, east, south, NW, NE, SE, SW. */
    if (terrain_push_edge_flag_qualifies(terrain->edge_flag[0]) &&
        terrain->edge_height[0] > 0 && fa < 4) {
        body->velocity_x = wrap_add_i32(
            body->velocity_x, push_table[fa]);
    }
    if (terrain_push_edge_flag_qualifies(terrain->edge_flag[1]) &&
        terrain->edge_height[1] > 0 && fb >= 4) {
        body->velocity_y = wrap_sub_i32(
            body->velocity_y, push_table[7 - fb]);
    }
    if (terrain_push_edge_flag_qualifies(terrain->edge_flag[2]) &&
        terrain->edge_height[2] > 0 && fa >= 4) {
        body->velocity_x = wrap_sub_i32(
            body->velocity_x, push_table[7 - fa]);
    }
    if (terrain_push_edge_flag_qualifies(terrain->edge_flag[3]) &&
        terrain->edge_height[3] > 0 && fb < 4) {
        body->velocity_y = wrap_add_i32(
            body->velocity_y, push_table[fb]);
    }

    if ((terrain->corner_bits & (UINT8_C(1) << 0)) != 0 &&
        terrain->edge_height[0] > 0 && fa < 4 && fb >= 4) {
        body->velocity_x = wrap_add_i32(
            body->velocity_x, push_table[fa]);
        body->velocity_y = wrap_sub_i32(
            body->velocity_y, push_table[7 - fb]);
    }
    if ((terrain->corner_bits & (UINT8_C(1) << 1)) != 0 &&
        terrain->edge_height[1] > 0 && fa >= 4 && fb >= 4) {
        body->velocity_x = wrap_sub_i32(
            body->velocity_x, push_table[7 - fa]);
        body->velocity_y = wrap_sub_i32(
            body->velocity_y, push_table[7 - fb]);
    }
    if ((terrain->corner_bits & (UINT8_C(1) << 2)) != 0 &&
        terrain->edge_height[2] > 0 && fa >= 4 && fb < 4) {
        body->velocity_x = wrap_sub_i32(
            body->velocity_x, push_table[7 - fa]);
        body->velocity_y = wrap_add_i32(
            body->velocity_y, push_table[fb]);
    }
    if ((terrain->corner_bits & (UINT8_C(1) << 3)) != 0 &&
        terrain->edge_height[3] > 0 && fa < 4 && fb < 4) {
        body->velocity_x = wrap_add_i32(
            body->velocity_x, push_table[fa]);
        body->velocity_y = wrap_add_i32(
            body->velocity_y, push_table[fb]);
    }
}

static bool support_tag_allows_mask(uint8_t tag)
{
    switch (tag) {
    case 0x00:
    case 0x10:
    case 0x12:
    case 0x17:
    case 0x18:
    case 0x20:
    case 0x2d:
    case 0x2e:
    case 0x2f:
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33:
    case 0x34:
    case 0x35:
    case 0x36:
    case 0x37:
    case 0x38:
    case 0x39:
    case 0x3a:
    case 0x3b:
        return true;
    default:
        return false;
    }
}

static int support_table_value(int distance)
{
    static const int8_t table[5] = {0, 0, 1, 2, 4};
    return table[distance];
}

static void scan_saved_support(ArcadeSupportBodyResult *result,
                               const ArcadeSupportBodyInput *input,
                               int16_t grid_x, int16_t grid_y,
                               int fa, int fb)
{
    int16_t delta_x = absolute_word(
        wrap_sub_i16(grid_x, result->memory.saved_grid_x));
    int16_t delta_y = absolute_word(
        wrap_sub_i16(grid_y, result->memory.saved_grid_y));
    int best_value = -1;
    int16_t best_height = 0;

    if (delta_x >= 2 || delta_y >= 2) return;
    for (unsigned bit = 0; bit < 8; ++bit) {
        int distance1 = 5;
        int distance2 = 5;
        int distance;
        int value;
        int16_t height;

        if ((result->memory.saved_mask & (UINT8_C(1) << bit)) == 0) {
            continue;
        }
        height = bit < 4 ? input->terrain.edge_height[bit]
                         : input->terrain.corner_height[bit - 4];
        switch (bit) {
        case 0:
            if (delta_x == 0) distance1 = fa;
            break;
        case 1:
            if (delta_y == 0) distance1 = 7 - fb;
            break;
        case 2:
            if (delta_x == 0) distance1 = 7 - fa;
            break;
        case 3:
            if (delta_y == 0) distance1 = fb;
            break;
        case 4:
            /* d5 was made absolute by 0x16454; its -1 test cannot fire. */
            if (delta_y != 1) {
                distance1 = fa;
                distance2 = 7 - fb;
            }
            break;
        case 5:
            if (delta_x != 1 && delta_y != 1) {
                distance1 = 7 - fa;
                distance2 = 7 - fb;
            }
            break;
        case 6:
            /* d6 was made absolute by 0x16472; its -1 test cannot fire. */
            if (delta_x != 1) {
                distance1 = 7 - fa;
                distance2 = fb;
            }
            break;
        case 7:
            /* Both ROM exclusions compare the already-absolute deltas to -1. */
            distance1 = fa;
            distance2 = fb;
            break;
        }
        if (distance1 >= 5 && distance2 >= 5) continue;
        if (distance1 < 5 && distance2 < 5) {
            distance = distance1 > distance2 ? distance1 : distance2;
        } else {
            distance = distance1 < 5 ? distance1 : distance2;
        }
        value = support_table_value(distance);
        if (best_value < 0 || value < best_value) {
            best_value = value;
            best_height = height;
        }
    }
    if (best_value < 0) {
        result->memory.state = ARCADE_SUPPORT_AIRBORNE;
        result->vertical.velocity_z = -ARCADE_PHYSICS_GRAVITY_STEP;
        return;
    }
    if ((int32_t)best_height > best_value) {
        uint32_t lift = (uint32_t)((int32_t)best_height - best_value) << 16;
        result->vertical.position_z = u32_as_i32(
            (uint32_t)result->vertical.position_z + lift);
    }
}

ArcadeSupportBodyResult arcade_physics_resolve_support_body(
    const ArcadeSupportBodyInput *input)
{
    ArcadeSupportBodyResult result = {0};
    uint8_t mask;
    int16_t grid_x;
    int16_t grid_y;
    int fa;
    int fb;

    if (input == NULL) return result;
    result.memory = input->memory;
    result.vertical = input->vertical;
    mask = arcade_physics_support_edge_mask(
        &input->terrain, input->x_word, input->y_word,
        input->body_start_x_word, input->body_start_y_word);
    result.edge_mask = mask;
    grid_x = arithmetic_shift_right_word(input->x_word, 3);
    grid_y = arithmetic_shift_right_word(input->y_word, 3);
    fa = (int)((uint16_t)input->x_word & UINT16_C(7));
    fb = (int)((uint16_t)input->y_word & UINT16_C(7));

    if (mask != 0 && support_tag_allows_mask(result.memory.surface_tag)) {
        if (result.memory.state == ARCADE_SUPPORT_GROUNDED) {
            result.memory.saved_mask = 0;
        }
        if (result.memory.saved_mask != mask &&
            result.memory.state != ARCADE_SUPPORT_AIRBORNE) {
            result.memory.state = ARCADE_SUPPORT_EDGE;
            result.memory.saved_grid_x = grid_x;
            result.memory.saved_grid_y = grid_y;
            result.memory.saved_mask = mask;
            result.vertical.velocity_z = -ARCADE_PHYSICS_GRAVITY_STEP;
        }
    } else if (mask == 0) {
        if (result.memory.state != ARCADE_SUPPORT_AIRBORNE) {
            int32_t clearance;
            result.memory.state = ARCADE_SUPPORT_GROUNDED;
            result.vertical.velocity_z = 0;
            clearance = wrap_sub_i32(result.vertical.position_z,
                                     input->terrain.floor_z);
            if (clearance > INT32_C(0x60000)) {
                result.memory.state = ARCADE_SUPPORT_AIRBORNE;
                result.memory.saved_grid_x = grid_x;
                result.memory.saved_grid_y = grid_y;
                result.vertical.velocity_z = -ARCADE_PHYSICS_GRAVITY_STEP;
            }
        }
    }

    if (result.memory.state == ARCADE_SUPPORT_EDGE) {
        scan_saved_support(&result, input, grid_x, grid_y, fa, fb);
    }

    result.resolver_memory = result.memory;
    result.resolver_vertical = result.vertical;

    {
        int32_t body_delta = absolute_long_wrapped(
            wrap_sub_i32(result.vertical.position_z, input->body_start_z));
        if (body_delta > INT32_C(0x80000) &&
            result.memory.surface_tag == 0 &&
            result.vertical.velocity_z <= 0) {
            result.memory.state = ARCADE_SUPPORT_AIRBORNE;
            result.memory.saved_grid_x = grid_x;
            result.memory.saved_grid_y = grid_y;
            result.vertical.velocity_z = -ARCADE_PHYSICS_GRAVITY_STEP;
        }
    }

    if (result.memory.state == ARCADE_SUPPORT_AIRBORNE &&
        input->terrain.floor_z >= result.vertical.position_z) {
        result.memory.state = ARCADE_SUPPORT_GROUNDED;
        result.vertical.velocity_z = 0;
        result.landing_severity = arcade_physics_landing_severity(
            input->grounded_z, input->terrain.floor_z);
        result.vertical.position_z = input->terrain.floor_z;
        result.landed = true;
    } else if (result.memory.state == ARCADE_SUPPORT_GROUNDED) {
        result.vertical.position_z = input->terrain.floor_z;
    }
    return result;
}
