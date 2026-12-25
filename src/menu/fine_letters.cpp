#include "menu/fine_letters.h"

#include <algorithm>
#include <cmath>

using namespace planes;

namespace fine_letters {

namespace {

constexpr int kSteps = 5;              // more change nothing that shows
constexpr float kRound = 0.36f;        // how much each step smooths, in the page's pixels
constexpr float kLastRound = 0.2f;     // and the last
constexpr float kSteep = 2.2f;         // how much each step sharpens
constexpr float kLastSteep = 0.5f;     // a soft edge of two of the larger pixels, as some texts are drawn smaller
constexpr float kMostColoured = 0.4f;  // of what shows on a page; the buttons on one take a third
constexpr int kApart = 2;              // clear pixels around a letter drawn by itself, as far as the steps reach

void Sharpen(Plane& p, float steep) {
    for (float& v : p.at) v = std::clamp((v - 0.5f) * steep + 0.5f, 0.0f, 1.0f);
}

// Sharp edges whose coverage of the page's own pixels is still what the page says: sharpened a little at a time, with
// what that got wrong put right after each step
Plane Shapes(const Plane& covered, int finer) {
    const auto n = float(finer);
    Plane fine = Enlarge(covered, finer, Curve);
    for (int step = 0; step < kSteps; step++) {
        Smooth(fine, kRound * n);
        Sharpen(fine, kSteep);
        PutRight(fine, covered, finer);
    }
    Smooth(fine, kLastRound * n);
    Sharpen(fine, kLastSteep * n);
    return fine;
}

const uint8_t* At(const Page& page, int x, int y) { return &page.pixels[(size_t(y) * size_t(page.w) + size_t(x)) * 4]; }

// The colour of the letter itself: at its edges the menus' font is mixed with black
const uint8_t* Inside(const Page& page, int x, int y) {
    constexpr int kReach = 2, kWhole = 240;
    const uint8_t* best = At(page, x, y);
    if (best[3] >= kWhole) return best;
    int nearest = 0;
    for (int dy = -kReach; dy <= kReach; dy++)
        for (int dx = -kReach; dx <= kReach; dx++) {
            int to_x = x + dx, to_y = y + dy, away = dx * dx + dy * dy;
            if (to_x < 0 || to_y < 0 || to_x >= page.w || to_y >= page.h) continue;
            const uint8_t* other = At(page, to_x, to_y);
            int more = std::min(int(other[3]), kWhole) - std::min(int(best[3]), kWhole);
            if (more > 0 || (more == 0 && away < nearest)) best = other, nearest = away;
        }
    return best;
}

std::vector<uint32_t> RedrawWhole(const Page& page, int finer, float whole) {
    Plane covered(page.w, page.h);
    for (size_t i = 0; i < covered.at.size(); i++) covered.at[i] = float(page.pixels[i * 4 + 3]) / 255;
    std::vector<uint32_t> out(covered.at.size() * size_t(finer) * size_t(finer));
    for (float& v : covered.at) v /= whole;
    const Plane shape = Shapes(covered, finer);
    std::vector<const uint8_t*> inside(covered.at.size());
    for (int y = 0; y < page.h; y++)
        for (int x = 0; x < page.w; x++) inside[size_t(y) * size_t(page.w) + size_t(x)] = Inside(page, x, y);
    for (int y = 0; y < shape.h; y++) {
        float at_y = std::clamp(Middle(y, finer), 0.0f, float(page.h - 1));
        int top = int(at_y), below = std::min(top + 1, page.h - 1);
        for (int x = 0; x < shape.w; x++) {
            size_t to = size_t(y) * size_t(shape.w) + size_t(x);
            auto alpha = uint32_t(shape.at[to] * whole * 255 + 0.5f);
            float at_x = std::clamp(Middle(x, finer), 0.0f, float(page.w - 1));
            int left = int(at_x), right = std::min(left + 1, page.w - 1);
            auto of = [&](int px, int py) { return inside[size_t(py) * size_t(page.w) + size_t(px)]; };
            const uint8_t *a = of(left, top), *b = of(right, top), *c = of(left, below), *d = of(right, below);
            uint32_t color = alpha << 24;
            for (int i = 0; i < 3; i++)
                color |=
                    uint32_t(std::lerp(std::lerp(float(a[i]), float(b[i]), at_x - float(left)),
                                       std::lerp(float(c[i]), float(d[i]), at_x - float(left)), at_y - float(top)) +
                             0.5f)
                    << (8 * i);
            out[to] = color;
        }
    }
    return out;
}

std::vector<uint32_t> Blank(const Page& page, int finer) {
    return std::vector<uint32_t>(size_t(page.w * finer) * size_t(page.h * finer));
}

}  // namespace

bool IsLetters(const Page& page) {
    size_t shown = 0, coloured = 0, bright = 0;
    for (size_t i = 0; i + 3 < page.pixels.size(); i += 4) {
        const uint8_t* p = &page.pixels[i];
        const int a = p[3];
        // of 4 bits, written as 8 in one of two ways
        if (a % 17 && a != (a * 2 + 32) / 33 * 33 / 2) return false;
        if (!a) continue;
        auto [low, high] = std::minmax({p[0], p[1], p[2]});
        shown++;
        coloured += high - low > 40;
        bright += low > 128;
    }
    return bright && float(coloured) < float(shown) * kMostColoured;
}

std::vector<uint32_t> Redraw(const Page& page, int finer) {
    // some are see-through even in their middle, and stay so
    uint8_t most = 0;
    for (size_t i = 3; i < page.pixels.size(); i += 4) most = std::max(most, page.pixels[i]);
    const float whole = float(most) / 255;
    if (page.parts.empty()) return most ? RedrawWhole(page, finer, whole) : Blank(page, finer);
    std::vector<uint32_t> out = Blank(page, finer);
    if (!most) return out;
    auto inside = [&](const Box& b) {
        return b.w > 0 && b.h > 0 && b.x >= 0 && b.y >= 0 && b.x + b.w <= page.w && b.y + b.h <= page.h;
    };
    std::vector<bool> taken(size_t(page.w) * size_t(page.h));
    for (const Box& box : page.parts)
        if (inside(box))
            for (int y = box.y; y < box.y + box.h; y++)
                std::fill_n(taken.begin() + ptrdiff_t(y) * page.w + box.x, box.w, true);
    // The soft edge goes on into the clear pixel between two letters, half of which is each one's, and from an end of the
    // page to the other, as the texture does
    const int edge = finer / 2, wide = page.w * finer, high = page.h * finer;
    for (const Box& box : page.parts) {
        if (!inside(box)) continue;
        const int w = box.w + 2 * kApart, h = box.h + 2 * kApart;
        std::vector<uint8_t> alone(size_t(w) * size_t(h) * 4);
        for (int y = 0; y < box.h; y++)
            std::copy_n(At(page, box.x, box.y + y), box.w * 4, &alone[size_t((y + kApart) * w + kApart) * 4]);
        const std::vector<uint32_t> fine = RedrawWhole({alone, w, h}, finer, whole);
        for (int y = -edge; y < box.h * finer + edge; y++)
            for (int x = -edge; x < box.w * finer + edge; x++) {
                const bool own = x >= 0 && y >= 0 && x < box.w * finer && y < box.h * finer;
                const int to_x = (box.x * finer + x + wide) % wide, to_y = (box.y * finer + y + high) % high;
                if (!own && taken[size_t(to_y / finer) * size_t(page.w) + size_t(to_x / finer)]) continue;
                out[size_t(to_y) * size_t(wide) + size_t(to_x)] =
                    fine[size_t(y + kApart * finer) * size_t(w * finer) + size_t(x + kApart * finer)];
            }
    }
    return out;
}

}  // namespace fine_letters
