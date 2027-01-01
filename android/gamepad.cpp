#include "gamepad.h"

#include <algorithm>
#include <android/keycodes.h>
#include <math.h>
#include <string.h>

namespace {

constexpr float kRest = .15f;    // of a stick: worn ones do not come back to the middle
constexpr float kPulled = .3f;  // from here on, a trigger is pressed
constexpr float kHat = .5f;

// Without the middle, and without a jump where it ends.
void stick(const float *in, float *out) {
    float length = hypotf(in[0], in[1]);
    if (length <= kRest) return;
    float scale = std::min((length - kRest) / (1 - kRest), 1.0f) / length;
    out[0] = in[0] * scale, out[1] = -in[1] * scale;  // for the game up is positive
}

}  // namespace

Gamepad::Gamepad(int vendor, int product, const char *name)
    // The ones of GameSir can pass for those of other makers, but have the letters of Xbox.
    : glyphs_(strcasestr(name, "gamesir") ? RECOMP_GLYPHS_XBOX
              : vendor == 0x054C   ? RECOMP_GLYPHS_PLAYSTATION
              : vendor == 0x057E ? RECOMP_GLYPHS_SWITCH
                                 : RECOMP_GLYPHS_XBOX),  // what most of the others copy
      joy_con_(vendor == 0x057E && (product == 0x2006 || product == 0x2007)) {}

uint64_t Gamepad::button(int keycode, int scancode) const {
    // Android has no key layout for the Joy-Con: two buttons come out swapped, and no d-pad.
    if (joy_con_) switch (scancode) {
            case 0x133: return RECOMP_PAD_X;  // BTN_NORTH
            case 0x134: return RECOMP_PAD_Y;  // BTN_WEST
            case 0x220: return RECOMP_PAD_UP;
            case 0x221: return RECOMP_PAD_DOWN;
            case 0x222: return RECOMP_PAD_LEFT;
            case 0x223: return RECOMP_PAD_RIGHT;
        }
    switch (keycode) {
        case AKEYCODE_BUTTON_A: return RECOMP_PAD_B;  // below: A, cross
        case AKEYCODE_BUTTON_B: return RECOMP_PAD_A;  // right: B, circle
        case AKEYCODE_BUTTON_X: return RECOMP_PAD_Y;  // left: X, square
        case AKEYCODE_BUTTON_Y: return RECOMP_PAD_X;  // above: Y, triangle
        case AKEYCODE_BUTTON_L1: return RECOMP_PAD_L;
        case AKEYCODE_BUTTON_R1: return RECOMP_PAD_R;
        case AKEYCODE_BUTTON_L2: return RECOMP_PAD_ZL;
        case AKEYCODE_BUTTON_R2: return RECOMP_PAD_ZR;
        case AKEYCODE_BUTTON_THUMBL: return RECOMP_PAD_LEFT_STICK;
        case AKEYCODE_BUTTON_THUMBR: return RECOMP_PAD_RIGHT_STICK;
        case AKEYCODE_BUTTON_START: case AKEYCODE_MENU: return RECOMP_PAD_PLUS;
        case AKEYCODE_BUTTON_SELECT: case AKEYCODE_BACK: return RECOMP_PAD_MINUS;  // some Xbox ones say BACK
        case AKEYCODE_DPAD_LEFT: return RECOMP_PAD_LEFT;
        case AKEYCODE_DPAD_RIGHT: return RECOMP_PAD_RIGHT;
        case AKEYCODE_DPAD_UP: return RECOMP_PAD_UP;
        case AKEYCODE_DPAD_DOWN: return RECOMP_PAD_DOWN;
    }
    return 0;
}

recomp_pad Gamepad::pad() const {
    recomp_pad pad = {keys_, {}, {}};
    stick(axes_.left, pad.left), stick(axes_.right, pad.right);
    // Many models give a trigger, or the d-pad, as a key too: either is enough.
    if (axes_.left_trigger > kPulled) pad.buttons |= RECOMP_PAD_ZL;
    if (axes_.right_trigger > kPulled) pad.buttons |= RECOMP_PAD_ZR;
    if (axes_.hat[0] < -kHat) pad.buttons |= RECOMP_PAD_LEFT;
    if (axes_.hat[0] > kHat) pad.buttons |= RECOMP_PAD_RIGHT;
    if (axes_.hat[1] < -kHat) pad.buttons |= RECOMP_PAD_UP;
    if (axes_.hat[1] > kHat) pad.buttons |= RECOMP_PAD_DOWN;
    return pad;
}

void join(recomp_pad &to, const recomp_pad &from) {
    to.buttons |= from.buttons;
    if (!to.left[0] && !to.left[1]) std::copy(from.left, from.left + 2, to.left);
    if (!to.right[0] && !to.right[1]) std::copy(from.right, from.right + 2, to.right);
}
