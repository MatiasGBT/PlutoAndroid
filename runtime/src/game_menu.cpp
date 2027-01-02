// main keeps the mouse support of its other versions: with the option UseMouse on, a menu selects
// what is under the pointer, and the button that confirms activates it. On the console nothing
// moves that pointer, so the runtime writes it.
//
// This reads and writes variables of main by address. They were found in version 1.0.38233 and
// are only used if the binary is that one.
#include "game_menu.h"

#include <algorithm>
#include <atomic>
#include <math.h>
#include <mutex>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "runtime.h"

namespace {

// Offsets in main.
constexpr size_t kTextSize = 6444256, kDataOffset = 8814592;  // of the version they belong to
constexpr size_t kApp = 0xEEC140;              // pointer to the application
constexpr size_t kMouse = 0x23F54D0;           // pointer to the state of the mouse
constexpr size_t kUseMouse = 0xEEEC04;         // configuration options, one byte each
// The scripts turn it off while they show a screen, and in some scenes that are only watched.
// ZeroMouseTether looks like the obvious choice, but they also turn it on when the player is idle.
constexpr size_t kUseOcclusion = 0xEEED24;
// Which images it uses for the buttons, by RECOMP_GLYPHS_*. It looks at them for each button it
// writes, and with none on they are those of Steam.
constexpr size_t kGlyphs[] = {0xEEECEC, 0xEEECE4, 0xEEECE8};
constexpr size_t kEditorGridSize = 0xEEED3C;  // an integer nothing reads; tools/assets/hud.lua does
constexpr size_t kDataButton = 0xEEECB8;  // where they write their number (tools/recomp/wide.py)
constexpr int kImportPressed = 0x4801, kExportPressed = 0x4802;
constexpr size_t kLanguage = 0xEEF428;     // a string: 23 characters in place, and a byte that says so
constexpr size_t kWindowSize = 0x8CCD98;       // width and height, constants until nnMain copies them
// Vector with the resolutions its settings offer. It has a buffer of its own, which is not freed.
constexpr size_t kResolutions = 0x2BF9200, kOwnBuffer = 0x2BF9220;
constexpr size_t kResolutionScreen = 0x884818, kPauseScreen = 0x883C78;  // virtual tables
// Offsets in its objects.
constexpr size_t kAppScreens = 0x3A8;               // pointer to the screen manager
constexpr size_t kScreensBegin = 0x48, kScreensEnd = 0x50;  // its vector of pointers to screens
constexpr size_t kScreenFlagsMethod = 0x68;         // in the virtual table; 3: visible and in use
constexpr size_t kScreenIsMenu = 0x24;              // it keeps the input for itself
constexpr size_t kRowsBegin = 0x4D0, kRowsEnd = 0x4D8;      // of the resolutions: vector of buttons
constexpr size_t kToggles[] = {0x508, 0x510, 0x518};        // full screen, borders and vertical sync
constexpr size_t kHidden = 0xC, kPlaceX = 0x10, kPlaceY = 0x14, kEnabled = 0x26;  // of a button; its place, for a height of 1080
constexpr size_t kDisable = 0x78, kSetText = 0x138;         // its methods
constexpr size_t kSelected = 0x128;                         // of a screen: pointer to the button
constexpr size_t kSelect = 0x3F9080;                        // function of main: screen, button
constexpr size_t kDisplayButton = 0x4D0;                    // of the pause menu: pointer to the button
constexpr size_t kPartsBegin = 0x148, kPartsEnd = 0x150, kPartsLimit = 0x158;  // of a screen: vector of what it has
constexpr size_t kOwner = 0x60, kNames = 0x1B8, kDefinition = 0x230, kLoader = 0x378;  // of a screen; the third, a string
constexpr size_t kPlaceParts = 0xC0;                        // method of a screen, after loading its definition
constexpr size_t kAttach = 0xE0, kButtonSize = 0xA88;       // of a button: method, to give it its owner
// Functions of main, called as the constructor of the pause menu does.
constexpr size_t kAlignedAlloc = 0x6241B0, kNew = 0x249070, kDelete = 0x2490C0, kMakeButton = 0x3B5B50, kNameButton = 0x3FB650,
                 kAddAction = 0x38F900, kLoadDefinition = 0x365670;
constexpr size_t kActions = 0x890, kTextId = 0x410;         // of a button: vector of std::function, and a string
constexpr size_t kMouseX = 0xB4, kMouseY = 0xBC;    // floats, in pixels of the window

std::mutex g_mutex;
bool g_pointer_moved;
float g_x, g_y;
std::atomic<void (*)(int)> g_callback;
std::atomic<int> g_glyphs{RECOMP_GLYPHS_SWITCH};
// The bit over the seven parts tells it from the value the option has by itself.
constexpr int kHudWritten = 1 << 21;
std::atomic<int> g_hud{kHudWritten};

// Each row of the settings is a resolution for main: here, the place of the row and a zero. What
// goes before them is the row that was chosen, which main writes (see tools/recomp/wide.py).
constexpr size_t kMaxOptions = 16;
int32_t g_rows[2 * (kMaxOptions + 1)];
std::vector<recomp_option> g_options;
bool g_options_changed;
int g_select = -1;
std::atomic<int> g_selected{-1};
// main lets go of the selected row in the frame after its text changes, and then takes another one.
int g_kept, g_kept_frames;
std::atomic<void (*)(int)> g_on_option, g_on_data;
std::atomic<uint64_t> g_language;  // 8 characters at most
int g_image_height = 720;

template <class T>
T read(const char *base, size_t offset) {
    T value;
    memcpy(&value, base + offset, sizeof value);
    return value;
}
template <class T>
void write(char *base, size_t offset, T value) { memcpy(base + offset, &value, sizeof value); }

bool known_version(const recomp_game *game) {
    static const bool known = [game] {
        bool same = game->info->text_size == kTextSize && game->info->data == kDataOffset;
        if (!same) recomp_log("menus: not the version of the game this was made for; touch does not work in them");
        return same;
    }();
    return known;
}

const void *method(const char *object, size_t offset) {
    return read<const void *>(read<const char *>(object, 0), offset);
}

char *find_screen(const char *image, const char *table) {
    auto app = read<const char *>(image, kApp);
    auto manager = app ? read<const char *>(app, kAppScreens) : nullptr;
    if (!manager) return nullptr;
    auto screen = read<char *const *>(manager, kScreensBegin), end = read<char *const *>(manager, kScreensEnd);
    for (; screen != end; screen++)
        if (*screen && read<const char *>(*screen, 0) == table) return *screen;
    return nullptr;
}

int selected_row(const char *screen) {
    auto row = read<char *const *>(screen, kRowsBegin), end = read<char *const *>(screen, kRowsEnd);
    auto found = std::find(row, end, read<char *>(screen, kSelected));
    return found == end ? -1 : found - row;
}

void show_options(char *screen) {
    static char *last;
    std::vector<recomp_option> options;
    int select;
    {
        std::lock_guard lock(g_mutex);
        if (last == screen && !g_options_changed) return;
        last = screen, g_options_changed = false, options = g_options;
        select = g_select, g_select = -1;
    }
    if (!screen) return;
    auto row = read<char *const *>(screen, kRowsBegin);
    int count = std::min<size_t>(read<char *const *>(screen, kRowsEnd) - row, options.size());
    int from = select >= 0 ? select : selected_row(screen), nearest = -1;
    for (size_t offset : kToggles) {
        auto toggle = read<char *>(screen, offset);
        write(toggle, kHidden, true);
        recomp_call(method(toggle, kDisable), toggle);
    }
    for (int i = 0; i < count; i++) {
        bool shown = *options[i].text;
        // Not with the method that disables it: nothing was found that undoes all it does.
        write(row[i], kHidden, !shown), write(row[i], kEnabled, shown);
        if (shown) recomp_call(method(row[i], kSetText), row[i], options[i].text);
    }
    for (int i = 0; from >= 0 && i < count; i++)
        if (*options[i].text && (nearest < 0 || abs(i - from) < abs(nearest - from))) nearest = i;
    g_kept = nearest, g_kept_frames = nearest >= 0 ? 5 : 0;
}

// main only takes what points at the letters of a row: here, anywhere on it does. With g_mutex taken.
void point_at_row(const char *image, float &x, float y) {
    constexpr float kHalfWidth = 380, kHalfHeight = 31, kUnits = 1080 / 720.0f;  // the panel, and the distance between rows
    char *screen = recomp_screen_width() == 1280 ? nullptr : find_screen(image, image + kResolutionScreen);
    if (!screen) return;
    auto row = read<char *const *>(screen, kRowsBegin), end = read<char *const *>(screen, kRowsEnd);
    for (; row != end; row++) {
        float row_x = read<float>(*row, kPlaceX), row_y = read<float>(*row, kPlaceY);
        if (!read<bool>(*row, kHidden) && fabsf(x * kUnits - row_x) < kHalfWidth && fabsf(y * kUnits - row_y) < kHalfHeight) x = row_x / kUnits;
    }
}

void update_options(char *image) {
    if (recomp_screen_width() == 1280) return;  // the rest of this is in the changes for that
    size_t count;
    {
        std::lock_guard lock(g_mutex);
        count = g_options.size();
    }
    const int32_t *begin = g_rows + 2, *end = begin + 2 * count;
    write(image, kOwnBuffer, begin);
    write(image, kResolutions, begin), write(image, kResolutions + 8, end), write(image, kResolutions + 16, end);
    if (int chosen = g_rows[0]) {
        g_rows[0] = 0;
        auto callback = g_on_option.load();
        if (callback && chosen <= static_cast<int>(count)) callback(chosen - 1);
    }
    static bool open;
    char *screen = find_screen(image, image + kResolutionScreen);
    if (auto callback = g_on_option.load(); !open && screen && callback) callback(-1);
    open = screen;
    show_options(screen);
    if (screen && g_kept_frames > 0) {
        g_kept_frames--;
        if (selected_row(screen) != g_kept)
            recomp_call(image + kSelect, screen, read<char *const *>(screen, kRowsBegin)[g_kept]);
    }
    g_selected = screen ? selected_row(screen) : -1;
}

std::atomic<bool> g_log_pressed;
// main calls these two without the trampoline of the imports, so they cannot call anything.
void press_log(void *, void *) { g_log_pressed = true; }
void *manage_log(void *, void *, int) { return nullptr; }  // copies and destroys the action, which has no data

char *make_log_button(char *image, char *screen) {
    char *button = nullptr;
    if (recomp_call(image + kAlignedAlloc, &button, size_t{8}, kButtonSize) || !button) return nullptr;
    recomp_call(image + kMakeButton, button, screen);
    recomp_call(method(button, kAttach), button, screen + kOwner);
    // After the one of the display: the controller may follow this order.
    auto begin = read<char **>(screen, kPartsBegin), end = read<char **>(screen, kPartsEnd);
    size_t count = end - begin;
    auto parts = reinterpret_cast<char **>(recomp_call(image + kNew, (count + 1) * sizeof(char *)));
    auto after = std::find(begin, end, read<char *>(screen, kDisplayButton));
    if (after != end) after++;
    auto place = std::copy(begin, after, parts);
    *place = button;
    std::copy(after, end, place + 1);
    write(screen, kPartsBegin, parts), write(screen, kPartsEnd, parts + count + 1), write(screen, kPartsLimit, parts + count + 1);
    recomp_call(image + kDelete, begin);
    recomp_call(image + kNameButton, screen + kNames, "mSaveLogButton", button);
    const void *action[] = {nullptr, nullptr, reinterpret_cast<void *>(manage_log), reinterpret_cast<void *>(press_log)};
    recomp_call(image + kAddAction, button + kActions, action);
    const char *definition = read<int8_t>(screen, kDefinition + 23) < 0 ? read<const char *>(screen, kDefinition) : screen + kDefinition;
    recomp_call(image + kLoadDefinition, screen + kLoader, screen, definition);
    recomp_call(method(screen, kPlaceParts), screen);
    // Without the text it inherits: the menu would explain the other button.
    if (read<int8_t>(button, kTextId + 23) < 0) *read<char *>(button, kTextId) = 0, write(button, kTextId + 8, size_t{0});
    else write(button, kTextId, '\0'), write(button, kTextId + 23, char{23});
    bool spanish = !strncmp(recomp_game_language(), "es", 2);
    recomp_call(method(button, kSetText), button, spanish ? "Guardar registro" : "Save log");
    return button;
}

// The pause menu has no button to spare, so this makes one. fs.cpp adds its place to the definition.
void update_log_button(char *image) {
    static char *last, *button;
    auto callback = g_on_data.load();
    if (!callback || recomp_screen_width() == 1280) return;
    if (char *screen = find_screen(image, image + kPauseScreen)) {
        auto begin = read<char **>(screen, kPartsBegin), end = read<char **>(screen, kPartsEnd);
        if (last != screen || std::find(begin, end, button) == end) last = screen, button = make_log_button(image, screen);
    } else {
        last = nullptr;
    }
    if (g_log_pressed.exchange(false)) callback(RECOMP_SAVE_LOG);
}

bool menu_open(const char *image) {
    auto app = read<const char *>(image, kApp);
    auto manager = app ? read<const char *>(app, kAppScreens) : nullptr;
    if (!manager) return false;
    auto screen = read<char *const *>(manager, kScreensBegin), end = read<char *const *>(manager, kScreensEnd);
    for (; screen != end; screen++) {
        if (!*screen || !read<bool>(*screen, kScreenIsMenu)) continue;
        auto method = read<const void *>(read<const char *>(*screen, 0), kScreenFlagsMethod);
        if ((recomp_call(method, *screen) & 3) == 3) return true;
    }
    return false;
}

}  // namespace

