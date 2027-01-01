#include "touch.h"

#include <algorithm>
#include <math.h>
#include <string.h>
#include <string>

namespace {

constexpr float kReach = 1.3f;  // a finger is less precise than the drawing
constexpr float kDrag = 18;     // from here on, it aims
constexpr int64_t kWait = 60;   // milliseconds a button that aims waits for the finger to move
constexpr int64_t kAfter = 250;  // and that the direction lasts after the finger: hits do not come out at once
constexpr uint64_t kAimed = RECOMP_PAD_A | RECOMP_PAD_X | RECOMP_PAD_Y;  // cast, special and attack

struct Button {
    uint64_t bit;
    float x, y, radius;
    const char *label;
    float alpha = 1;  // over the normal one
    bool shown = true;
};

// Positions on a screen 1280 wide. On a wider one each side stays next to its edge.
enum Side { kLeftSide, kMiddle, kRightSide };

// The face buttons are placed as on the console: A on the right, B below.
constexpr struct {
    Button button;
    Side side;
} kLayout[] = {
    {{RECOMP_PAD_A, 1175, 500, 48, "A"}, kRightSide},   {{RECOMP_PAD_B, 1090, 585, 48, "B"}, kRightSide},
    {{RECOMP_PAD_X, 1090, 415, 48, "X"}, kRightSide},   {{RECOMP_PAD_Y, 1005, 500, 48, "Y"}, kRightSide},
    {{RECOMP_PAD_L, 210, 285, 42, "L"}, kLeftSide},     {{RECOMP_PAD_ZL, 95, 300, 42, "ZL"}, kLeftSide},
    {{RECOMP_PAD_R, 1065, 285, 42, "R"}, kRightSide},   {{RECOMP_PAD_ZR, 1185, 320, 42, "ZR"}, kRightSide},
    {{RECOMP_PAD_MINUS, 560, 46, 28, "-"}, kMiddle},    {{RECOMP_PAD_PLUS, 720, 46, 28, "+"}, kMiddle},
};

constexpr int kButtonCount = std::size(kLayout), kStickIndex = kButtonCount;
static_assert(kButtonCount + 1 == TouchControls::kControls);
constexpr const char *kNames[] = {"a", "b", "x", "y", "l", "zl", "r", "zr", "minus", "plus", "stick"};
constexpr int kSmallest = 50, kLargest = 200, kSizeStep = 10;
constexpr int kFaintest = 25, kStrongest = 200, kAlphaStep = 25;
TouchChange g_changes[TouchControls::kControls];

// Without them the player could not walk, nor open the menu to bring them back.
bool can_hide(int control) { return control != kStickIndex && kLayout[control].button.bit != RECOMP_PAD_PLUS; }

struct Layout {
    float added = 0;  // width over 1280
    std::vector<Button> buttons;
    Button left;  // the stick

    explicit Layout(float width) : added(width - 1280) {
        for (int i = 0; i < kButtonCount; i++) buttons.push_back(changed(original(width, i), g_changes[i]));
        left = changed(original(width, kStickIndex), g_changes[kStickIndex]);
    }
    static Button original(float width, int control) {
        // With room to spare, the left side leaves free the edge, where the game shows the state of
        // the character, and the camera of the phone is.
        float added = width - 1280, left_by = std::min(added / 4, 80.0f);
        if (control == kStickIndex) return {0, 180 + left_by, 500, 95, ""};
        auto [button, side] = kLayout[control];
        button.x += side == kLeftSide ? left_by : side == kMiddle ? added / 2 : added;
        return button;
    }
    float width() const { return added + 1280; }
    const Button &control(int i) const { return i == kStickIndex ? left : buttons[i]; }
    Button changed(Button button, const TouchChange &change) const {
        button.radius *= change.size / 100.0f, button.alpha = change.alpha / 100.0f, button.shown = change.shown;
        button.x = std::clamp(button.x + change.dx, button.radius, width() - button.radius);
        button.y = std::clamp(button.y + change.dy, button.radius, 720 - button.radius);
        return button;
    }
    // The stick starts wherever the finger lands around its place, down to the edge of the screen.
    bool near_stick(float x, float y) const {
        return fabsf(x - left.x) < std::max(340.0f, left.radius) && y > left.y - std::max(150.0f, left.radius);
    }

