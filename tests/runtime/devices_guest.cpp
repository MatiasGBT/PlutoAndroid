// Own program for the controller and the audio output, used the way main uses them.
#include "guest_libc.h"

extern "C" void host_pad(uint64_t buttons, float left_x, float left_y, float right_x, float right_y);

namespace nn {
struct Result { uint32_t value; };
struct TimeSpan { int64_t ns; };
namespace util { template <int N, class T> struct BitFlagSet { uint32_t bits; }; }
namespace os {
struct SystemEventType { alignas(8) char raw[48]; };
struct SystemEvent { SystemEventType event; };
enum class EventClearMode : int {};
struct Tick { int64_t value; };
bool TryWaitSystemEvent(SystemEventType *);
bool TimedWaitSystemEvent(SystemEventType *, TimeSpan);
Tick GetSystemTick();
}
namespace hid {
struct NpadStyleTag; enum class NpadJoyHoldType : long {};
struct NpadFullKeyState { int64_t sample; uint64_t buttons; int32_t sticks[4]; uint32_t attributes; };
struct ControllerSupportResultInfo { uint8_t players; uint32_t selected; };
struct ControllerSupportArg { void SetDefault(); uint8_t raw[0x418]; };
struct VibrationNode { static const TimeSpan DefaultVibrationSampleInterval; };
struct VibrationDeviceHandle { uint32_t value; };
void InitializeNpad();
void SetSupportedNpadStyleSet(util::BitFlagSet<32, NpadStyleTag>);
uint64_t GetNpadStyleSet(const uint32_t &);
void GetNpadState(NpadFullKeyState *, const uint32_t &);
void BindNpadStyleSetUpdateEvent(const uint32_t &, os::SystemEventType *, os::EventClearMode);
Result ShowControllerSupport(ControllerSupportResultInfo *, const ControllerSupportArg &);
int GetVibrationDeviceHandles(VibrationDeviceHandle *, int, const uint32_t &, util::BitFlagSet<32, NpadStyleTag>);
}
namespace audio {
struct AudioOut { char raw[0x168]; };
struct AudioIn { char raw[0x168]; };
struct AudioInInfo { char raw[0x100]; };
struct AudioInParameter { uint32_t rate; uint16_t channels; };
struct AudioOutParameter { uint32_t rate; uint16_t channels; };
struct AudioOutBuffer { char raw[0x28]; };
void InitializeAudioOutParameter(AudioOutParameter *);
Result OpenDefaultAudioOut(AudioOut *, os::SystemEvent *, const AudioOutParameter &);
Result StartAudioOut(AudioOut *);
void StopAudioOut(AudioOut *);
void CloseAudioOut(AudioOut *);
bool AppendAudioOutBuffer(AudioOut *, AudioOutBuffer *);
AudioOutBuffer *GetReleasedAudioOutBuffer(AudioOut *);
void SetAudioOutBufferInfo(AudioOutBuffer *, void *, uint64_t, uint64_t);
void *GetAudioOutBufferDataPointer(const AudioOutBuffer *);
int ListAudioIns(AudioInInfo *, int);
Result OpenAudioIn(AudioIn *, const char *, const AudioInParameter &);
Result StartAudioIn(AudioIn *);
}
}  // namespace nn

EXPORT uint64_t check_controller() {
    Checks check;
    const uint32_t first = 0, second = 1;
    nn::os::SystemEventType changed;
    nn::hid::InitializeNpad();
    nn::hid::SetSupportedNpadStyleSet({7});
    nn::hid::BindNpadStyleSetUpdateEvent(first, &changed, nn::os::EventClearMode{1});
    check(!nn::os::TryWaitSystemEvent(&changed));
    check((nn::hid::GetNpadStyleSet(first) & 7) == 1 && !(nn::hid::GetNpadStyleSet(second) & 7));
    nn::hid::NpadFullKeyState state;
    memset(&state, 0xFF, sizeof state);
    nn::hid::GetNpadState(&state, first);
    int64_t sample = state.sample;
    check(!state.buttons && !state.sticks[0] && !state.sticks[1] && !state.sticks[2] && !state.sticks[3]);
    nn::hid::GetNpadState(&state, first);
    check(state.sample > sample);
    static nn::hid::ControllerSupportArg arg;
    arg.SetDefault();
    nn::hid::ControllerSupportResultInfo info;
    check(!nn::hid::ShowControllerSupport(&info, arg).value && info.players == 1 && info.selected == 0);
    nn::hid::VibrationDeviceHandle motors[2];
    check(nn::hid::GetVibrationDeviceHandles(motors, 2, first, {1}) == 0);
    check(nn::hid::VibrationNode::DefaultVibrationSampleInterval.ns == 5'000'000);
    return check.failed;
}