void game_menu_update() {
    static int last = RECOMP_SCREEN_STARTING;
    const recomp_game *game = recomp_current_game();
    if (!known_version(game)) return;
    char *image = game->image;
    update_options(image);
    for (int i = 0; i < 3; i++) write(image, kGlyphs[i], i == g_glyphs);
    write(image, kEditorGridSize, g_hud.load());
    if (read<int8_t>(image, kLanguage + 23) >= 0) g_language = read<uint64_t>(image, kLanguage) & ~0ull >> 8;
    update_log_button(image);
    if (int pressed = read<int>(image, kDataButton); pressed == kImportPressed || pressed == kExportPressed) {
        write(image, kDataButton, 0);
        if (auto callback = g_on_data.load()) callback(pressed == kImportPressed ? RECOMP_IMPORT_DATA : RECOMP_EXPORT_DATA);
        else recomp_log("menus: nobody imports or exports the data here");
    }
    int now = menu_open(image)                       ? RECOMP_SCREEN_MENU
              : !read<bool>(image, kUseOcclusion)   ? RECOMP_SCREEN_GAME_MENU
              : last == RECOMP_SCREEN_STARTING      ? RECOMP_SCREEN_STARTING  // until the first menu
                                                    : RECOMP_SCREEN_PLAYING;
    bool changed = now != last;
    last = now;
    if (changed) {
        // While playing, the mouse would decide where the character aims.
        if (now == RECOMP_SCREEN_PLAYING) write(image, kUseMouse, false);
        if (auto callback = g_callback.load()) callback(now);
    }
    std::lock_guard lock(g_mutex);
    auto mouse = read<char *>(image, kMouse);
    if (g_pointer_moved && mouse && now != RECOMP_SCREEN_PLAYING) {
        float scale = g_image_height / 720.0f, x = g_x;
        point_at_row(image, x, g_y);
        write(mouse, kMouseX, x * scale), write(mouse, kMouseY, g_y * scale);
        write(image, kUseMouse, true);
    }
    g_pointer_moved = false;
}