    const Button *button_at(float x, float y) const {
        const Button *best = nullptr;
        float closest = kReach;
        for (const Button &button : buttons) {
            float distance = hypotf(x - button.x, y - button.y) / button.radius;
            if (button.shown && distance < closest) closest = distance, best = &button;
        }
        return best;
    }
};
Layout g_layout(1280);

// Offset of the finger from the centre of its stick, at most 1 long. The y axis goes down.
void deflection(float dx, float dy, float radius, float *out) {
    float length = std::max(hypotf(dx, dy) / radius, 1.0f);
    out[0] = dx / radius / length, out[1] = dy / radius / length;
}

// Strokes of each label, in a box from -1 to 1. A pair of 9 lifts the pen.
struct Glyph {
    char name;
    std::vector<float> points;
};
const std::vector<Glyph> &glyphs() {
    static const std::vector<Glyph> all = {
        {'A', {-.6, .8, 0, -.8, .6, .8, 9, 9, -.37, .2, .37, .2}},
        {'B', {-.5, 0, -.5, -.8, .2, -.8, .45, -.6, .45, -.2, .2, 0, -.5, 0, -.5, .8, .25, .8, .55, .6, .55, .2, .2, 0}},
        {'X', {-.55, -.8, .55, .8, 9, 9, .55, -.8, -.55, .8}},
        {'Y', {-.6, -.8, 0, 0, .6, -.8, 9, 9, 0, 0, 0, .8}},
        {'L', {-.45, -.8, -.45, .8, .5, .8}},
        {'R', {-.5, .8, -.5, -.8, .25, -.8, .5, -.6, .5, -.2, .25, 0, -.5, 0, 9, 9, .05, 0, .55, .8}},
        {'Z', {-.5, -.8, .5, -.8, -.5, .8, .5, .8}},
        {'P', {-.5, .8, -.5, -.8, .25, -.8, .5, -.6, .5, -.2, .25, 0, -.5, 0}},
        {'F', {.5, -.8, -.5, -.8, -.5, .8, 9, 9, -.5, 0, .35, 0}},
        {'S', {.5, -.6, .25, -.8, -.25, -.8, -.5, -.6, -.5, -.2, -.25, 0, .25, 0, .5, .2, .5, .6, .25, .8, -.25, .8, -.5, .6}},
        {'0', {-.25, -.8, .25, -.8, .5, -.5, .5, .5, .25, .8, -.25, .8, -.5, .5, -.5, -.5, -.25, -.8}},
        {'1', {-.3, -.5, .1, -.8, .1, .8}},
        {'2', {-.5, -.5, -.25, -.8, .25, -.8, .5, -.5, .5, -.2, -.5, .8, .5, .8}},
        {'3', {-.5, -.6, -.2, -.8, .25, -.8, .5, -.55, .5, -.25, .2, 0, -.1, 0, 9, 9, .2, 0, .5, .25, .5, .55, .25, .8, -.2, .8, -.5, .6}},
        {'4', {.25, .8, .25, -.8, -.55, .3, .55, .3}},
        {'5', {.45, -.8, -.45, -.8, -.5, -.1, .2, -.1, .5, .15, .5, .55, .25, .8, -.25, .8, -.5, .6}},
        {'6', {.4, -.7, .2, -.8, -.2, -.8, -.5, -.5, -.5, .5, -.25, .8, .25, .8, .5, .5, .5, .2, .25, -.1, -.25, -.1, -.5, .2}},
        {'7', {-.5, -.8, .5, -.8, -.1, .8}},
        {'8', {-.2, -.05, -.45, -.3, -.45, -.6, -.2, -.8, .2, -.8, .45, -.6, .45, -.3, .2, -.05, -.2, -.05, -.5, .25, -.5, .55, -.25, .8, .25, .8, .5, .55, .5, .25, .2, -.05}},
        {'9', {-.4, .7, -.2, .8, .2, .8, .5, .5, .5, -.5, .25, -.8, -.25, -.8, -.5, -.5, -.5, -.2, -.25, .1, .25, .1, .5, -.2}},
        {'C', {.5, -.6, .25, -.8, -.25, -.8, -.5, -.5, -.5, .5, -.25, .8, .25, .8, .5, .6}},
        {'D', {-.5, -.8, .15, -.8, .5, -.45, .5, .45, .15, .8, -.5, .8, -.5, -.8}},
        {'E', {.5, -.8, -.5, -.8, -.5, .8, .5, .8, 9, 9, -.5, 0, .3, 0}},
        {'G', {.5, -.6, .25, -.8, -.25, -.8, -.5, -.5, -.5, .5, -.25, .8, .25, .8, .5, .5, .5, .1, .1, .1}},
        {'H', {-.5, -.8, -.5, .8, 9, 9, .5, -.8, .5, .8, 9, 9, -.5, 0, .5, 0}},
        {'I', {0, -.8, 0, .8}},
        {'J', {.35, -.8, .35, .5, .1, .8, -.2, .8, -.45, .5}},
        {'K', {-.45, -.8, -.45, .8, 9, 9, .5, -.8, -.45, .1, 9, 9, -.1, -.2, .55, .8}},
        {'M', {-.6, .8, -.6, -.8, 0, .1, .6, -.8, .6, .8}},
        {'N', {-.5, .8, -.5, -.8, .5, .8, .5, -.8}},
        {'~', {-.5, .8, -.5, -.6, .5, .8, .5, -.6, 9, 9, -.35, -1.05, -.1, -1.2, .1, -1.05, .35, -1.2}},  // N with tilde
        {'O', {-.25, -.8, .25, -.8, .5, -.5, .5, .5, .25, .8, -.25, .8, -.5, .5, -.5, -.5, -.25, -.8}},
        {'T', {-.55, -.8, .55, -.8, 9, 9, 0, -.8, 0, .8}},
        {'U', {-.5, -.8, -.5, .5, -.25, .8, .25, .8, .5, .5, .5, -.8}},
        {'V', {-.55, -.8, 0, .8, .55, -.8}},
        {'W', {-.65, -.8, -.35, .8, 0, -.3, .35, .8, .65, -.8}},
        {'%', {.5, -.8, -.5, .8, 9, 9, -.5, -.75, -.25, -.75, -.25, -.45, -.5, -.45, -.5, -.75, 9, 9, .25, .45, .5, .45, .5, .75, .25, .75, .25, .45}},
        {'-', {-.7, 0, .7, 0}},
        {'+', {-.7, 0, .7, 0, 9, 9, 0, -.7, 0, .7}},
    };
    return all;
}

void circle(std::vector<recomp_shape> &out, float x, float y, float radius, float line, float alpha) {
    out.push_back({x, y, x, y, radius, line, alpha});
}

void text(std::vector<recomp_shape> &out, const char *label, float x, float y, float size, float alpha,
          float thick = 2.2f) {
    x -= (strlen(label) - 1) * size * .75f;
    for (const char *c = label; *c; c++, x += size * 1.5f)
        for (const Glyph &glyph : glyphs()) {
            if (glyph.name != *c) continue;
            const auto &p = glyph.points;
            for (size_t i = 0; i + 3 < p.size(); i += 2)
                if (p[i] != 9 && p[i + 2] != 9)
                    out.push_back({x + p[i] * size, y + p[i + 1] * size, x + p[i + 2] * size,
                                   y + p[i + 3] * size, thick, 0, alpha});
        }
}

void label(std::vector<recomp_shape> &out, const Button &button, float alpha) {
    text(out, button.label, button.x, button.y, button.radius * (button.label[1] ? .36f : .45f), alpha);
}

// The panel of the editor, in the middle of the screen, where nothing is while playing.
constexpr float kPanelX = 310, kPanelTop = 215, kPanelBottom = 495;
enum Action { kNothing, kSmaller, kLarger, kFainter, kStronger, kHide, kReset, kUndo, kDone };
constexpr struct {
    Action action;
    float x, y, half;  // from the middle; half the length of its straight part
} kPanel[] = {
    {kSmaller, 20, 318, 0}, {kLarger, 200, 318, 0}, {kFainter, 20, 378, 0}, {kStronger, 200, 378, 0},
    {kHide, -225, 452, 44}, {kReset, -75, 452, 44}, {kUndo, 75, 452, 44}, {kDone, 225, 452, 44},
};
constexpr float kKeyRadius = 24;

Action action_at(float x, float y) {
    x -= g_layout.width() / 2;
    for (const auto &key : kPanel)
        if (hypotf(std::max(fabsf(x - key.x) - key.half, 0.0f), y - key.y) < kKeyRadius * 1.2f) return key.action;
    return kNothing;
}

float faded(float alpha, const Button &button) { return std::min(alpha * button.alpha, 1.0f); }

}  // namespace

