#include "controls.h"

#include <algorithm>
#include <math.h>
#include <mutex>
#include <stdio.h>
#include <string.h>
#include <string>
#include <time.h>

#include "gamepad.h"
#include "touch.h"

namespace {

std::mutex g_mutex;
TouchControls g_touch;
std::string g_folder;
recomp_pad g_pad;     // of the controller
bool g_pad_in_use;    // instead of the screen
int g_pad_glyphs;
bool g_pad_waits;     // until everything on it is released: it closed the editor of the touch controls

// A menu that nobody touches is drawn at this rate at most, to save battery. Not the dialogues nor
// the choices of a match: the runtime cannot tell them from the scenes that are only watched.
constexpr int kIdleRate = 30;
constexpr int64_t kIdleAfter = 3000;  // milliseconds
int64_t g_touched;
int g_rate, g_screen = RECOMP_SCREEN_STARTING;

// What the display settings of the game offer.
constexpr int kFrameRates[] = {30, 60, 90, 120}, kHeights[] = {1080, 900, 720, 540};
struct {
    int frame_rate = 60, height = 1080, counter = 0;
    int hud[7] = {100, 100, 100, 100, 100, 100, 100};  // in the order of kHud
} g_settings;

// What can be enlarged of what is shown while playing, in the order of tools/assets/hud.lua. The
// largest size is the one that still fits on the screen.
constexpr int kHudStep = 25;
constexpr struct {
    const char *name, *spanish, *english;
    int largest;
} kHud[] = {
    {"hud_health", "Barra de vida", "Health bar", 200}, {"hud_call", "Barra divina", "God Gauge", 200},
    {"hud_cast", "Arrojadizos y munición", "Casts and ammo", 200}, {"hud_money", "Oro y recursos", "Coins and resources", 200},
    {"hud_abilities", "Bendiciones", "Boons", 150}, {"hud_goals", "Objetivos", "Objectives", 150},
    {"hud_boss", "Vida de los jefes", "Boss health", 150},
};
constexpr int kHudParts = std::size(kHud);
static_assert(kHudParts == std::size(g_settings.hud));
void (*g_save_log)();
bool g_hud_page;  // the display settings show those sizes instead of the rest

template <size_t N>
bool offered(const int (&values)[N], int value) { return std::find(values, values + N, value) != values + N; }

int64_t now_ms() {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000ll + now.tv_nsec / 1'000'000;
}

void save_settings() {
    std::string path = g_folder + "/settings.txt", part = path + ".part";
    FILE *file = fopen(part.c_str(), "w");
    bool good = file && fprintf(file, "frame_rate %d\ncounter %d\nheight %d\n", g_settings.frame_rate,
                                g_settings.counter, g_settings.height) > 0;
    for (int i = 0; good && i < kHudParts; i++) good = fprintf(file, "%s %d\n", kHud[i].name, g_settings.hud[i]) > 0;
    for (int i = 0; good && i < TouchControls::kControls; i++) {
        TouchChange change = TouchControls::change(i);
        const char *name = TouchControls::name(i);
        if (change != TouchChange())
            good = fprintf(file, "touch_%s_x %d\ntouch_%s_y %d\ntouch_%s_size %d\ntouch_%s_alpha %d\ntouch_%s_shown %d\n",
                           name, change.dx, name, change.dy, name, change.size, name, change.alpha, name, change.shown) > 0;
    }
    if (file) good &= !fclose(file);
    if (!good || rename(part.c_str(), path.c_str())) recomp_log("controls: the settings could not be saved");
}

// touch_CONTROL_WHAT
void load_touch(const std::string &name, int value) {
    for (int i = 0; i < TouchControls::kControls; i++) {
        std::string prefix = std::string("touch_") + TouchControls::name(i) + "_";
        if (name.compare(0, prefix.size(), prefix)) continue;
        std::string what = name.substr(prefix.size());
        TouchChange change = TouchControls::change(i);
        if (what == "x") change.dx = value;
        if (what == "y") change.dy = value;
        if (what == "size") change.size = value;
        if (what == "alpha") change.alpha = value;
        if (what == "shown") change.shown = value != 0;
        TouchControls::set_change(i, change);
    }
}

void load_settings() {
    FILE *file = fopen((g_folder + "/settings.txt").c_str(), "r");
    if (!file) return;
    char name[32];
    int value;
    while (fscanf(file, "%31s %d", name, &value) == 2) {
        if (!strcmp(name, "frame_rate") && offered(kFrameRates, value)) g_settings.frame_rate = value;
        if (!strcmp(name, "height") && offered(kHeights, value)) g_settings.height = value;
        if (!strcmp(name, "counter")) g_settings.counter = value != 0;
        load_touch(name, value);
        for (int i = 0; i < kHudParts; i++)
            if (!strcmp(name, kHud[i].name) && value >= 100 && value <= kHud[i].largest && value % kHudStep == 0)
                g_settings.hud[i] = value;
    }
    fclose(file);
}

// With g_mutex taken.
void update_rate(int64_t now) {
    bool idle = g_screen == RECOMP_SCREEN_MENU && now - g_touched >= kIdleAfter;
    int rate = idle ? std::min(kIdleRate, g_settings.frame_rate) : g_settings.frame_rate;
    if (rate != g_rate) recomp_set_frame_rate(g_rate = rate);
}

// Before anything a finger does.
void touched() { update_rate(g_touched = now_ms()); }

void set_hud() {
    int sizes = 0;
    for (int i = 0; i < kHudParts; i++) sizes |= (g_settings.hud[i] - 100) / kHudStep << 3 * i;
    recomp_set_hud(sizes);
}

// The rows of the menu, in the order of on_option. Both pages have the same number.
void show_settings() {
    std::vector<recomp_option> rows;
    auto add = [&](bool chosen, const char *format, auto... values) {
        recomp_option &row = rows.emplace_back();
        snprintf(row.text, sizeof row.text, format, values...), row.chosen = chosen;
    };
    bool spanish = !strncmp(recomp_game_language(), "es", 2), pending = g_settings.height != recomp_image_height();
    if (g_hud_page) {
        for (int i = 0; i < kHudParts; i++)
            add(false, "%s: %d %%", spanish ? kHud[i].spanish : kHud[i].english, g_settings.hud[i]);
        add(false, "%s", spanish ? "Agrandar todo" : "Enlarge everything");
        add(false, "%s", spanish ? "Tamaño normal" : "Normal size");
        for (int i = 0; i < (g_save_log ? 2 : 1); i++) add(false, "%s", " ");  // as many as the other page
        add(false, "%s", spanish ? "Volver" : "Back");
        return recomp_set_options(rows.data(), rows.size());
    }
    for (int height : kHeights)
        add(height == g_settings.height, "%d x %d%s", recomp_screen_width() * height / 720, height,
            height != g_settings.height || !pending ? "" : spanish ? " (al reiniciar)" : " (after a restart)");
    for (int rate : kFrameRates) add(rate == g_settings.frame_rate, "%d FPS", rate);
    add(g_settings.counter, "%s: %s", spanish ? "Contador de FPS" : "FPS counter",
        g_settings.counter ? (spanish ? "sí" : "on") : (spanish ? "no" : "off"));
    add(false, "%s", spanish ? "Tamaño de la interfaz..." : "Interface size...");
    add(false, "%s", spanish ? "Botones táctiles..." : "Touch buttons...");
    if (g_save_log) add(false, "%s", spanish ? "Guardar registro de errores..." : "Save error log...");
    recomp_set_options(rows.data(), rows.size());
}

bool active(const recomp_pad &pad) { return pad.buttons || pad.left[0] || pad.left[1] || pad.right[0] || pad.right[1]; }

void use_pad(bool used) {
    if (used == g_pad_in_use) return;
    g_pad_in_use = used, g_touch.set_hidden(used);
    if (used) g_touch.cancel();
}

// On the screen the button of the cast aims by itself. On a controller, while it is held, the stick
// that walks aims instead, and the character stays still. The right one aims too, as always.
recomp_pad standing_to_cast(recomp_pad pad) {
    float length = hypotf(pad.left[0], pad.left[1]);
    if (!(pad.buttons & RECOMP_PAD_A) || !length) return pad;
    // As far as it goes: main only takes it from half way on (tools/recomp/aim.py).
    if (!pad.right[0] && !pad.right[1]) pad.right[0] = pad.left[0] / length, pad.right[1] = pad.left[1] / length;
    pad.left[0] = pad.left[1] = 0;
    return pad;
}

// With g_mutex taken, after anything that changes the controls.
void update() {
    if (g_touch.pointer()) recomp_set_pointer(g_touch.pointer()->x, g_touch.pointer()->y);
    recomp_pad pad = g_touch.pad();
    if (!g_touch.editing() && !g_pad_waits) join(pad, g_touch.playing() ? standing_to_cast(g_pad) : g_pad);
    recomp_set_glyphs(g_pad_in_use ? g_pad_glyphs : RECOMP_GLYPHS_SWITCH);  // the ones on the screen have those letters
    // The runtime makes sure that the game sees a button even if it is released at once.
    if (uint64_t taps = g_touch.take_taps()) {
        recomp_pad tapped = pad;
        tapped.buttons |= taps;
        recomp_set_pad(&tapped);
    }
    recomp_set_pad(&pad);
    std::vector<recomp_shape> shapes = g_touch.shapes();
    recomp_set_overlay(shapes.data(), shapes.size());
}

void set_buttons(uint64_t buttons) {
    recomp_pad pad = {buttons, {}, {}};
    recomp_set_pad(&pad);
}

int larger(int part) {
    int size = g_settings.hud[part] + kHudStep;
    return size > kHud[part].largest ? 100 : size;
}

void on_hud_option(int option) {
    if (option < kHudParts) g_settings.hud[option] = larger(option);
    else if (option == kHudParts)
        for (int i = 0; i < kHudParts; i++) g_settings.hud[i] = std::max(g_settings.hud[i], larger(i));
    else if (option == kHudParts + 1)
        for (int &size : g_settings.hud) size = 100;
    else if (option == kHudParts + (g_save_log ? 4 : 3)) g_hud_page = false;
    set_hud();
}

void on_option(int option) {
    std::lock_guard lock(g_mutex);
    constexpr int heights = std::size(kHeights), rates = std::size(kFrameRates);
    if (option < 0) {  // it opens: from the first page, in the language of the game
        g_hud_page = false;
        return show_settings();
    }
    if (g_hud_page) on_hud_option(option);
    else if (option == heights + rates + 1) g_hud_page = true;
    else if (option == heights + rates + 2) g_touch.edit(!strncmp(recomp_game_language(), "es", 2));
    else if (option == heights + rates + 3) return g_save_log();
    else if (option < heights) g_settings.height = kHeights[option];  // from the next start on
    else if (option < heights + rates) g_settings.frame_rate = kFrameRates[option - heights];
    else g_touch.set_counter(g_settings.counter = !g_settings.counter);
    touched();
    save_settings();
    show_settings();
    update();
}

void on_frame() {
    std::lock_guard lock(g_mutex);
    int64_t now = now_ms();
    if (active(g_pad)) g_touched = now;  // a stick held still sends nothing
    update_rate(now);
    if (g_touch.tick(now)) update();
}

void on_screen(int screen) {
    std::lock_guard lock(g_mutex);
    recomp_log("controls: screen %d", screen);
    g_screen = screen, touched();
    g_touch.set_screen(screen);
    update();
}

void on_frames(int per_second) {
    std::lock_guard lock(g_mutex);
    g_touch.set_frames(per_second);
    if (g_touch.counter()) update();
}

}  // namespace

