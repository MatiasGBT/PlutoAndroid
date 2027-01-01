// Touch controls: turns fingers into the state of the controller, and into what is drawn.
//
// It knows nothing about Android. Positions are in a space 720 high, whatever the window is.
#pragma once
#include <vector>

#include "runtime.h"

// What the player changed of one control. The place is a distance from its original one, so it is also
// good on a screen of another width.
struct TouchChange {
    int dx = 0, dy = 0, size = 100, alpha = 100;  // the last two in %
    bool shown = true;
    bool operator==(const TouchChange &) const = default;
};

class TouchControls {
public:
    // The attack buttons aim: dragging one moves the right stick, which only aims (tools/recomp/aim.py).
    // They are held while the finger is down, and wait a little for the drag, so that the first hit
    // goes that way too. The game shows where the cast goes while it is held, and fires it on
    // release (tools/assets/wide.py). `now`, in milliseconds, is only for that; tick has to be
    // called often.
    void down(int finger, float x, float y, int64_t now = 0);
    bool tick(int64_t now);  // returns whether the state of the controller changed
    void move(int finger, float x, float y);
    void up(int finger, int64_t now = 0);
    void cancel();  // Android took all the fingers away

    static void set_width(float width);  // of that space; 1280 at first

    // The controls: the buttons, and the stick last. Out of range values are brought back.
    static constexpr int kControls = 11;
    static const char *name(int control);  // for the settings
    static TouchChange change(int control);
    static void set_change(int control, TouchChange change);

    // The player moves and changes the controls. Until it is finished, fingers do nothing else.
    void edit(bool spanish);
    bool editing() const { return editing_; }
    void finish() { cancel(), editing_ = false; }

    // While playing there are buttons. In a menu they are hidden, and a finger points and clicks.
    void set_screen(int screen);
    bool playing() const { return screen_ == RECOMP_SCREEN_PLAYING; }

    struct Point {
        float x, y;
    };
    const Point *pointer() const { return pointing_ ? &point_ : nullptr; }

    // Buttons to press and release, once: what a finger lifted in a menu, or before its button was down, did.
    uint64_t take_taps();

    // Nothing but the counter is drawn while a controller is in use.
    void set_hidden(bool hidden) { hidden_ = hidden; }

    // Counter of frames per second, in the top left corner.
    bool counter() const { return counter_; }
    void set_counter(bool shown) { counter_ = shown; }
    void set_frames(int per_second) { frames_ = per_second; }

    recomp_pad pad() const;
    std::vector<recomp_shape> shapes() const;

private:
    enum Role { kButtons, kStick, kAim, kPointer, kEdit };
    struct Finger {
        int id;
        Role role;
        float x, y;
        float from_x, from_y;  // where a stick or a drag starts
        uint64_t button;       // that aims
        int64_t since;
        bool pressed;
    };
    bool aim(const Finger &finger, float *out) const;
    const Finger *holder(Role role) const;
    void edit_down(int finger, float x, float y);
    void edit_action(int action);
    void draw_editor(std::vector<recomp_shape> &out) const;
    bool editing_ = false, spanish_ = false;
    int selected_ = -1;     // control being changed; -1 for all
    Point grabbed_ = {};    // where it was when the finger went down
    std::vector<TouchChange> before_;  // to cancel
    std::vector<Finger> fingers_;
    int screen_ = RECOMP_SCREEN_STARTING;
    bool pointing_ = false;
    Point point_ = {};
    uint64_t taps_ = 0;
    float aim_[2] = {};  // of the last finger that aimed, for a moment after it is lifted
    int64_t aim_until_ = 0;
    bool counter_ = false, hidden_ = false;
    int frames_ = 0;
};
