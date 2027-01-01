// nn::audio: an output that plays through AAudio. If there is none, it takes each buffer for as
// long as it would sound, and discards it. There is no input.
#include <aaudio/AAudio.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thread>
#include <vector>

#include "os_sync.h"
#include "pause.h"
#include "unavailable.h"

namespace {

// main reserves 0x28 bytes for each one and only uses it through these functions.
struct Buffer {
    void *data;
    uint64_t capacity, size;  // bytes
    uint64_t reserved[2];
};
static_assert(sizeof(Buffer) == 0x28);

struct Parameter {
    uint32_t sample_rate;  // 0: the default one
    uint16_t channels, reserved;
};

constexpr uint32_t kSampleRate = 48000;
constexpr int kSampleBytes = 2;  // PCM of 16 bits, which is what main writes

// Android asks for the samples from a thread of its own, with a high priority. It only gives its
// fast path, with short bursts, to those that work this way instead of writing to it.
class Output {
public:
    Output(OsEvent *event, int rate, int channels)
        : event_(event), rate_(rate), channels_(channels), frame_(channels * kSampleBytes) {
        // To check the sound without hearing it.
        if (const char *path = getenv("RECOMP_AUDIO_DUMP")) dump_ = fopen(path, "wb");
        thread_ = std::thread([this] { run(); });
    }
    ~Output() {
        {
            std::lock_guard lock(mutex_);
            closing_ = true;
        }
        changed_.notify_all();
        thread_.join();
        if (dump_) fclose(dump_);
    }
    // Once it returns from stopping, no more buffers are released.
    void start(bool playing) {
        std::lock_guard lock(mutex_);
        playing_ = playing;
        changed_.notify_all();
    }
    void append(Buffer *buffer) {
        std::lock_guard lock(mutex_);
        pending_.push_back(buffer);
    }
    Buffer *take_released() {
        std::lock_guard lock(mutex_);
        if (released_.empty()) return nullptr;
        Buffer *buffer = released_.front();
        released_.pop_front();
        return buffer;
    }

private:
    // Takes that many frames from the buffers, and fills with silence what is missing.
    void take(char *out, int frames) {
        std::lock_guard lock(mutex_);
        size_t wanted = size_t(frames) * frame_, given = 0;
        while (playing_ && !game_paused() && given < wanted && !pending_.empty()) {
            Buffer *buffer = pending_.front();
            size_t part = std::min<size_t>(wanted - given, buffer->size - done_);
            memcpy(out + given, static_cast<char *>(buffer->data) + done_, part);
            given += part, done_ += part;
            if (done_ < buffer->size) break;
            done_ = 0;
            pending_.pop_front();
            released_.push_back(buffer);
            os_event_signal(event_);
        }
        memset(out + given, 0, wanted - given);
        if (given) heard_ = true;
        if (playing_ && heard_ && given < wanted && !game_paused()) gaps_++;
        if (dump_ && playing_) fwrite(out, 1, wanted, dump_);
    }

    static aaudio_data_callback_result_t on_data(AAudioStream *, void *self, void *out, int32_t frames) {
        static_cast<Output *>(self)->take(static_cast<char *>(out), frames);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    // It happens when headphones are plugged or unplugged. The stream cannot be closed from here.
    static void on_error(AAudioStream *, void *self, aaudio_result_t error) {
        auto *output = static_cast<Output *>(self);
        recomp_log("audio: the output was lost (%s)", AAudio_convertResultToText(error));
        std::lock_guard lock(output->mutex_);
        output->lost_ = true;
        output->changed_.notify_all();
    }

    AAudioStream *open() {
        AAudioStreamBuilder *builder;
        if (AAudio_createStreamBuilder(&builder)) return nullptr;
        AAudioStreamBuilder_setSampleRate(builder, rate_);
        AAudioStreamBuilder_setChannelCount(builder, channels_);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setDataCallback(builder, on_data, this);
        AAudioStreamBuilder_setErrorCallback(builder, on_error, this);
        AAudioStream *stream = nullptr;
        aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &stream);
        AAudioStreamBuilder_delete(builder);
        if (!result && (result = AAudioStream_requestStart(stream))) AAudioStream_close(stream);
        if (result) {
            if (!failed_) recomp_log("audio: no output (%s), the sound is discarded", AAudio_convertResultToText(result));
            failed_ = true;
            return nullptr;
        }
        failed_ = false, underruns_ = 0;
        burst_ = std::max(AAudioStream_getFramesPerBurst(stream), 1);
        // 15 ms, in whole bursts, and at least two of them. It grows if it turns out to be too little.
        int bursts = std::max((rate_ * 15 / 1000 + burst_ - 1) / burst_, 2);
        size_ = AAudioStream_setBufferSizeInFrames(stream, bursts * burst_);
        recomp_log("audio: playing, bursts of %d frames, buffer of %d out of %d", burst_, size_,
                   AAudioStream_getBufferCapacityInFrames(stream));
        return stream;
    }