void controls_start(const char *folder, void (*save_log)()) {
    std::lock_guard lock(g_mutex);
    g_save_log = save_log;
    TouchControls::set_width(recomp_screen_width());
    g_folder = folder;
    load_settings();
    recomp_set_image_height(g_settings.height);
    touched();
    g_touch.set_counter(g_settings.counter);
    set_hud();
    show_settings();
    recomp_on_option(on_option);
    recomp_on_frame(on_frame);
    recomp_on_screen(on_screen);
    recomp_on_frames(on_frames);
    update();
}

void controls_down(int finger, float x, float y) {
    std::lock_guard lock(g_mutex);
    touched();
    // While playing, the first touch only brings the controls back: they could not be seen.
    bool hidden = g_pad_in_use && g_touch.playing();
    use_pad(false);
    bool editing = g_touch.editing();
    if (!hidden) g_touch.down(finger, x, y, now_ms());
    if (editing) save_settings();
    update();
}
void controls_move(int finger, float x, float y) {
    std::lock_guard lock(g_mutex);
    touched(), g_touch.move(finger, x, y), update();
}
void controls_up(int finger) {
    std::lock_guard lock(g_mutex);
    touched(), g_touch.up(finger, now_ms());
    if (g_touch.editing()) save_settings();
    update();
}
void controls_cancel() {
    std::lock_guard lock(g_mutex);
    g_touch.cancel(), g_pad = {}, update();
}
void controls_resumed() {
    std::lock_guard lock(g_mutex);
    touched();
    if (g_touch.playing()) set_buttons(RECOMP_PAD_PLUS);
    update();
}
void controls_pad_connected(bool connected, int glyphs) {
    std::lock_guard lock(g_mutex);
    touched();
    use_pad(connected), g_pad = {}, g_pad_glyphs = glyphs;
    if (!connected && g_touch.playing()) set_buttons(RECOMP_PAD_PLUS);
    update();
}
void controls_pad(const recomp_pad &pad, int glyphs) {
    std::lock_guard lock(g_mutex);
    if (active(pad)) touched();
    if (g_touch.editing()) {
        // It is for fingers, but it has to be possible to leave.
        if (pad.buttons & ~g_pad.buttons & (RECOMP_PAD_B | RECOMP_PAD_PLUS)) g_touch.finish(), g_pad_waits = true;
    } else if (active(pad)) {
        use_pad(true);
    }
    if (!active(pad)) g_pad_waits = false;
    g_pad = pad, g_pad_glyphs = glyphs;
    update();
}
void controls_back() {
    std::lock_guard lock(g_mutex);
    if (g_touch.playing()) return;
    touched();
    if (g_touch.editing()) return g_touch.finish(), update();
    set_buttons(RECOMP_PAD_B);
    update();
}
