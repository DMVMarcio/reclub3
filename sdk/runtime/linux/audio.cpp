// mixer output through SDL3 (PipeWire, PulseAudio, ALSA), in the place of audio/xaudio2.cpp. A thread keeps its stream a
// little ahead of the device, refilled at the rate it plays, so the title's changes are heard in even steps
#include "audio/audio.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

#include "audio/downmix.h"
#include "audio/sub_filter.h"
#include "core/log.h"

namespace audio {

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kFrames = 32;  // a step, the console's own
constexpr uint32_t kTenMs = kRate / 100;
constexpr uint32_t kMostAhead = 10 * kTenMs;
constexpr uint32_t kSub = 3;
constexpr auto kSettle = std::chrono::minutes(2);

std::atomic<bool> g_surround{false}, g_mono{false}, g_mode_changed{false}, g_paused{false};
std::atomic<uint32_t> g_mode{kOutputAuto};

struct Output {
    SDL_AudioStream* stream = nullptr;
    uint32_t channels = 2;
    uint32_t device_frames = kTenMs;  // it takes so many at once
};

Output Open() {
    Output out;
    SDL_AudioSpec device{};
    int frames = 0;
    bool known = SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, &frames);
    uint32_t mode = g_mode;
    bool speakers = known && device.channels >= 6;
    g_surround = mode == kOutputSurround || (mode == kOutputAuto && speakers);
    g_mono = mode == kOutputMono;
    // a 5.1 mix on a device without 5.1 speakers is mixed down as well. SDL has the bins' order
    out.channels = g_surround && speakers ? kChannels : 2;
    SDL_AudioSpec spec{SDL_AUDIO_F32, int(out.channels), int(kRate)};
    out.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!out.stream) return out;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(out.stream), &device, &frames) && frames > 0)
        out.device_frames = uint32_t(int64_t(frames) * kRate / std::max(device.freq, 1));
    LOGR("audio: %s output through %s, %d device channels, %u ms at a time", g_mono ? "mono" : g_surround ? "5.1" : "stereo",
         SDL_GetCurrentAudioDriver(), device.channels, out.device_frames * 1000 / kRate);
    return out;
}

// with no device the mix still runs at its rate, so the title's sounds play out and end
void RenderUnheard(const std::function<void(float*, uint32_t)>& render) {
    std::vector<float> step(kFrames * kChannels);
    auto start = Clock::now();
    for (uint32_t done = 0; done < kRate; done += kFrames) {
        render(step.data(), kFrames);
        std::this_thread::sleep_until(start + std::chrono::microseconds(uint64_t(done) * 1000000 / kRate));
    }
}

void Pump(const Output& out, const std::function<void(float*, uint32_t)>& render) {
    SubFilter sub_filter;
    float step[kFrames * kChannels];
    auto queued = [&] { return uint32_t(std::max(SDL_GetAudioStreamQueued(out.stream), 0)) / uint32_t(out.channels * sizeof(float)); };
    auto mix = [&](uint32_t waiting) {
        g_queue_ms = waiting * 1000 / kRate;
        render(step, kFrames);
        float* to = step;
        for (float* s = step; s < step + kFrames * kChannels; s += kChannels) {
            s[kSub] = CutAtFullScale(sub_filter.Run(s[kSub]));
            if (out.channels == kChannels) continue;
            FrontPair front = Downmix(s, g_mono);
            *to++ = front.left;
            *to++ = front.right;
        }
        SDL_PutAudioStreamData(out.stream, step, int(kFrames * out.channels * sizeof(float)));
    };
    uint32_t ahead = std::min(std::max(kTenMs, out.device_frames / 2), kMostAhead);  // left after the device took its part
    uint32_t least = ahead;
    while (queued() < ahead + out.device_frames) mix(queued());
    SDL_ResumeAudioStreamDevice(out.stream);
    Clock::time_point last_pass = Clock::now(), changed = last_pass;
    uint32_t before = queued();
    bool stopped = false, full = false;
    while (!g_mode_changed.exchange(false)) {
        if (g_paused != stopped) {
            stopped = !stopped;
            if (stopped) SDL_PauseAudioStreamDevice(out.stream);
            else SDL_ResumeAudioStreamDevice(out.stream);
        }
        if (stopped) {
            SDL_Delay(10);
            last_pass = Clock::now();
            continue;
        }
        uint32_t now = queued();
        if (now < before) {
            last_pass = Clock::now();
            least = std::min(least, now);
        }
        before = now;
        if (now >= ahead) full = true;
        bool ran_dry = full && !now;
        if (ran_dry) {
            g_starved++;
            full = false;
        }
        // a starved stream crackles: queue 10 ms more each time, drop what went unused for a while
        bool starved = ran_dry && ahead < kMostAhead;
        if (starved) {
            ahead += kTenMs;
            LOGR("audio: output starved, queueing %u ms", ahead * 1000 / kRate);
        }
        if (starved || last_pass - changed > kSettle) {
            if (!starved && least > kTenMs) ahead -= (least - 1) / kTenMs * kTenMs;
            ahead = std::max(ahead, kTenMs);
            least = ahead;
            changed = last_pass;
        }
        auto since = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - last_pass).count();
        uint32_t wanted = ahead + uint32_t(std::min<int64_t>(since * kRate / 1000000, out.device_frames));
        if (now + kFrames <= wanted) {
            mix(now);
            before = queued();
        } else {
            SDL_Delay(1);
        }
    }
}

}  // namespace

bool IsSurround() { return g_surround; }
bool IsMono() { return g_mono; }

void SetOutputMode(uint32_t mode) {
    if (g_mode.exchange(mode) != mode) g_mode_changed = true;
}

void SetPaused(bool paused) { g_paused = paused; }

void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::promise<void> opened;
    std::future<void> known = opened.get_future();
    std::thread([render, opened = std::move(opened)]() mutable {
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "480");
        bool ready = SDL_InitSubSystem(SDL_INIT_AUDIO);
        Output out;
        if (ready) out = Open();
        opened.set_value();
        if (!out.stream) LOGE("audio: no sound: %s", SDL_GetError());
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
        for (;;) {
            // SDL moves the stream to another device by itself when one goes
            if (out.stream) Pump(out, render);
            else RenderUnheard(render);
            if (out.stream) SDL_DestroyAudioStream(out.stream);
            if (ready) out = Open();
        }
    }).detach();
    known.wait();
}

}  // namespace audio