const TouchControls::Finger *TouchControls::holder(Role role) const {
    for (const Finger &finger : fingers_)
        if (finger.role == role) return &finger;
    return nullptr;
}

bool TouchControls::aim(const Finger &finger, float *out) const {
    float dx = finger.x - finger.from_x, dy = finger.y - finger.from_y, length = hypotf(dx, dy);
    if (finger.role != kAim || length < kDrag) return false;
    out[0] = dx / length, out[1] = dy / length;
    return true;
}

const char *TouchControls::name(int control) { return kNames[control]; }
TouchChange TouchControls::change(int control) { return g_changes[control]; }

void TouchControls::set_change(int control, TouchChange change) {
    change.dx = std::clamp(change.dx, -4000, 4000), change.dy = std::clamp(change.dy, -720, 720);
    change.size = std::clamp(change.size, kSmallest, kLargest);
    change.alpha = std::clamp(change.alpha, kFaintest, kStrongest);
    change.shown |= !can_hide(control);
    g_changes[control] = change;
    g_layout = Layout(g_layout.width());
}

void TouchControls::edit(bool spanish) {
    cancel();
    editing_ = true, spanish_ = spanish, selected_ = -1;
    before_.assign(std::begin(g_changes), std::end(g_changes));
}

void TouchControls::edit_down(int id, float x, float y) {
    if (holder(kEdit)) return;  // one at a time
    if (Action action = action_at(x, y)) return edit_action(action);
    float middle = g_layout.width() / 2;
    if (fabsf(x - middle) < kPanelX && y > kPanelTop && y < kPanelBottom) return;
    selected_ = -1;
    float closest = kReach;
    for (int i = 0; i < kControls; i++) {
        const Button &control = g_layout.control(i);
        float distance = hypotf(x - control.x, y - control.y) / control.radius;
        // The stick is large: what is over it goes first.
        if (distance < closest && (i != kStickIndex || selected_ < 0)) closest = distance, selected_ = i;
    }
    if (selected_ < 0) return;
    grabbed_ = {g_layout.control(selected_).x, g_layout.control(selected_).y};
    fingers_.push_back({id, kEdit, x, y, x, y, 0, 0, false});
}

