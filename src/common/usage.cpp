#include "common/usage.h"

#include <chrono>
#include <mutex>
#include <thread>

#include "common/usage_source.h"

namespace usage {

namespace {

using Clock = std::chrono::steady_clock;

struct State {
    std::mutex lock;
    Reading last;
    Clock::time_point asked;
    bool running = false;
};
State g;

void Watch() {
    constexpr auto kEvery = std::chrono::seconds(1), kForgotten = std::chrono::seconds(5);
    Reading now;
    const std::unique_ptr<Source> source = MakeSource(now);
    for (;;) {
        source->Memory(now);
        {
            std::lock_guard lock(g.lock);
            g.last = now;
            if (Clock::now() - g.asked > kForgotten) {
                g.running = false;
                return;
            }
        }
        std::this_thread::sleep_for(kEvery);
        source->Loads(now);
    }
}

}  // namespace

Reading Get() {
    std::lock_guard lock(g.lock);
    g.asked = Clock::now();
    if (!g.running) {
        g.running = true;
        std::thread(Watch).detach();
    }
    return g.last;
}

}  // namespace usage
