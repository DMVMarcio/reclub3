#include "game/redrawing.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

#include "app/app.h"

using gpu::texturedumper::Image;

namespace redrawing {

namespace {

constexpr int kThreads = 3;  // a menu brings up to some thirty pictures at once

// the pictures being drawn, and those drawn that were not asked for since
struct Drawing {
    uint32_t finer;
    std::optional<key_cap::Picture> done;
};
struct Job {
    uint64_t key;
    Image page;
    uint32_t finer;
    Draw draw;
    std::vector<planes::Box> parts;
};
std::mutex g_lock;
std::condition_variable g_wake;
std::map<uint64_t, Drawing> g_drawings;
std::deque<Job> g_jobs;

void Work() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);  // the game goes first
    for (;;) {
        std::unique_lock lock(g_lock);
        g_wake.wait(lock, [] { return !g_jobs.empty(); });
        Job job = std::move(g_jobs.front());
        g_jobs.pop_front();
        lock.unlock();
        const int w = int(job.page.width), h = int(job.page.height), n = int(job.finer);
        key_cap::Picture picture{w * n, h * n, job.draw({job.page.levels[0].px, w, h, job.parts}, n)};
        lock.lock();
        auto drawing = g_drawings.find(job.key);
        if (drawing != g_drawings.end() && drawing->second.finer == job.finer)
            drawing->second.done = std::move(picture);
    }
}

}  // namespace

uint32_t Finer() {
    constexpr uint32_t kGuestHeight = 480;
    return uint32_t(std::clamp(std::ceil(app::RenderScale(kGuestHeight)), 2.0f, 6.0f));
}

bool Done(uint64_t key, const Image& page, uint32_t finer, Draw draw, key_cap::Picture& out,
          const std::vector<planes::Box>& parts) {
    static std::once_flag started;
    std::call_once(started, [] {
        for (int i = 0; i < kThreads; i++) std::thread(Work).detach();
    });
    std::lock_guard lock(g_lock);
    auto [drawing, first] = g_drawings.try_emplace(key, finer);
    if (first || drawing->second.finer != finer) {
        drawing->second = {finer, std::nullopt};
        g_jobs.push_back({key, page, finer, draw, parts});
        g_wake.notify_one();
        return false;
    }
    if (!drawing->second.done) return false;
    out = std::move(*drawing->second.done);
    g_drawings.erase(drawing);
    return true;
}

void Keep(Image& image, key_cap::Picture&& picture) {
    image.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    image.width = uint32_t(picture.w), image.height = uint32_t(picture.h);
    const auto* bytes = reinterpret_cast<const uint8_t*>(picture.pixels.data());
    image.levels.resize(1);
    image.levels[0].pitch = image.width * 4;
    image.levels[0].px.assign(bytes, bytes + picture.pixels.size() * 4);
}

}  // namespace redrawing