    void watch(AAudioStream *stream) {
        int underruns = AAudioStream_getXRunCount(stream), gaps = gaps_;
        if (underruns > underruns_) {
            size_ = std::max(size_, AAudioStream_setBufferSizeInFrames(stream, size_ + burst_));
            recomp_log("audio: %d underruns, buffer of %d frames", underruns, size_);
            underruns_ = underruns;
        }
        if (gaps > gaps_seen_) recomp_log("audio: the game was late %d times", gaps);
        gaps_seen_ = gaps;
    }

    // Opens the stream, watches it, and takes its place when there is none.
    void run() {
        constexpr int64_t kRetry = 1'000'000'000;  // ns
        using std::chrono::milliseconds;
        AAudioStream *stream = nullptr;
        std::vector<char> discarded(rate_ / 100 * frame_);  // 10 ms
        int64_t retry = 0, next = 0;
        std::unique_lock lock(mutex_);
        while (!closing_) {
            bool wanted = playing_, playing = wanted && !game_paused(), lost = lost_;
            lost_ = false;
            lock.unlock();
            if (stream && (lost || !playing)) {
                AAudioStream_close(stream);  // waits for its thread, which takes the mutex
                stream = nullptr, retry = next = 0;
            }
            if (playing && !stream && monotonic_ns() >= retry) stream = open(), retry = monotonic_ns() + kRetry;
            if (stream) {
                watch(stream);
            } else if (playing) {
                int64_t now = monotonic_ns();
                // After a gap it starts again from now, without making up for the lost time.
                if (next < now - 100'000'000) next = now;
                next += 10'000'000;
                std::this_thread::sleep_for(std::chrono::nanoseconds(std::max<int64_t>(next - now, 0)));
                take(discarded.data(), rate_ / 100);
            }
            lock.lock();
            auto news = [&] { return closing_ || lost_ || playing_ != wanted; };
            if (stream) changed_.wait_for(lock, milliseconds(500), news);
            else if (wanted && !playing) changed_.wait_for(lock, milliseconds(100), news);  // paused
            else if (!playing) changed_.wait(lock, news);
        }
        lock.unlock();
        if (stream) AAudioStream_close(stream);
    }

    OsEvent *event_;
    int rate_, channels_, frame_;  // frame_: bytes
    FILE *dump_ = nullptr;

    std::mutex mutex_;  // for what follows
    std::condition_variable changed_;
    std::deque<Buffer *> pending_, released_;
    size_t done_ = 0;  // bytes already taken from the first buffer
    bool playing_ = false, closing_ = false, lost_ = false, heard_ = false;
    std::atomic<int> gaps_{0};  // times there was not enough to play

    bool failed_ = false;  // only its thread, like the rest
    int burst_ = 0, size_ = 0, underruns_ = 0, gaps_seen_ = 0;
    std::thread thread_;
};

// main reserves 0x168 bytes, zeroed, for the object.
struct AudioOut { Output *output; };

Output *opened(AudioOut *self, const char *name) {
    if (!self->output) os_fatal("audio: %s on an output that is not open", name);
    return self->output;
}

[[noreturn]] void no_input(const char *name) { os_fatal("audio: %s, and there is no audio input", name); }

}  // namespace