void recomp_set_glyphs(int glyphs) { g_glyphs = glyphs; }
void recomp_on_data(void (*callback)(int)) { g_on_data = callback; }
const char *recomp_game_language() {
    static thread_local char text[8];
    uint64_t language = g_language;
    memcpy(text, &language, sizeof text);
    return *text ? text : recomp_language();
}
void recomp_set_hud(int sizes) { g_hud = sizes | kHudWritten; }

void recomp_set_pointer(float x, float y) {
    std::lock_guard lock(g_mutex);
    g_x = x, g_y = y, g_pointer_moved = true;
}

void game_menu_start() {
    const recomp_game *game = recomp_current_game();
    if (g_image_height == 720 || !known_version(game)) return;
    int expected[] = {recomp_screen_width(), 720}, size[] = {recomp_image_width(), g_image_height};
    if (memcmp(game->image + kWindowSize, expected, sizeof expected)) return recomp_log("menus: the size is not where it was");
    memcpy(game->image + kWindowSize, size, sizeof size);
}

void recomp_set_image_height(int height) { g_image_height = height; }
int recomp_image_height() { return g_image_height; }
int recomp_image_width() { return recomp_screen_width() * g_image_height / 720; }

void recomp_set_options(const recomp_option *options, size_t count, int select) {
    std::lock_guard lock(g_mutex);
    if (select >= 0) g_select = select;
    g_options.assign(options, options + (count < kMaxOptions ? count : kMaxOptions)), g_options_changed = true;
    for (size_t i = 0; i < g_options.size(); i++) g_rows[2 * i + 2] = i + 1;
}
int recomp_selected_option() { return g_selected; }
void recomp_on_option(void (*callback)(int)) { g_on_option = callback; }

void recomp_on_screen(void (*callback)(int)) { g_callback = callback; }
