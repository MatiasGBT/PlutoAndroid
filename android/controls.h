// Joins the touch controls with the runtime, and keeps the settings of the player.
//
// The app and the loader use it. Positions are in the pixels of the image of the game (recomp_screen_width). Any thread.
#pragma once
#include "runtime.h"

// `folder` keeps the settings from one run to the next. `save_log` is called when the player asks for it in
// the settings, on a thread of the game; without it the settings do not offer it.
void controls_start(const char *folder, void (*save_log)() = nullptr);

void controls_down(int finger, float x, float y);
void controls_move(int finger, float x, float y);
void controls_up(int finger);
void controls_cancel();
// The app comes back to the screen: the game opens its own pause menu, if it was being played.
void controls_resumed();
// A controller: whether there is one, and its state. The touch controls hide when it connects or is
// used, and come back when the screen is touched. Without it, the game being played is paused.
// The texts of the game show the buttons of what is being used (RECOMP_GLYPHS_*).
void controls_pad_connected(bool connected, int glyphs);
void controls_pad(const recomp_pad &pad, int glyphs);
// The back gesture of Android: B in the menus, and nothing while playing.
void controls_back();