extern "C" {

void hle__ZN2nn5audio27InitializeAudioOutParameterEPNS0_17AudioOutParameterE(Parameter *p) { *p = {}; }

uint32_t hle__ZN2nn5audio19OpenDefaultAudioOutEPNS0_8AudioOutEPNS_2os11SystemEventERKNS0_17AudioOutParameterE(
    AudioOut *self, OsEvent *event, const Parameter *parameter) {
    uint32_t rate = parameter->sample_rate ? parameter->sample_rate : kSampleRate;
    int channels = parameter->channels ? parameter->channels : 2;
    recomp_log("audio: output of %u Hz, %d channels", rate, channels);
    os_event_init(event, false, true);
    self->output = new Output(event, rate, channels);
    return 0;
}
uint32_t hle__ZN2nn5audio13StartAudioOutEPNS0_8AudioOutE(AudioOut *self) {
    opened(self, "StartAudioOut")->start(true);
    return 0;
}
void hle__ZN2nn5audio12StopAudioOutEPNS0_8AudioOutE(AudioOut *self) { opened(self, "StopAudioOut")->start(false); }
void hle__ZN2nn5audio13CloseAudioOutEPNS0_8AudioOutE(AudioOut *self) {
    delete opened(self, "CloseAudioOut");
    self->output = nullptr;
}
bool hle__ZN2nn5audio20AppendAudioOutBufferEPNS0_8AudioOutEPNS0_14AudioOutBufferE(AudioOut *self, Buffer *buffer) {
    opened(self, "AppendAudioOutBuffer")->append(buffer);
    return true;
}
Buffer *hle__ZN2nn5audio25GetReleasedAudioOutBufferEPNS0_8AudioOutE(AudioOut *self) {
    return opened(self, "GetReleasedAudioOutBuffer")->take_released();
}
void hle__ZN2nn5audio21SetAudioOutBufferInfoEPNS0_14AudioOutBufferEPvmm(Buffer *buffer, void *data, uint64_t capacity,
                                                                         uint64_t size) {
    *buffer = {data, capacity, size, {}};
}
void *hle__ZN2nn5audio28GetAudioOutBufferDataPointerEPKNS0_14AudioOutBufferE(const Buffer *buffer) { return buffer->data; }

int hle__ZN2nn5audio12ListAudioInsEPNS0_11AudioInInfoEi(void *, int) { return 0; }
void hle__ZN2nn5audio26InitializeAudioInParameterEPNS0_16AudioInParameterE(Parameter *p) { *p = {}; }
#define NO_INPUT(NAME, READABLE) void hle_##NAME() { no_input(READABLE); }
NO_INPUT(_ZN2nn5audio11StopAudioInEPNS0_7AudioInE, "StopAudioIn")
NO_INPUT(_ZN2nn5audio12CloseAudioInEPNS0_7AudioInE, "CloseAudioIn")
NO_INPUT(_ZN2nn5audio12StartAudioInEPNS0_7AudioInE, "StartAudioIn")
NO_INPUT(_ZN2nn5audio19AppendAudioInBufferEPNS0_7AudioInEPNS0_13AudioInBufferE, "AppendAudioInBuffer")
NO_INPUT(_ZN2nn5audio20GetAudioInSampleRateEPKNS0_7AudioInE, "GetAudioInSampleRate")
NO_INPUT(_ZN2nn5audio20SetAudioInBufferInfoEPNS0_13AudioInBufferEPvmm, "SetAudioInBufferInfo")
NO_INPUT(_ZN2nn5audio22GetAudioInChannelCountEPKNS0_7AudioInE, "GetAudioInChannelCount")
NO_INPUT(_ZN2nn5audio22GetAudioInSampleFormatEPKNS0_7AudioInE, "GetAudioInSampleFormat")
NO_INPUT(_ZN2nn5audio24GetReleasedAudioInBufferEPNS0_7AudioInE, "GetReleasedAudioInBuffer")
NO_INPUT(_ZN2nn5audio27GetAudioInBufferDataPointerEPKNS0_13AudioInBufferE, "GetAudioInBufferDataPointer")

}  // extern "C"

UNAVAILABLE(_ZN2nn5audio11OpenAudioInEPNS0_7AudioInEPKcRKNS0_16AudioInParameterE, "audio::OpenAudioIn")