void TouchControls::edit_action(int action) {
    if (action == kDone) return finish();
    if (action == kUndo) {
        for (int i = 0; i < kControls; i++) set_change(i, before_[i]);
        return finish();
    }
    for (int i = 0; i < kControls; i++) {
        if (selected_ >= 0 && i != selected_) continue;
        TouchChange change = g_changes[i];
        if (action == kSmaller) change.size -= kSizeStep;
        if (action == kLarger) change.size += kSizeStep;
        if (action == kFainter) change.alpha -= kAlphaStep;
        if (action == kStronger) change.alpha += kAlphaStep;
        if (action == kHide && selected_ >= 0) change.shown = !change.shown;
        if (action == kReset) change = {};
        set_change(i, change);
    }
}

void TouchControls::draw_editor(std::vector<recomp_shape> &out) const {
    float middle = g_layout.width() / 2;
    circle(out, middle, 360, 3000, 0, -.8f);
    for (int i = 0; i < kControls; i++) {
        const Button &control = g_layout.control(i);
        bool chosen = i == selected_;
        // One that is hidden, or almost, still has to be found here.
        float alpha = control.shown ? std::max(faded(.5f, control), .2f) : .2f;
        if (chosen) circle(out, control.x, control.y, control.radius, 0, .15f);
        circle(out, control.x, control.y, control.radius, chosen ? 5 : 3, chosen ? 1 : alpha);
        if (i == kStickIndex) circle(out, control.x, control.y, control.radius * .42f, 0, alpha * .8f);
        else label(out, control, alpha);
        if (control.shown) continue;
        float across = control.radius * .7f;
        out.push_back({control.x - across, control.y + across, control.x + across, control.y - across, 2, 0, .8f});
    }

    out.push_back({middle - 185, 355, middle + 185, 355, 150, 0, -.85f});
    const TouchChange &change = g_changes[std::max(selected_, 0)];
    bool same_size = true, same_alpha = true;
    if (selected_ < 0)
        for (const TouchChange &other : g_changes)
            same_size &= other.size == change.size, same_alpha &= other.alpha == change.alpha;
    std::string title = selected_ < 0 ? spanish_ ? "ARRASTRA LOS BOTONES PARA MOVERLOS" : "DRAG THE BUTTONS TO MOVE THEM"
                        : selected_ == kStickIndex ? spanish_ ? "PALANCA" : "STICK"
                        : std::string(spanish_ ? "BOTON " : "BUTTON ") + g_layout.control(selected_).label;
    const char *hint = selected_ < 0 ? spanish_ ? "TOCA UNO PARA CAMBIAR SOLO ESE" : "TAP ONE TO CHANGE ONLY THAT ONE"
                                     : spanish_ ? "TOCA AFUERA PARA CAMBIAR TODOS" : "TAP OUTSIDE TO CHANGE THEM ALL";
    text(out, title.c_str(), middle, 236, 9, .95f, 1.3f);
    text(out, hint, middle, 268, 7.5f, .6f, 1.3f);
    text(out, spanish_ ? "TAMA~O" : "SIZE", middle - 170, 318, 10, .9f, 1.3f);
    text(out, spanish_ ? "OPACIDAD" : "OPACITY", middle - 170, 378, 10, .9f, 1.3f);
    text(out, same_size ? (std::to_string(change.size) + "%").c_str() : "---", middle + 110, 318, 10, .9f, 1.3f);
    text(out, same_alpha ? (std::to_string(change.alpha) + "%").c_str() : "---", middle + 110, 378, 10, .9f, 1.3f);
    for (const auto &key : kPanel) {
        float x = middle + key.x;
        const char *name = key.action == kSmaller || key.action == kFainter ? "-"
                           : key.action == kLarger || key.action == kStronger ? "+"
                           : key.action == kHide  ? selected_ >= 0 && !change.shown ? spanish_ ? "MOSTRAR" : "SHOW"
                                                                                    : spanish_ ? "OCULTAR" : "HIDE"
                           : key.action == kReset ? spanish_ ? "ORIGINAL" : "RESET"
                           : key.action == kUndo  ? spanish_ ? "CANCELAR" : "CANCEL"
                                                  : spanish_ ? "LISTO" : "DONE";
        bool works = key.action != kHide || (selected_ >= 0 && can_hide(selected_));
        out.push_back({x - key.half, key.y, x + key.half, key.y, kKeyRadius, 2, works ? .7f : .2f});
        text(out, name, x, key.y, key.half ? 7.5f : 11, works ? .95f : .25f, 1.3f);
    }
}

