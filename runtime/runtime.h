// Interface of libruntime.so for whoever loads the game.
#pragma once
#include "recomp_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

// An import of main. If `current` is still `stub`, it is not implemented.
typedef struct {
    const void *stub, *current;
    const char *name;
} recomp_import;

typedef struct {
    char *image;
    const recomp_info *info;
    // The ones main defines; NULL if it does not.
    const void *malloc, *free, *aligned_alloc;
    const void *startup;  // nninitStartup
} recomp_game;

// Registers the library of the game, opened with dlopen, and installs the crash handler.
// Returns false, with the reason in the log, if it is not compatible.
bool recomp_init(void *library);

// Valid after recomp_init.
const recomp_game *recomp_current_game(void);

// Runs nninitStartup and then the constructors of the game, once, on the thread that will run
// nnMain. It attaches that thread if it was not attached yet. Returns false if the library
// has nothing to start.
bool recomp_start(void);

const recomp_import *recomp_import_table(size_t *count);

// Folders of the RomFS and of the data the game writes (saves and cache). They must exist;
// NULL keeps the previous one. Call it before the game mounts them.
bool recomp_set_folders(const char *rom, const char *data);

// Language the game asks for: a console code of up to 7 characters. "en-US" if never called.
bool recomp_set_language(const char *code);
const char *recomp_language(void);

// Window the game draws on. The first one has to be set before the game creates its Vulkan
// surface. With NULL, nothing uses the previous one after this returns, and what the game draws
// waits for another. The window must stay valid until then.
struct ANativeWindow;
void recomp_set_window(struct ANativeWindow *window);
// Black bars at each side of the image of the game, in pixels of the window, which has to have room
// for them. Before recomp_set_window; the game does not know about them.
void recomp_set_bars(int x, int y);

// Stops the game and its sound, or lets them go on. For when the app is not on the screen.
void recomp_set_paused(bool paused);

// Controller buttons, with the bits main reads (checked against the codes it gives each one).
enum : uint64_t {
    RECOMP_PAD_A = 1 << 0, RECOMP_PAD_B = 1 << 1, RECOMP_PAD_X = 1 << 2, RECOMP_PAD_Y = 1 << 3,
    RECOMP_PAD_LEFT_STICK = 1 << 4, RECOMP_PAD_RIGHT_STICK = 1 << 5, RECOMP_PAD_L = 1 << 6, RECOMP_PAD_R = 1 << 7,
    RECOMP_PAD_ZL = 1 << 8, RECOMP_PAD_ZR = 1 << 9, RECOMP_PAD_PLUS = 1 << 10, RECOMP_PAD_MINUS = 1 << 11,
    RECOMP_PAD_LEFT = 1 << 12, RECOMP_PAD_UP = 1 << 13, RECOMP_PAD_RIGHT = 1 << 14, RECOMP_PAD_DOWN = 1 << 15,
};

typedef struct {
    uint64_t buttons;
    float left[2], right[2];  // from -1 to 1; right and up are positive
} recomp_pad;

// State of the controller of the first player, from any thread. A button pressed and released
// between two reads of the game is still seen once.
void recomp_set_pad(const recomp_pad *pad);

// Called on a thread of the game once per frame, before it reads the controller.
void recomp_on_frame(void (*callback)(void));

// What the game shows, for a touch interface.
enum {
    RECOMP_SCREEN_STARTING,   // before its first menu
    RECOMP_SCREEN_PLAYING,
    RECOMP_SCREEN_MENU,       // the main menu, pause and their panels
    RECOMP_SCREEN_GAME_MENU,  // menus that belong to the match, such as a shop
};
// Called on a thread of the game each time it changes.
void recomp_on_screen(void (*callback)(int screen));

// Width of the image the game draws, for a height of 720: 1280, or more if it was recompiled for a
// wider screen. The positions of the pointer and of the figures go up to it.
int recomp_screen_width(void);

// Pixels the game draws in height, with the same proportions; 720 if never called. Only before the
// game starts: it reads its size once. The positions of the pointer and the figures do not change.
void recomp_set_image_height(int height);
int recomp_image_height(void);
int recomp_image_width(void);

// Rows of the display settings of the game, in the pause menu and in the main one: at most 16.
typedef struct {
    char text[64];  // empty: the place of the row is left blank, and it cannot be chosen
} recomp_option;
// `select` is the row to leave selected, or -1 for the one that was. If that one is blank, the nearest.
void recomp_set_options(const recomp_option *options, size_t count, int select);
// The row that is selected, or -1 if there is none or their screen is not open.
int recomp_selected_option(void);
// Called on a thread of the game when one is chosen, with its place in the list, and with -1 when
// their screen opens. While it is open there must always be the same number of rows.
void recomp_on_option(void (*callback)(int option));

// Language the player chose in the game, such as "es"; before it is known, the one of recomp_language.
const char *recomp_game_language(void);

// Called on a thread of the game when a button is pressed: to import or to export the saves, in the main
// menu, or to save the log, in the pause menu. The last one is only there if this was called.
enum { RECOMP_IMPORT_DATA, RECOMP_EXPORT_DATA, RECOMP_SAVE_LOG };
void recomp_on_data(void (*callback)(int action));

// Size of each part of what is shown while playing: three bits for each one, in quarters over the
// normal size. The parts, from the lowest bits, are those of tools/assets/hud.lua.
void recomp_set_hud(int sizes);

// Points at something in a menu, in the pixels of that image; A activates it. Ignored while playing.
void recomp_set_pointer(float x, float y);

// Whose buttons the game draws in its texts. It has them all; the console only used its own.
enum { RECOMP_GLYPHS_SWITCH, RECOMP_GLYPHS_PLAYSTATION, RECOMP_GLYPHS_XBOX };
void recomp_set_glyphs(int glyphs);

// Frames per second at most; 0 for no limit.
void recomp_set_frame_rate(int rate);

// Called twice per second, on the thread that presents, with the frames per second of the game.
void recomp_on_frames(void (*callback)(int per_second));

// White figure drawn over the game, in the pixels of an image 720 high. A line from a to b with round ends;
// a circle if both are the same. `line` other than 0 leaves only an outline of that width.
// White, or black with a negative alpha.
typedef struct {
    float ax, ay, bx, by, radius, line, alpha;
} recomp_shape;

// Replaces all the figures; none leaves the game as it is.
void recomp_set_overlay(const recomp_shape *shapes, size_t count);

// Logs every Vulkan call. Failed ones are always logged.
void recomp_set_vulkan_trace(bool on);

// Keeps the log in `folder` too, from now on: log.txt, and log.1.txt and log.2.txt of the two runs before.
void recomp_log_to(const char *folder);

// Writes to stderr and to logcat, with the tag plutoandroid, and to the file of recomp_log_to.
// What the player saves to report a problem comes from here: nothing that says who they are.
void recomp_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

// Aborts after showing the call stack. The SIGABRT handler is not enough: on the
// emulator it never gets to run.
[[noreturn]] void recomp_abort(void);

#ifdef __cplusplus
}
#endif
