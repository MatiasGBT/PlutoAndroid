// Touch controls of the app, without Android: fingers go in, the state of the controller comes out.
#include <android/keycodes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../android/fit.h"
#include "../../android/gamepad.h"
#include "../../android/language.h"
#include "../../android/touch.h"

static int failed;
static void check(bool good, const char *what) {
    if (good) return;
    failed++;
    printf("FAILED touch: %s\n", what);
}

int main() {
    check(!strcmp(switch_language("es", "AR"), "es-419") && !strcmp(switch_language("es", "ES"), "es"), "both kinds of Spanish");
    check(!strcmp(switch_language("pt", "PT"), "pt-BR") && !strcmp(switch_language("ja", ""), "ja"), "the other languages");
    check(!strcmp(switch_language("nl", "NL"), "en-US"), "English for those that the game does not have");
    TouchControls touch;
    // Menus: no buttons, and a finger is a pointer.
    check(touch.shapes().empty(), "at the start nothing is drawn");
    touch.set_screen(RECOMP_SCREEN_MENU);
    check(touch.shapes().empty(), "nor in a menu");
    touch.down(0, 1175, 500);
    check(!touch.pad().buttons && touch.pointer() && touch.pointer()->x == 1175, "a finger points");
    check(!touch.take_taps(), "it does not click until it is lifted");
    touch.down(1, 300, 300);
    touch.move(0, 1000, 400);
    check(touch.pointer()->x == 1000 && touch.pointer()->y == 400, "the pointer follows the first finger");
    touch.up(1);
    check(!touch.take_taps(), "a second finger does nothing");
    touch.up(0);
    check(touch.take_taps() == RECOMP_PAD_A && !touch.take_taps(), "lifting it clicks, once");
    touch.set_counter(true), touch.set_frames(0);
    size_t zero = touch.shapes().size();
    touch.set_frames(88);
    check(zero && touch.shapes().size() > zero, "the counter shows the frames per second");
    touch.set_counter(false);
    check(touch.shapes().empty(), "and can be turned off");
    touch.down(0, 100, 40);
    touch.set_screen(RECOMP_SCREEN_PLAYING);
    touch.up(0);
    check(!touch.take_taps() && !touch.pointer(), "a finger does not click after its menu closes");

    size_t idle = touch.shapes().size();
    check(idle && !touch.pad().buttons, "at rest nothing is pressed, and it is drawn");
    touch.down(0, 1090, 585);
    check(touch.pad().buttons == RECOMP_PAD_B, "B is below, and does not wait");
    check(touch.shapes().size() > idle, "a pressed button is highlighted");
    touch.move(0, 1065, 285);
    check(touch.pad().buttons == RECOMP_PAD_R, "a finger slides from B to R");
    touch.move(0, 1090, 415);
    check(!touch.pad().buttons, "but not to a button that aims");
    touch.move(0, 1090, 585);

    // Buttons that aim.
    touch.down(1, 1005, 500, 1000);
    check(!touch.tick(1059) && touch.pad().buttons == RECOMP_PAD_B, "Y waits for the finger to move");
    check(touch.tick(1060) && touch.pad().buttons == (RECOMP_PAD_B | RECOMP_PAD_Y), "but not for long");
    check(!touch.pad().right[0] && !touch.pad().right[1], "without moving, it does not aim");
    check(!touch.tick(9000) && touch.pad().buttons == (RECOMP_PAD_B | RECOMP_PAD_Y), "and it stays pressed");
    touch.up(0);
    check(touch.pad().buttons == RECOMP_PAD_Y, "lifting one keeps the other");
    touch.up(1, 1100);
    check(!touch.pad().buttons && !touch.take_taps(), "it is released with the finger");
    touch.down(1, 1175, 500, 2000), touch.up(1, 2030);
    check(touch.take_taps() == RECOMP_PAD_A && !touch.pad().buttons, "a short touch still presses");
    touch.down(1, 1090, 415, 3000), touch.move(1, 1090, 400);
    check(!touch.pad().buttons, "a small movement is not a drag");
    size_t before = touch.shapes().size();
    touch.move(1, 1090 + 30, 415 - 40);
    recomp_pad pad = touch.pad();
    check(pad.buttons == RECOMP_PAD_X && fabsf(pad.right[0] - .6f) < .001f && fabsf(pad.right[1] - .8f) < .001f,
          "a drag presses at once and aims");
    check(!pad.left[0] && !pad.left[1], "without walking");
    check(touch.shapes().size() > before, "and the direction is drawn");
    touch.down(2, 100, 600), touch.move(2, 0, 600);
    check(touch.pad().left[0] == -1 && touch.pad().right[0] > .5f, "it can walk one way and aim another");
    touch.move(1, 1090, 500);
    check(touch.pad().buttons == RECOMP_PAD_X && touch.pad().right[1] == -1, "it can turn, over other buttons too");
    touch.up(1, 3500);
    check(!touch.pad().buttons && touch.pad().right[1] == -1 && !touch.tick(3749), "the direction lasts a moment");
    check(touch.tick(3750) && !touch.pad().right[1] && touch.pad().left[0] == -1, "and it kept walking");
    touch.up(2);

    // The cast.
    touch.down(1, 1175, 500, 4000);
    check(touch.tick(4060) && touch.pad().buttons == RECOMP_PAD_A, "A is held too: the game shows where it goes");
    touch.move(1, 1175, 440);
    check(touch.pad().buttons == RECOMP_PAD_A && touch.pad().right[1] == 1, "and it follows the drag");
    touch.down(2, 1005, 500, 4500), touch.move(2, 1100, 500);
    check(touch.pad().buttons == (RECOMP_PAD_A | RECOMP_PAD_Y) && touch.pad().right[0] == 1, "attacking meanwhile");
    touch.up(1, 5000);
    check(!touch.take_taps() && touch.pad().buttons == RECOMP_PAD_Y && touch.pad().right[1] == 1,
          "it is released with the finger, and the direction lasts");
    check(touch.tick(5250) && touch.pad().right[0] == 1, "and the attack goes on");
    touch.up(2, 5300), touch.tick(6000);

    touch.down(1, 1005, 500), touch.tick(100);
    touch.down(2, 100, 600);
    check(touch.pad().left[0] == 0 && touch.pad().left[1] == 0, "the stick is centred where it starts");
    touch.move(2, 100, 600 - 47.5f);
    check(fabsf(touch.pad().left[1] - .5f) < .001f, "up is positive");
    touch.move(2, 1175, 600);
    pad = touch.pad();
    check(fabsf(pad.left[0] - 1) < .001f && pad.buttons == RECOMP_PAD_Y,
          "a stick stops at 1 and does not press the buttons it passes over");
    touch.down(4, 640, 300), touch.down(5, 880, 610);
    pad = touch.pad();
    check(pad.buttons == RECOMP_PAD_Y && !pad.right[0], "outside of the controls there is nothing");
    touch.set_screen(RECOMP_SCREEN_MENU);
    check(!touch.pad().left[0] && !touch.pad().buttons, "opening a menu releases the controls");
    touch.set_screen(RECOMP_SCREEN_PLAYING);
    touch.down(5, 1175, 500), touch.move(5, 1100, 500);
    touch.cancel();
    pad = touch.pad();
    check(!pad.buttons && !pad.left[0], "cancel releases everything");

    // A wide screen: each side next to its edge.
    TouchControls::set_width(1600);
    touch.down(0, 1325, 500), touch.tick(100), touch.down(1, 640 + 160 + 80, 46);
    check(touch.pad().buttons == (RECOMP_PAD_Y | RECOMP_PAD_PLUS), "the right side and the middle move");
    touch.cancel();
    touch.down(0, 175, 300);
    check(touch.pad().buttons == RECOMP_PAD_ZL, "the left side leaves the edge free");
    touch.cancel();
    touch.down(0, 1175, 500);
    check(!touch.pad().buttons, "nothing is left where the buttons were");
    touch.set_hidden(true);
    check(touch.shapes().empty(), "a controller hides them");

    // The editor, on that screen: the panel is in the middle, 800.
    touch.set_hidden(false), touch.set_screen(RECOMP_SCREEN_MENU);
    touch.cancel(), touch.take_taps();
    auto tap = [&](float x, float y) { touch.down(0, x, y), touch.up(0); };
    touch.edit(true);
    check(touch.editing() && touch.shapes().size() > 50, "the editor is drawn over the menu");
    touch.down(0, 1495, 500), touch.move(0, 1500, 505);
    check(TouchControls::change(0) == TouchChange(), "a small movement does not move a button");
    touch.move(0, 1395, 550), touch.up(0);
    check(TouchControls::change(0).dx == -100 && TouchControls::change(0).dy == 50, "a drag moves A");
    check(!touch.take_taps() && !touch.pointer() && !touch.pad().buttons, "the game does not see it");
    tap(1000, 318), tap(1000, 318), tap(820, 378), tap(575, 452);
    check(TouchControls::change(0).size == 120 && TouchControls::change(0).alpha == 75 && !TouchControls::change(0).shown,
          "the panel changes it");
    check(TouchControls::change(1) == TouchChange(), "and only it");
    tap(880, 46), tap(575, 452), tap(260, 500), tap(575, 452);
    check(TouchControls::change(9).shown && TouchControls::change(10).shown, "the menu and the stick cannot be hidden");
    touch.down(0, 1410, 415), touch.move(0, 810, 230), touch.up(0);
    check(TouchControls::change(2).dy == 185 - 415, "nothing stays under the panel");
    touch.down(0, 1325, 500), touch.move(0, 9000, 9000), touch.up(0);
    check(TouchControls::change(3).dx == 1552 - 1325 && TouchControls::change(3).dy == 672 - 500, "nor out of the screen");
    tap(500, 100), tap(820, 318);
    check(TouchControls::change(0).size == 110 && TouchControls::change(10).size == 90, "without one chosen, all change");
    tap(1025, 452);
    check(!touch.editing() && !touch.take_taps(), "done closes it, without a click");
    touch.set_screen(RECOMP_SCREEN_PLAYING);
    touch.down(0, 1395, 550), touch.tick(9e9);
    check(!(touch.pad().buttons & RECOMP_PAD_A), "a hidden button does nothing");
    touch.cancel(), touch.down(0, 810, 185), touch.tick(9e9);
    check(touch.pad().buttons == RECOMP_PAD_X, "a moved one works in its new place");
    touch.cancel(), touch.set_screen(RECOMP_SCREEN_MENU);
    touch.edit(false), tap(725, 452);
    check(TouchControls::change(0) == TouchChange() && TouchControls::change(2) == TouchChange(), "all can go back");
    tap(875, 452);
    check(!touch.editing() && !TouchControls::change(0).shown, "and that can be cancelled");
    TouchControls::set_change(0, {99999, -99999, 9999, -5, true});
    check(TouchControls::change(0).size == 200 && TouchControls::change(0).alpha == 25, "wrong settings are brought back");
    for (int i = 0; i < TouchControls::kControls; i++) TouchControls::set_change(i, {});
    TouchControls::set_change(10, {900, 0, 100, 100, true}), touch.set_screen(RECOMP_SCREEN_PLAYING);
    touch.down(0, 1160, 600), touch.move(0, 1000, 600);
    check(touch.pad().left[0] == -1, "the stick can go to the other side");
    touch.cancel(), TouchControls::set_change(10, {});

    // Controllers.
    Gamepad gamepad;
    auto key = [&](int code, bool down) { gamepad.key(gamepad.button(code), down); };
    key(AKEYCODE_BUTTON_A, true), key(AKEYCODE_BUTTON_X, true);
    check(gamepad.pad().buttons == (RECOMP_PAD_B | RECOMP_PAD_Y), "buttons go by position");
    key(AKEYCODE_BUTTON_A, false);
    check(gamepad.pad().buttons == RECOMP_PAD_Y, "and are released one by one");
    key(AKEYCODE_BUTTON_X, false), key(AKEYCODE_VOLUME_UP, true);
    check(!gamepad.pad().buttons, "the rest of the keys do nothing");
    gamepad.move({{.1f, -.1f}, {0, -1}, .2f, 1, {-1, 1}});
    pad = gamepad.pad();
    check(!pad.left[0] && !pad.left[1] && pad.right[1] == 1, "a stick at rest is still, and up is positive");
    check(pad.buttons == (RECOMP_PAD_ZR | RECOMP_PAD_LEFT | RECOMP_PAD_DOWN), "triggers and d-pad as axes");
    key(AKEYCODE_BUTTON_R2, true), gamepad.move({});
    check(gamepad.pad().buttons == RECOMP_PAD_ZR, "or as keys");
    check(gamepad.glyphs() == RECOMP_GLYPHS_XBOX && Gamepad(0x54C, 0xCE6).glyphs() == RECOMP_GLYPHS_PLAYSTATION &&
          Gamepad(0x57E, 0x2009).glyphs() == RECOMP_GLYPHS_SWITCH, "each one has its own drawings");
    check(Gamepad(0x57E, 0x2009, "GameSir-X2").glyphs() == RECOMP_GLYPHS_XBOX, "also one that passes for another");
    Gamepad left(0x57E, 0x2006), right(0x57E, 0x2007);
    check(right.button(AKEYCODE_BUTTON_X, 0x133) == RECOMP_PAD_X && left.button(0, 0x222) == RECOMP_PAD_LEFT,
          "the buttons of a Joy-Con");
    left.move({{-1, 0}, {}, 0, 0, {}}), right.move({{}, {1, 0}, 0, 0, {}}), right.key(RECOMP_PAD_A, true);
    pad = left.pad(), join(pad, right.pad());
    check(pad.left[0] == -1 && pad.right[0] == 1 && pad.buttons == RECOMP_PAD_A, "two Joy-Con are one controller");

    // The image in windows of other shapes.
    Fit same = fit(2400, 1080, 1600, 720);
    check(same.width == 1600 && same.height == 720 && !same.bar_x && !same.bar_y, "the same shape has no bars");
    Fit galaxy = fit(2340, 1080, 1600, 720);  // 19.5:9
    check(galaxy.width == 1600 && galaxy.bar_y == 9 && !galaxy.bar_x, "a less wide window has them above and below");
    check(fabsf(galaxy.y(540, 1080) - 360) < .01f && fabsf(galaxy.x(2340, 2340) - 1600) < .01f, "touches follow the image");
    Fit wide = fit(2520, 1080, 1600, 720);  // 21:9
    check(wide.height == 720 && wide.bar_x == 40 && !wide.bar_y, "a wider one, at the sides");
    check(!fit(2410, 1080, 1600, 720).bar_x, "a few pixels do not matter");
    if (!failed) printf("PASSED touch\n");
    return failed != 0;
}