void TouchControls::down(int id, float x, float y, int64_t now) {
    up(id, now);
    if (editing_) return edit_down(id, x, y);
    Finger finger = {id, kButtons, x, y, x, y, 0, now, false};
    if (!playing()) {
        if (holder(kPointer)) return;  // only one finger points; the others are ignored
        finger.role = kPointer, pointing_ = true, point_ = {x, y};
    } else if (const Button *button = g_layout.button_at(x, y)) {
        if (button->bit & kAimed) finger.role = kAim, finger.button = button->bit;
    } else if (g_layout.near_stick(x, y) && !holder(kStick)) {
        finger.role = kStick;
    }
    fingers_.push_back(finger);
}

void TouchControls::move(int id, float x, float y) {
    for (Finger &finger : fingers_)
        if (finger.id == id) {
            finger.x = x, finger.y = y;
            if (finger.role == kPointer) point_ = {x, y};
            if (finger.role == kEdit && (finger.pressed |= hypotf(x - finger.from_x, y - finger.from_y) > 10)) {
                float to_x = grabbed_.x + x - finger.from_x, to_y = grabbed_.y + y - finger.from_y;
                // Not under the panel: out by the closest side.
                float middle = g_layout.width() / 2, side = kPanelX + 30 - fabsf(to_x - middle);
                float above = to_y - (kPanelTop - 30), below = kPanelBottom + 30 - to_y;
                if (side > 0 && above > 0 && below > 0) {
                    if (side <= above && side <= below) to_x += to_x < middle ? -side : side;
                    else to_y = above < below ? kPanelTop - 30 : kPanelBottom + 30;
                }
                TouchChange change = g_changes[selected_];
                const Button &now = g_layout.control(selected_);
                to_x = std::clamp(to_x, now.radius, g_layout.width() - now.radius);
                to_y = std::clamp(to_y, now.radius, 720 - now.radius);
                Button original = Layout::original(g_layout.width(), selected_);
                change.dx = lroundf(to_x - original.x), change.dy = lroundf(to_y - original.y);
                set_change(selected_, change);
            }
            float to[2];
            if (aim(finger, to)) finger.pressed = true;
        }
}

