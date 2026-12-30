#pragma once
// Where a frame's time goes, for a title that shows it: each thread is always in one part of the frame, a number the
// title gives meaning to, and its time is added to that part. Off, it only remembers the part
#include <atomic>
#include <chrono>
#include <cstdint>

namespace cost {

enum Place : uint8_t { kTitle, kRenderer, kCard, kPlaces };  // the title's thread, the renderer's, the GPU

constexpr uint8_t kRest = 0, kWaits = 1, kShown = 2;  // of the runtime: the rest, waiting, the picture put on the window
constexpr uint8_t kFirstFree = 3, kParts = 64;        // the title's own

inline std::atomic<bool> g_on{false};
inline std::atomic<uint64_t> g_ns[kPlaces][kParts]{};
inline std::atomic<uint32_t> g_frames[kPlaces]{};

// goes on in another part; returns the one before
inline uint8_t Turn(Place place, uint8_t part) {
    using Clock = std::chrono::steady_clock;
    struct Thread {
        Clock::time_point since{};
        uint8_t part = kRest;
    };
    static thread_local Thread t[kPlaces];
    Thread& now = t[place];
    const uint8_t before = now.part;
    now.part = part;
    if (!g_on.load(std::memory_order_relaxed)) {
        now.since = {};
        return before;
    }
    const auto at = Clock::now();
    if (now.since != Clock::time_point{})
        g_ns[place][before] += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(at - now.since).count());
    now.since = at;
    return before;
}

class Scope {
public:
    Scope(Place place, uint8_t part) : place_(place), before_(Turn(place, part)) {}
    ~Scope() { Turn(place_, before_); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    Place place_;
    uint8_t before_;
};

inline void EndFrame(Place place) {
    Scope same(place, kRest);
    if (g_on.load(std::memory_order_relaxed)) g_frames[place]++;
}

// milliseconds a frame took in each part since the last time it was asked; false without a whole frame
inline bool Take(Place place, float (&ms)[kParts]) {
    const uint32_t frames = g_frames[place].exchange(0);
    for (uint32_t i = 0; i < kParts; i++) {
        const uint64_t ns = g_ns[place][i].exchange(0);
        ms[i] = frames ? float(double(ns) / 1e6 / frames) : 0;
    }
    return frames != 0;
}

}  // namespace cost
