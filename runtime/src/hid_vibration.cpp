// nn::hid: vibration nodes. main keeps them in static storage and only hands their addresses
// back to other imports, so their contents are private to the runtime.
#include <string.h>

// Sizes: distance between consecutive objects in main.
#define NODE(NAME, SIZE)                                                                \
    extern "C" void hle__ZN2nn3hid##NAME##C1Ev(void *self) { memset(self, 0, SIZE); } \
    extern "C" void hle__ZN2nn3hid##NAME##D1Ev(void *) {}

NODE(15VibrationPlayer, 0xC0)
NODE(15VibrationWriter, 0x40)
NODE(14VibrationMixer, 0x40)
NODE(15VibrationTarget, 0x48)
NODE(23VibrationNodeConnection, 0x38)

// The nodes form a graph that would end in a motor. There is none, so nothing flows through it.
extern "C" {
void hle__ZN2nn3hid14VibrationMixer10SetMixModeENS0_16VibrationMixModeE(void *, int) {}
bool hle__ZN2nn3hid23VibrationNodeConnection7ConnectEPNS0_13VibrationNodeES3_(void *, void *, void *) { return true; }
void hle__ZN2nn3hid15VibrationWriter5WriteERKNS0_14VibrationValueE(void *, const void *) {}
void hle__ZN2nn3hid13VibrationNode6UpdateEv() {}
// Period of the timer that calls Update, in nanoseconds.
extern const int64_t hle__ZN2nn3hid13VibrationNode30DefaultVibrationSampleIntervalE;
const int64_t hle__ZN2nn3hid13VibrationNode30DefaultVibrationSampleIntervalE = 5'000'000;
}
