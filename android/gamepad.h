// Controllers: turns the keys and axes Android gives for one into the buttons of the game.
//
// Android already evens out the models it knows (Xbox, DualShock, DualSense) with its key layouts,
// and its names go by position: BUTTON_A is the lower one, whatever is printed on it. So do ours,
// where the lower one is B. It calls nothing of Android, so that the tests can use it.
#pragma once
#include "runtime.h"

class Gamepad {
public:
    struct Axes {
        float left[2], right[2];         // from -1 to 1, down is positive
        float left_trigger, right_trigger;  // from 0 to 1
        float hat[2];                    // the d-pad of most models
    };

    explicit Gamepad(int vendor = 0, int product = 0, const char *name = "");
    int glyphs() const { return glyphs_; }  // RECOMP_GLYPHS_*: what is printed on its buttons

    // AKEYCODE_*, and the code of Linux; 0 if the game has no use for it.
    uint64_t button(int keycode, int scancode = 0) const;
    void key(uint64_t button, bool down) { keys_ = down ? keys_ | button : keys_ & ~button; }
    void move(const Axes &axes) { axes_ = axes; }
    void release() { keys_ = 0, axes_ = {}; }
    recomp_pad pad() const;

private:
    int glyphs_;
    bool joy_con_;
    uint64_t keys_ = 0;
    Axes axes_ = {};
};

// Adds what one controller does to another: the two Joy-Con are two for Android.
void join(recomp_pad &to, const recomp_pad &from);