void TouchControls::up(int id, int64_t now) {
    for (const Finger &finger : fingers_) {
        if (finger.id != id) continue;
        if (finger.role == kPointer) taps_ |= RECOMP_PAD_A;
        if (finger.role == kAim && !finger.pressed) taps_ |= finger.button;
        if (aim(finger, aim_)) aim_until_ = now + kAfter;
    }
    std::erase_if(fingers_, [id](const Finger &finger) { return finger.id == id; });
}

bool TouchControls::tick(int64_t now) {
    bool changed = aim_until_ && now >= aim_until_;
    if (changed) aim_until_ = 0;
    for (Finger &finger : fingers_)
        if (finger.role == kAim && !finger.pressed && now - finger.since >= kWait)
            finger.pressed = changed = true;
    return changed;
}

void TouchControls::set_width(float width) { g_layout = Layout(width); }

void TouchControls::cancel() { fingers_.clear(), pointing_ = false, aim_until_ = 0; }

void TouchControls::set_screen(int screen) {
    // From one menu to another the finger still points; the rest would act on something else.
    if (screen == RECOMP_SCREEN_PLAYING) finish();
    if (playing()) cancel();
    screen_ = screen;
}

uint64_t TouchControls::take_taps() {
    uint64_t taps = taps_;
    taps_ = 0;
    return taps;
}

recomp_pad TouchControls::pad() const {
    recomp_pad pad = {};
    for (const Finger &finger : fingers_) {
        if (finger.role == kStick)
            deflection(finger.x - finger.from_x, finger.y - finger.from_y, g_layout.left.radius, pad.left);
        if (finger.role == kButtons)
            // Also when the finger slides from one to another.
            if (const Button *button = g_layout.button_at(finger.x, finger.y))
                if (!(button->bit & kAimed)) pad.buttons |= button->bit;
    }
    for (const Finger &finger : fingers_)
        if (finger.role == kAim && finger.pressed) pad.buttons |= finger.button, aim(finger, pad.right);
    // The hit of a finger just lifted has not come out yet: it goes before those still down.
    if (aim_until_) std::copy(aim_, aim_ + 2, pad.right);
    pad.left[1] = -pad.left[1], pad.right[1] = -pad.right[1];  // on a controller up is positive
    return pad;
}

std::vector<recomp_shape> TouchControls::shapes() const {
    std::vector<recomp_shape> out;
    if (counter_) text(out, ("FPS " + std::to_string(frames_)).c_str(), 65, 22, 9, .8f);
    if (editing_) draw_editor(out);
    if (!playing() || hidden_) return out;
    recomp_pad now = pad();
    for (const Button &button : g_layout.buttons) {
        if (!button.shown) continue;
        bool pressed = now.buttons & button.bit;
        if (pressed) circle(out, button.x, button.y, button.radius, 0, faded(.3f, button));
        circle(out, button.x, button.y, button.radius, 3, faded(pressed ? .8f : .35f, button));
        label(out, button, faded(pressed ? .95f : .5f, button));
    }
    // The direction of a drag, out of its button, where the finger does not cover it.
    for (const Finger &finger : fingers_) {
        float to[2];
        if (!aim(finger, to)) continue;
        for (const Button &button : g_layout.buttons)
            if (button.bit == finger.button)
                circle(out, button.x + to[0] * button.radius * 1.35f, button.y + to[1] * button.radius * 1.35f, 11, 0, .8f);
    }
    const Finger *finger = holder(kStick);
    const Button &rest = g_layout.left;
    float x = finger ? finger->from_x : rest.x, y = finger ? finger->from_y : rest.y, moved[2] = {};
    if (finger) deflection(finger->x - x, finger->y - y, rest.radius, moved);
    circle(out, x, y, rest.radius, 3, faded(finger ? .5f : .3f, rest));
    circle(out, x + moved[0] * rest.radius, y + moved[1] * rest.radius, rest.radius * .42f, 0, faded(finger ? .5f : .25f, rest));
    return out;
}
