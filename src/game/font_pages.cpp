#include "game/font_pages.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

#include "app/app.h"
#include "menu/fine_letters.h"

using gpu::texturedumper::Image;
using gpu::texturedumper::Lookup;

namespace {

constexpr uint32_t kPalette = 0x0B;  // the console's format of every page, whose side is always the same
constexpr uint32_t kSide = 128;

fine_letters::Page PageOf(const Image& image) { return {image.levels[0].px, int(image.width), int(image.height)}; }

// The pages being drawn, one after the other, and those drawn that were not asked for since
struct Drawing {
    uint32_t finer;
    std::optional<key_cap::Picture> done;
};
std::mutex g_lock;
std::condition_variable g_wake;
std::map<uint64_t, Drawing> g_drawings;
struct Job {
    uint64_t key;
    Image page;
    uint32_t finer;
};
std::deque<Job> g_jobs;

void Work() {
    for (;;) {
        std::unique_lock lock(g_lock);
        g_wake.wait(lock, [] { return !g_jobs.empty(); });
        Job job = std::move(g_jobs.front());
        g_jobs.pop_front();
        lock.unlock();
        const int n = int(job.finer);
        key_cap::Picture picture{int(job.page.width) * n, int(job.page.height) * n,
                                 fine_letters::Redraw(PageOf(job.page), n)};
        lock.lock();
        auto drawing = g_drawings.find(job.key);
        if (drawing != g_drawings.end() && drawing->second.finer == job.finer)
            drawing->second.done = std::move(picture);
    }
}

bool Redrawn(uint64_t key, const Image& page, uint32_t finer, key_cap::Picture& out) {
    static std::once_flag started;
    std::call_once(started, [] { std::thread(Work).detach(); });
    std::lock_guard lock(g_lock);
    auto [drawing, first] = g_drawings.try_emplace(key, finer);
    if (first || drawing->second.finer != finer) {
        drawing->second = {finer, std::nullopt};
        g_jobs.push_back({key, page, finer});
        g_wake.notify_one();
        return false;
    }
    if (!drawing->second.done) return false;
    out = std::move(*drawing->second.done);
    g_drawings.erase(drawing);
    return true;
}

key_cap::Picture Blurred(const Image& page, uint32_t finer) {
    const int w = int(page.width), h = int(page.height), n = int(finer);
    key_cap::Picture out{w * n, h * n, std::vector<uint32_t>(size_t(w * n) * size_t(h * n))};
    const uint8_t* px = page.levels[0].px.data();
    const size_t pitch = page.levels[0].pitch;
    for (int y = 0; y < h * n; y++) {
        float at_y = std::clamp((float(y) + 0.5f) / float(n) - 0.5f, 0.0f, float(h - 1));
        int y0 = int(at_y), y1 = std::min(y0 + 1, h - 1);
        for (int x = 0; x < w * n; x++) {
            float at_x = std::clamp((float(x) + 0.5f) / float(n) - 0.5f, 0.0f, float(w - 1));
            int x0 = int(at_x), x1 = std::min(x0 + 1, w - 1);
            uint32_t color = 0;
            for (size_t c = 0; c < 4; c++) {
                auto get = [&](int gx, int gy) { return float(px[size_t(gy) * pitch + size_t(gx) * 4 + c]); };
                float above = std::lerp(get(x0, y0), get(x1, y0), at_x - float(x0));
                float below = std::lerp(get(x0, y1), get(x1, y1), at_x - float(x0));
                color |= uint32_t(std::lerp(above, below, at_y - float(y0)) + 0.5f) << (8 * c);
            }
            out.pixels[size_t(y) * size_t(out.w) + size_t(x)] = color;
        }
    }
    return out;
}

}  // namespace

namespace font_pages {

bool Wants(const gpu::TextureDesc& d) {
    return fine_letters::g_on && d.format == kPalette && d.width == kSide && d.height == kSide;
}

uint32_t Finer() {
    constexpr uint32_t kGuestHeight = 480;
    return uint32_t(std::clamp(std::ceil(app::RenderScale(kGuestHeight)), 2.0f, 6.0f));
}

bool Enlarge(uint64_t key, const Image& page, uint32_t finer, key_cap::Picture& out) {
    if (fine_letters::g_on && fine_letters::IsLetters(PageOf(page))) return Redrawn(key, page, finer, out);
    out = Blurred(page, finer);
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

Lookup Make(uint64_t key, Image& image) {
    key_cap::Picture picture;
    if (!fine_letters::IsLetters(PageOf(image))) return Lookup::None;
    if (!Redrawn(key, image, Finer(), picture)) return Lookup::Loading;
    Keep(image, std::move(picture));
    return Lookup::Ready;
}

}  // namespace font_pages
