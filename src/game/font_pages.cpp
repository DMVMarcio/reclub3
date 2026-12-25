#include "game/font_pages.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "game/letter_boxes.h"
#include "game/redrawing.h"
#include "menu/fine_letters.h"

using gpu::texturedumper::Image;
using gpu::texturedumper::Lookup;

namespace {

constexpr uint32_t kPalette = 0x0B;  // the console's format of every page, whose side is always the same
constexpr uint32_t kSide = 128;

// of the letters on each page, by its name: the renderer's thread only
std::unordered_map<uint64_t, std::vector<planes::Box>> g_boxes;

planes::Page PageOf(const Image& image) { return {image.levels[0].px, int(image.width), int(image.height)}; }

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

bool Wants(uint64_t key, const gpu::TextureDesc& d) {
    if (!fine_letters::g_on || d.format != kPalette || d.width != kSide || d.height != kSide) return false;
    if (std::vector<planes::Box> boxes = letter_boxes::Of(d.data); !boxes.empty()) g_boxes[key] = std::move(boxes);
    return true;
}

bool Enlarge(uint64_t key, const Image& page, uint32_t finer, key_cap::Picture& out) {
    // another picture than the whole page, which is asked for when the setting changes
    constexpr uint64_t kWithoutSigns = 1;
    if (fine_letters::g_on && fine_letters::IsLetters(PageOf(page)))
        return redrawing::Done(key ^ kWithoutSigns, page, finer, fine_letters::Redraw, out, g_boxes[key]);
    out = Blurred(page, finer);
    return true;
}

Lookup Make(uint64_t key, Image& image) {
    key_cap::Picture picture;
    if (!fine_letters::IsLetters(PageOf(image))) return Lookup::None;
    if (!redrawing::Done(key, image, redrawing::Finer(), fine_letters::Redraw, picture, g_boxes[key]))
        return Lookup::Loading;
    redrawing::Keep(image, std::move(picture));
    return Lookup::Ready;
}

}  // namespace font_pages
