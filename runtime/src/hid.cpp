// nn::hid: one full controller, always connected; recomp_set_pad gives its state. It has no
// vibration motors.
#include <algorithm>
#include <atomic>
#include <math.h>
#include <mutex>
#include <string.h>

#include "game_menu.h"
#include "os_sync.h"
#include "pause.h"
#include "runtime.h"
#include "unavailable.h"

namespace {

// NpadStyleSet bits that main asks for: full controller, handheld and two Joy-Con.
constexpr uint32_t kFullKey = 1;
constexpr uint32_t kFirstPlayer = 0;

// What main reads: the buttons at 8 and the sticks at 16. The attributes come after them.
struct NpadState {
    int64_t sampling_number;
    uint64_t buttons;
    int32_t left[2], right[2];
    uint32_t attributes, reserved;
};
constexpr uint32_t kConnected = 1;
constexpr float kStickMax = 32767;

std::mutex g_mutex;
recomp_pad g_pad;
uint64_t g_unread;  // pressed since the last read

struct ControllerSupportResult {
    uint8_t player_count;
    uint32_t selected;
};

void read_state(NpadState *out, uint32_t id, uint32_t style) {
    static std::atomic<int64_t> samples;
    *out = {};
    if (id != kFirstPlayer || style != kFullKey) return;
    auto scale = [](float value) { return static_cast<int32_t>(lroundf(std::clamp(value, -1.0f, 1.0f) * kStickMax)); };
    std::lock_guard lock(g_mutex);
    *out = {++samples, g_pad.buttons | g_unread, {scale(g_pad.left[0]), scale(g_pad.left[1])},
            {scale(g_pad.right[0]), scale(g_pad.right[1])}, kConnected, 0};
    g_unread = 0;
}

[[noreturn]] void no_motors(const char *name) { os_fatal("hid: %s, and there are no vibration devices", name); }

}  // namespace

static std::atomic<void (*)()> g_on_frame;
void recomp_on_frame(void (*callback)()) { g_on_frame = callback; }

void recomp_set_pad(const recomp_pad *pad) {
    std::lock_guard lock(g_mutex);
    g_unread |= pad->buttons & ~g_pad.buttons;
    g_pad = *pad;
}

extern "C" {

void hle__ZN2nn3hid14InitializeNpadEv() {}
void hle__ZN2nn3hid24SetSupportedNpadStyleSetENS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE(uint32_t styles) {
    if (!(styles & kFullKey)) os_fatal("hid: the game does not accept a full controller (%#x)", styles);
}
void hle__ZN2nn3hid18SetNpadJoyHoldTypeENS0_15NpadJoyHoldTypeE(int) {}
void hle__ZN2nn3hid22SetSupportedNpadIdTypeEPKjm(const uint32_t *, uint64_t) {}
uint32_t hle__ZN2nn3hid15GetNpadStyleSetERKj(const uint32_t *id) { return *id == kFirstPlayer ? kFullKey : 0; }
// main binds the same event to every player. It would be signaled when a controller changes.
void hle__ZN2nn3hid27BindNpadStyleSetUpdateEventERKjPNS_2os15SystemEventTypeENS3_14EventClearModeE(
    const uint32_t *, OsEvent *event, int clear_mode) {
    os_event_init(event, false, clear_mode == 1);
}

void hle__ZN2nn3hid12GetNpadStateEPNS0_16NpadFullKeyStateERKj(NpadState *out, const uint32_t *id) {
    wait_while_paused();  // the main thread, once per frame
    game_menu_update();
    if (auto callback = g_on_frame.load()) callback();
    read_state(out, *id, kFullKey);
}
void hle__ZN2nn3hid12GetNpadStateEPNS0_16NpadJoyDualStateERKj(NpadState *out, const uint32_t *id) {
    read_state(out, *id, 4);
}
void hle__ZN2nn3hid12GetNpadStateEPNS0_17NpadHandheldStateERKj(NpadState *out, const uint32_t *id) {
    read_state(out, *id, 2);
}

// The dialog to choose a controller: it answers at once with the only one there is. main writes
// one field of the arguments (byte 5) and nothing here reads them.
void hle__ZN2nn3hid20ControllerSupportArg10SetDefaultEv(uint8_t *self) { memset(self, 0, 8); }
uint32_t hle__ZN2nn3hid21ShowControllerSupportEPNS0_27ControllerSupportResultInfoERKNS0_20ControllerSupportArgE(
    ControllerSupportResult *out, const void *) {
    *out = {1, kFirstPlayer};
    return 0;
}

int hle__ZN2nn3hid25GetVibrationDeviceHandlesEPNS0_21VibrationDeviceHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE(
    uint32_t *, int, const uint32_t *, uint32_t) {
    LOG_UNAVAILABLE("vibration");
    return 0;
}
void hle__ZN2nn3hid25InitializeVibrationDeviceERKNS0_21VibrationDeviceHandleE() {
    no_motors("InitializeVibrationDevice");
}
void hle__ZN2nn3hid22GetVibrationDeviceInfoEPNS0_19VibrationDeviceInfoERKNS0_21VibrationDeviceHandleE() {
    no_motors("GetVibrationDeviceInfo");
}
void hle__ZN2nn3hid15VibrationTarget24SetVibrationDeviceHandleERKNS0_21VibrationDeviceHandleE() {
    no_motors("SetVibrationDeviceHandle");
}

}  // extern "C"
