// main keeps the mouse support of its other versions: with the option UseMouse on, a menu selects
// what is under the pointer, and the button that confirms activates it. On the console nothing
// moves that pointer, so the runtime writes it.
//
// This reads and writes variables of main by address. They were found in version 1.0.38233 and
// are only used if the binary is that one.
#include "game_menu.h"

#include <atomic>
#include <mutex>
#include <string.h>
#include <string>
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
constexpr size_t kResolutionScreen = 0x884818;  // virtual table
// Offsets in its objects.
constexpr size_t kAppScreens = 0x3A8;               // pointer to the screen manager
constexpr size_t kScreensBegin = 0x48, kScreensEnd = 0x50;  // its vector of pointers to screens
constexpr size_t kScreenFlagsMethod = 0x68;         // in the virtual table; 3: visible and in use
constexpr size_t kScreenIsMenu = 0x24;              // it keeps the input for itself
constexpr size_t kRowsBegin = 0x4D0, kRowsEnd = 0x4D8;      // of the resolutions: vector of buttons
constexpr size_t kToggles[] = {0x508, 0x510, 0x518};        // full screen, borders and vertical sync
constexpr size_t kHidden = 0xC, kDisable = 0x78, kSetText = 0x138;  // of a button; methods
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

void show_options(char *screen) {
    static char *last;
    std::vector<recomp_option> options;
    {
        std::lock_guard lock(g_mutex);
        if (last == screen && !g_options_changed) return;
        last = screen, g_options_changed = false, options = g_options;
    }
    if (!screen) return;
    auto row = read<char *const *>(screen, kRowsBegin), end = read<char *const *>(screen, kRowsEnd);
    for (size_t i = 0; row + i < end && i < options.size(); i++) {
        std::string text = options[i].chosen ? "> " + std::string(options[i].text) + " <" : options[i].text;
        recomp_call(method(row[i], kSetText), row[i], text.c_str());
    }
    for (size_t offset : kToggles) {
        auto toggle = read<char *>(screen, offset);
        write(toggle, kHidden, true);
        recomp_call(method(toggle, kDisable), toggle);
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
        float scale = g_image_height / 720.0f;
        write(mouse, kMouseX, g_x * scale), write(mouse, kMouseY, g_y * scale);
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

void recomp_set_options(const recomp_option *options, size_t count) {
    std::lock_guard lock(g_mutex);
    g_options.assign(options, options + (count < kMaxOptions ? count : kMaxOptions)), g_options_changed = true;
    for (size_t i = 0; i < g_options.size(); i++) g_rows[2 * i + 2] = i + 1;
}
void recomp_on_option(void (*callback)(int)) { g_on_option = callback; }

void recomp_on_screen(void (*callback)(int)) { g_callback = callback; }
