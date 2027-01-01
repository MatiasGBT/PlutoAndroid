// Minimal app: gives the game its folders and the window, and runs nnMain in a thread.
//
// The game is paused while the app is not in front or has no window (another app, screen off),
// and goes on where it was. Android can still end the process in the meantime, if it needs the
// memory: then the game starts again from what it saved.
#include <algorithm>
#include <android/configuration.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/window.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <initializer_list>
#include <pthread.h>
#include <string.h>
#include <string>
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <utility>
#include <vector>

#include "controls.h"
#include "fit.h"
#include "gamepad.h"
#include "language.h"
#include "runtime.h"

namespace {

constexpr int kHeight = 720;  // of the image of the game, which Android enlarges; for the width, recomp_screen_width

std::string g_rom, g_data;
std::string g_own;  // what this app converted: android/java/io/github/matiasgbt/plutoandroid/convert/Installer.java
constexpr char kConverter[] = "1";  // Installer.VERSION

bool converted_here() {
    char version[8] = {};
    int file = open((g_own + "/ready").c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return false;
    bool read_it = read(file, version, sizeof version - 1) > 0;
    close(file);
    return read_it && !strcmp(version, kConverter);
}

int g_window_width = 1280, g_window_height = kHeight;  // what touches are measured in
Fit g_fit = {1280, kHeight, 0, 0};
ANativeActivity *g_activity;

[[noreturn]] void quit(const char *reason) {
    recomp_log("app: %s", reason);
    _exit(0);
}

void *g_game;

void load_game() {
    g_game = dlopen((g_own + "/libgame.so").c_str(), RTLD_NOW);
    if (!g_game) {
        recomp_log("app: %s", dlerror());
        quit("the game does not load");
    }
    if (!recomp_init(g_game) || !recomp_set_folders(g_rom.c_str(), g_data.c_str())) quit("the game cannot start");
}

void *run_game(void *) {
    alignas(16) static char tls[0x4000];  // zeroed: recomp_start fills it
    recomp_thread_attach(reinterpret_cast<recomp_tcb *>(tls));
    void *entry = dlsym(g_game, "game_nnMain");
    if (!entry || !recomp_start()) quit("the game does not start");
    recomp_call(entry, 0ull);
    quit("the game ended");
}

// What the NDK does not offer. Everything here is called on the main thread.
jobject window_of(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    return env->CallObjectMethod(activity->clazz, env->GetMethodID(env->GetObjectClass(activity->clazz), "getWindow",
                                                                   "()Landroid/view/Window;"));
}
jobject view_of(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    jobject window = window_of(activity);
    return env->CallObjectMethod(window, env->GetMethodID(env->GetObjectClass(window), "getDecorView",
                                                          "()Landroid/view/View;"));
}

// The window can change after it is created: opened on a locked phone it starts upright.
void measure_window() {
    JNIEnv *env = g_activity->env;
    if (env->PushLocalFrame(16)) return env->ExceptionClear();
    jobject view = view_of(g_activity);
    jclass type = env->GetObjectClass(view);
    int width = env->CallIntMethod(view, env->GetMethodID(type, "getWidth", "()I"));
    int height = env->CallIntMethod(view, env->GetMethodID(type, "getHeight", "()I"));
    env->PopLocalFrame(nullptr);
    if (width <= 0 || height <= 0 || (width == g_window_width && height == g_window_height)) return;
    g_window_width = width, g_window_height = height;
    recomp_log("app: the window is %dx%d now", width, height);
}

void on_touch(const AInputEvent *event) {
    int32_t action = AMotionEvent_getAction(event);
    if ((action & AMOTION_EVENT_ACTION_MASK) == AMOTION_EVENT_ACTION_DOWN) measure_window();
    size_t index = action >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT & 0xFF;
    auto id = [&](size_t i) { return AMotionEvent_getPointerId(event, i); };
    auto x = [&](size_t i) { return g_fit.x(AMotionEvent_getX(event, i), g_window_width) * recomp_screen_width() / recomp_image_width(); };
    auto y = [&](size_t i) { return g_fit.y(AMotionEvent_getY(event, i), g_window_height) * kHeight / recomp_image_height(); };
    switch (action & AMOTION_EVENT_ACTION_MASK) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN: controls_down(id(index), x(index), y(index)); break;
        case AMOTION_EVENT_ACTION_MOVE:
            for (size_t i = 0; i < AMotionEvent_getPointerCount(event); i++) controls_move(id(i), x(i), y(i));
            break;
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP: controls_up(id(index)); break;
        case AMOTION_EVENT_ACTION_CANCEL: controls_cancel(); break;
    }
}

// Controllers, by any way Android has to connect them.
struct Device {
    int id;
    bool z_sticks;  // the right stick is Z and RZ, as Android asks for; if not, RX and RY
    Gamepad pad;
    bool used = false;
};
std::vector<Device> g_devices;

bool is_gamepad(int sources) {
    return (sources & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD ||
           (sources & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK;
}

// The NDK does not say when a controller connects, and without Java nothing can listen to it. The
// list costs little: Android keeps it in this process.
void look_for_gamepads() {
    JNIEnv *env = g_activity->env;
    if (env->PushLocalFrame(64)) return env->ExceptionClear();
    std::vector<Device> found;
    bool fresh = false;
    jclass type = env->FindClass("android/view/InputDevice");
    auto method = [&](const char *name, const char *signature) { return env->GetMethodID(type, name, signature); };
    auto ids = static_cast<jintArray>(env->CallStaticObjectMethod(type, env->GetStaticMethodID(type, "getDeviceIds", "()[I")));
    std::vector<jint> all(ids ? env->GetArrayLength(ids) : 0);
    if (ids) env->GetIntArrayRegion(ids, 0, all.size(), all.data());
    for (jint id : all) {
        auto known = std::find_if(g_devices.begin(), g_devices.end(), [id](const Device &d) { return d.id == id; });
        if (known != g_devices.end()) {
            found.push_back(*known);
            continue;
        }
        jobject device = env->CallStaticObjectMethod(type, env->GetStaticMethodID(type, "getDevice", "(I)Landroid/view/InputDevice;"), id);
        if (device && !env->CallBooleanMethod(device, method("isVirtual", "()Z")) &&
            is_gamepad(env->CallIntMethod(device, method("getSources", "()I")))) {
            auto has = [&](int axis) {
                jobject range = env->CallObjectMethod(device, method("getMotionRange", "(I)Landroid/view/InputDevice$MotionRange;"), axis);
                bool there = range;
                env->DeleteLocalRef(range);
                return there;
            };
            int vendor = env->CallIntMethod(device, method("getVendorId", "()I"));
            int product = env->CallIntMethod(device, method("getProductId", "()I"));
            auto text = static_cast<jstring>(env->CallObjectMethod(device, method("getName", "()Ljava/lang/String;")));
            const char *name = text ? env->GetStringUTFChars(text, nullptr) : nullptr;
            found.push_back({id, has(AMOTION_EVENT_AXIS_Z) && has(AMOTION_EVENT_AXIS_RZ), Gamepad(vendor, product, name ? name : "")});
            constexpr const char *kBrands[] = {"Switch", "PlayStation", "Xbox"};
            // Without its name, which can be that of a person: the player may send the log to others.
            recomp_log("app: controller %04x:%04x connected, right stick in %s, buttons of %s", vendor, product,
                       found.back().z_sticks ? "Z RZ" : "RX RY", kBrands[found.back().pad.glyphs()]);
            if (name) env->ReleaseStringUTFChars(text, name);
            fresh = true;
        }
        env->DeleteLocalRef(device);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->PopLocalFrame(nullptr);
    bool lost = found.empty() && !g_devices.empty();
    for (const Device &old : g_devices)
        lost |= old.used && std::none_of(found.begin(), found.end(), [&](const Device &d) { return d.id == old.id; });
    g_devices = std::move(found);
    if (lost) {
        recomp_log("app: controller disconnected");
        controls_pad_connected(false, RECOMP_GLYPHS_SWITCH);
    }
    if (fresh) controls_pad_connected(true, g_devices.back().pad.glyphs());
}

Device *gamepad_of(const AInputEvent *event) {
    int id = AInputEvent_getDeviceId(event);
    auto find = [id]() -> Device * {
        for (Device &device : g_devices)
            if (device.id == id) return &device;
        return nullptr;
    };
    Device *device = find();
    if (!device && is_gamepad(AInputEvent_getSource(event))) look_for_gamepads(), device = find();
    return device;
}

bool on_gamepad(Device &device, const AInputEvent *event) {
    bool motion = AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION;
    uint64_t key = motion ? 0 : device.pad.button(AKeyEvent_getKeyCode(event), AKeyEvent_getScanCode(event));
    // Home, volume and the like are for Android.
    if (motion ? !is_gamepad(AInputEvent_getSource(event)) : !key) return false;
    device.used = true;
    if (motion) {
        auto axis = [event](int which) { return AMotionEvent_getAxisValue(event, which, 0); };
        device.pad.move({{axis(AMOTION_EVENT_AXIS_X), axis(AMOTION_EVENT_AXIS_Y)},
                        {axis(device.z_sticks ? AMOTION_EVENT_AXIS_Z : AMOTION_EVENT_AXIS_RX),
                         axis(device.z_sticks ? AMOTION_EVENT_AXIS_RZ : AMOTION_EVENT_AXIS_RY)},
                        std::max(axis(AMOTION_EVENT_AXIS_LTRIGGER), axis(AMOTION_EVENT_AXIS_BRAKE)),
                        std::max(axis(AMOTION_EVENT_AXIS_RTRIGGER), axis(AMOTION_EVENT_AXIS_GAS)),
                        {axis(AMOTION_EVENT_AXIS_HAT_X), axis(AMOTION_EVENT_AXIS_HAT_Y)}});
    } else {
        device.pad.key(key, AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN);
    }
    recomp_pad all = device.pad.pad();
    for (const Device &other : g_devices)
        if (other.id != device.id) join(all, other.pad.pad());
    controls_pad(all, device.pad.glyphs());
    return true;
}

int g_timer = -1;
int on_timer(int fd, int, void *) {
    uint64_t times;
    if (read(fd, &times, sizeof times) == sizeof times) look_for_gamepads();
    return 1;
}
void watch_gamepads(bool on) {
    if (g_timer < 0) {
        g_timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
        ALooper_addFd(ALooper_forThread(), g_timer, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, on_timer, nullptr);
    }
    itimerspec every = {{on ? 2 : 0, 0}, {on ? 2 : 0, 0}};
    timerfd_settime(g_timer, 0, &every, nullptr);
    if (on) look_for_gamepads();
}

// Opens one of the Java screens of the app.
void open_screen(ANativeActivity *activity, const char *name, std::initializer_list<std::pair<const char *, bool>> flags) {
    JNIEnv *env = activity->env;
    if (env->PushLocalFrame(16)) return env->ExceptionClear();
    jclass type = env->FindClass("android/content/Intent");
    jobject intent = env->NewObject(type, env->GetMethodID(type, "<init>", "()V"));
    env->CallObjectMethod(intent, env->GetMethodID(type, "setClassName", "(Landroid/content/Context;Ljava/lang/String;)Landroid/content/Intent;"),
                          activity->clazz, env->NewStringUTF((std::string("io.github.matiasgbt.plutoandroid.") + name).c_str()));
    for (auto [key, value] : flags)
        env->CallObjectMethod(intent, env->GetMethodID(type, "putExtra", "(Ljava/lang/String;Z)Landroid/content/Intent;"),
                              env->NewStringUTF(key), jboolean(value));
    env->CallObjectMethod(intent, env->GetMethodID(type, "putExtra", "(Ljava/lang/String;I)Landroid/content/Intent;"),
                          env->NewStringUTF("process"), jint(getpid()));
    env->CallObjectMethod(intent, env->GetMethodID(type, "putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;"),
                          env->NewStringUTF("folder"), env->NewStringUTF(g_rom.c_str()));
    env->CallVoidMethod(activity->clazz, env->GetMethodID(env->GetObjectClass(activity->clazz), "startActivity",
                                                          "(Landroid/content/Intent;)V"), intent);
    if (env->ExceptionCheck()) env->ExceptionDescribe(), env->ExceptionClear();
    env->PopLocalFrame(nullptr);
}

// Importing and exporting the saves needs the file picker of Android, and that needs Java: another
// activity does it. The buttons are pressed on a thread of the game, and Java is for the main one.
int g_data_event = -1;
constexpr int kSaveLog = RECOMP_EXPORT_DATA + 1;  // the same way, for the log
void on_data(int action) {
    uint64_t value = action + 1;
    if (write(g_data_event, &value, sizeof value) != sizeof value) recomp_log("app: the screen for the files does not open");
}
void on_save_log() { on_data(kSaveLog); }
int open_data(int fd, int, void *) {
    uint64_t value;
    if (read(fd, &value, sizeof value) != sizeof value) return 1;
    bool spanish = !strncmp(recomp_game_language(), "es", 2);
    if (value == kSaveLog + 1) open_screen(g_activity, "LogActivity", {{"spanish", spanish}});
    else open_screen(g_activity, "DataActivity", {{"import", value == RECOMP_IMPORT_DATA + 1}, {"spanish", spanish}});
    return 1;
}

// Returns whether the event was used.
bool handle(const AInputEvent *event) {
    if (Device *device = gamepad_of(event)) return on_gamepad(*device, event);
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION) {
        if ((AInputEvent_getSource(event) & AINPUT_SOURCE_TOUCHSCREEN) != AINPUT_SOURCE_TOUCHSCREEN) return false;
        on_touch(event);
        return true;
    }
    // Android would end the game with it. While playing it is ignored: the gesture starts at the
    // edges, next to the controls.
    if (AKeyEvent_getKeyCode(event) != AKEYCODE_BACK) return false;
    if (AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_UP && !(AKeyEvent_getFlags(event) & AKEY_EVENT_FLAG_CANCELED))
        controls_back();
    return true;
}

// Everything here is called on the main thread.
bool g_in_front = false;
ANativeWindow *g_window = nullptr;

void update_pause() {
    static bool paused = false;
    bool now = !g_in_front || !g_window;
    if (now == paused) return;
    paused = now;
    // What is released while away does not arrive.
    for (Device &device : g_devices) device.pad.release();
    if (now) controls_cancel();
    else controls_resumed();
    recomp_set_paused(now);
}
void on_resume(ANativeActivity *) { g_in_front = true, watch_gamepads(true), update_pause(); }
void on_pause(ANativeActivity *) { g_in_front = false, watch_gamepads(false), update_pause(); }

void set_language() {
    AConfiguration *config = AConfiguration_new();
    AConfiguration_fromAssetManager(config, g_activity->assetManager);
    char language[3] = {}, country[3] = {};
    AConfiguration_getLanguage(config, language), AConfiguration_getCountry(config, country);
    AConfiguration_delete(config);
    const char *code = switch_language(language, country);
    recomp_log("app: the phone is in %s-%s, and the game starts in %s", language, country, code);
    recomp_set_language(code);
}

void on_window_created(ANativeActivity *, ANativeWindow *window) {
    // Before setting the geometry, which changes what these return.
    g_window_width = ANativeWindow_getWidth(window), g_window_height = ANativeWindow_getHeight(window);
    recomp_log("app: window of %dx%d", g_window_width, g_window_height);
    static bool started = false;
    if (!started) set_language(), load_game();
    ANativeWindow_acquire(window);
    if (!started) controls_start(g_data.c_str(), on_save_log);  // it knows the size of the image
    // Opened on a locked phone the window starts upright, but the game is always shown lying down.
    g_fit = fit(std::max(g_window_width, g_window_height), std::min(g_window_width, g_window_height),
                recomp_image_width(), recomp_image_height());
    if (g_fit.bar_x || g_fit.bar_y) recomp_log("app: bars of %d and %d", g_fit.bar_x, g_fit.bar_y);
    ANativeWindow_setBuffersGeometry(window, g_fit.width, g_fit.height, WINDOW_FORMAT_RGBA_8888);
    recomp_set_bars(g_fit.bar_x, g_fit.bar_y);
    recomp_set_window(window);
    g_window = window;
    if (started) return update_pause();
    started = true;
    update_pause();
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 8 << 20);
    pthread_t thread;
    if (pthread_create(&thread, &attributes, run_game, nullptr)) quit("no thread for the game");
}

void on_window_destroyed(ANativeActivity *, ANativeWindow *window) {
    g_window = nullptr;
    update_pause();
    recomp_set_window(nullptr);
    ANativeWindow_release(window);
}

// The player closed the app. A new activity in this process would find the game half way.
void on_destroy(ANativeActivity *) { quit("closed"); }

// Android considers the app stuck if nobody takes its events.
int on_input(int, int, void *data) {
    auto *queue = static_cast<AInputQueue *>(data);
    AInputEvent *event;
    while (AInputQueue_getEvent(queue, &event) >= 0)
        if (!AInputQueue_preDispatchEvent(queue, event)) AInputQueue_finishEvent(queue, event, handle(event));
    return 1;
}
void on_queue_created(ANativeActivity *, AInputQueue *queue) {
    AInputQueue_attachLooper(queue, ALooper_forThread(), ALOOPER_POLL_CALLBACK, on_input, queue);
}
void on_queue_destroyed(ANativeActivity *, AInputQueue *queue) { AInputQueue_detachLooper(queue); }

// View.setSystemUiVisibility.
void hide_bars(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    jobject view = view_of(activity);
    // IMMERSIVE_STICKY | FULLSCREEN | HIDE_NAVIGATION, and the three LAYOUT_ ones
    env->CallVoidMethod(view, env->GetMethodID(env->GetObjectClass(view), "setSystemUiVisibility", "(I)V"),
                        0x1000 | 0x4 | 0x2 | 0x700);
    if (env->ExceptionCheck()) env->ExceptionClear();
}
// The window takes the whole screen, also next to the camera. NativeActivity leaves that strip black.
void use_whole_screen(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    jobject window = window_of(activity);
    jclass type = env->GetObjectClass(window);
    jobject attributes = env->CallObjectMethod(window, env->GetMethodID(type, "getAttributes",
                                                                       "()Landroid/view/WindowManager$LayoutParams;"));
    jfieldID mode = env->GetFieldID(env->GetObjectClass(attributes), "layoutInDisplayCutoutMode", "I");
    env->SetIntField(attributes, mode, 1);  // SHORT_EDGES
    env->CallVoidMethod(window, env->GetMethodID(type, "setAttributes", "(Landroid/view/WindowManager$LayoutParams;)V"),
                        attributes);
    if (env->ExceptionCheck()) env->ExceptionClear();
}
void on_focus(ANativeActivity *activity, int focused) {
    if (focused) hide_bars(activity);
}

}  // namespace

extern "C" __attribute__((visibility("default"))) void ANativeActivity_onCreate(ANativeActivity *activity, void *,
                                                                              size_t) {
    g_data = activity->internalDataPath;
    recomp_log_to(g_data.c_str());
    g_own = g_data + "/../game";
    g_rom = g_own + "/rom";
    recomp_log("app: data in %s, saves in %s", g_rom.c_str(), g_data.c_str());
    bool ready = converted_here();
    // The second one: the player still has to say what to do with the folder the game came from.
    if (!ready || !access((g_own + "/source.txt").c_str(), F_OK)) {
        if (!ready) recomp_log("app: the game has to be converted");
        open_screen(activity, "SetupActivity", {});
        activity->callbacks->onDestroy = on_destroy;  // trying again starts a new process
        ANativeActivity_finish(activity);
        return;
    }
    ANativeActivity_setWindowFlags(activity, AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);
    g_activity = activity;
    use_whole_screen(activity);
    g_data_event = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ALooper_addFd(ALooper_forThread(), g_data_event, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, open_data, nullptr);
    recomp_on_data(on_data);
    activity->callbacks->onNativeWindowCreated = on_window_created;
    activity->callbacks->onNativeWindowDestroyed = on_window_destroyed;
    activity->callbacks->onResume = on_resume;
    activity->callbacks->onPause = on_pause;
    activity->callbacks->onDestroy = on_destroy;
    activity->callbacks->onInputQueueCreated = on_queue_created;
    activity->callbacks->onInputQueueDestroyed = on_queue_destroyed;
    activity->callbacks->onWindowFocusChanged = on_focus;
}