EXPORT uint64_t check_buttons() {
    Checks check;
    const uint32_t first = 0, second = 1;
    nn::hid::NpadFullKeyState state;
    host_pad(1 << 1 | 1 << 13, 1, -1, 0.5f, 2);
    nn::hid::GetNpadState(&state, first);
    check(state.buttons == (1 << 1 | 1 << 13));
    check(state.sticks[0] == 32767 && state.sticks[1] == -32767);
    check(state.sticks[2] == 16384 && state.sticks[3] == 32767);  // out of range: it stays at the limit
    nn::hid::GetNpadState(&state, second);
    check(!state.buttons && !state.sticks[0]);
    // A press shorter than a frame is seen in one read, and only in one.
    host_pad(0, 0, 0, 0, 0);
    host_pad(1, 0, 0, 0, 0);
    host_pad(0, 0, 0, 0, 0);
    nn::hid::GetNpadState(&state, first);
    check(state.buttons == 1 && !state.sticks[0]);
    nn::hid::GetNpadState(&state, first);
    check(!state.buttons);
    return check.failed;
}

EXPORT uint64_t check_audio_output() {
    using namespace nn::audio;
    Checks check;
    static AudioOut out;
    static nn::os::SystemEvent event;
    static AudioOutBuffer buffers[4];
    static char data[4][3840];  // 20 ms each
    AudioOutParameter parameter;
    InitializeAudioOutParameter(&parameter);
    parameter.rate = 48000, parameter.channels = 2;
    check(!OpenDefaultAudioOut(&out, &event, parameter).value);
    for (int i = 0; i < 4; i++) {
        SetAudioOutBufferInfo(&buffers[i], data[i], sizeof data[i], sizeof data[i]);
        check(AppendAudioOutBuffer(&out, &buffers[i]));
    }
    check(!GetReleasedAudioOutBuffer(&out) && !nn::os::TimedWaitSystemEvent(&event.event, {30'000'000}));
    int64_t start = nn::os::GetSystemTick().value;
    check(!StartAudioOut(&out).value);
    bool in_order = true;
    int done = 0;
    while (done < 20 && nn::os::TimedWaitSystemEvent(&event.event, {1'000'000'000}))
        while (AudioOutBuffer *b = GetReleasedAudioOutBuffer(&out)) {
            in_order &= b == &buffers[done % 4] && GetAudioOutBufferDataPointer(b) == data[done % 4];
            done++;
            AppendAudioOutBuffer(&out, b);
        }
    // 20 buffers are 400 ms, less what Android takes in advance. The upper limit is wide: the
    // emulator can stop for a while.
    int64_t ms = (nn::os::GetSystemTick().value - start) / 19200;
    check(done >= 20 && in_order);
    check(ms >= 300 && ms < 2000);
    StopAudioOut(&out);
    while (GetReleasedAudioOutBuffer(&out)) {}
    nn::os::TryWaitSystemEvent(&event.event);
    check(!nn::os::TimedWaitSystemEvent(&event.event, {50'000'000}));
    CloseAudioOut(&out);
    static AudioInInfo inputs[4];
    static AudioIn in;
    check(ListAudioIns(inputs, 4) == 0 && OpenAudioIn(&in, "", {48000, 1}).value);
    return check.failed;
}

// The barriers keep these calls from becoming jumps, which would leave no trace of the caller.
EXPORT void abort_no_audio_input() {
    static nn::audio::AudioIn in;
    nn::audio::StartAudioIn(&in);
    asm volatile("");
}
EXPORT void abort_closed_audio() {
    static nn::audio::AudioOut out;
    nn::audio::StartAudioOut(&out);
    asm volatile("");
}
