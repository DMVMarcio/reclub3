#include "menu/fine_letters.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace fine_letters {

namespace {

constexpr int kSteps = 5;              // more change nothing that shows
constexpr float kRound = 0.36f;        // how much each step smooths, in the page's pixels
constexpr float kLastRound = 0.2f;     // and the last
constexpr float kSteep = 2.2f;         // how much each step sharpens
constexpr float kLastSteep = 0.5f;     // a soft edge of two of the larger pixels, as some texts are drawn smaller
constexpr float kMostColoured = 0.4f;  // of what shows on a page; the buttons on one take a third

struct Plane {
    int w, h;
    std::vector<float> at;
    Plane(int width, int height) : w(width), h(height), at(size_t(width) * size_t(height)) {}
    float* Row(int y) { return &at[size_t(y) * size_t(w)]; }
    const float* Row(int y) const { return &at[size_t(y) * size_t(w)]; }
};

float Middle(int fine, int finer) { return (float(fine) + 0.5f) / float(finer) - 0.5f; }

// Enlarged through four pixels each way, weighed by where between the middle two a point is
template <class Weights>
Plane Enlarge(const Plane& from, int finer, Weights weights) {
    Plane wide(from.w * finer, from.h), out(wide.w, from.h * finer);
    struct Column {
        std::array<int, 4> from;
        std::array<float, 4> weights;
    };
    std::vector<Column> columns(size_t(wide.w));
    for (int x = 0; x < wide.w; x++) {
        float at = Middle(x, finer);
        int left = int(std::floor(at));
        Column& c = columns[size_t(x)];
        c.weights = weights(at - float(left));
        for (int i = 0; i < 4; i++) c.from[size_t(i)] = std::clamp(left + i - 1, 0, from.w - 1);
    }
    for (int y = 0; y < from.h; y++) {
        const float* row = from.Row(y);
        float* to = wide.Row(y);
        for (const auto& [c, w] : columns)
            *to++ = row[c[0]] * w[0] + row[c[1]] * w[1] + row[c[2]] * w[2] + row[c[3]] * w[3];
    }
    for (int y = 0; y < out.h; y++) {
        float at = Middle(y, finer);
        int top = int(std::floor(at));
        std::array<float, 4> w = weights(at - float(top));
        std::array<const float*, 4> r;
        for (int i = 0; i < 4; i++) r[size_t(i)] = wide.Row(std::clamp(top + i - 1, 0, from.h - 1));
        float* to = out.Row(y);
        for (int x = 0; x < out.w; x++) to[x] = r[0][x] * w[0] + r[1][x] * w[1] + r[2][x] * w[2] + r[3][x] * w[3];
    }
    return out;
}

std::array<float, 4> Straight(float f) { return {0, 1 - f, f, 0}; }

// the cubic of Catmull and Rom, through every pixel
std::array<float, 4> Curve(float f) {
    return {((-0.5f * f + 1) * f - 0.5f) * f, (1.5f * f - 2.5f) * f * f + 1, ((-1.5f * f + 2) * f + 0.5f) * f,
            (0.5f * f - 0.5f) * f * f};
}

Plane Reduce(const Plane& from, int finer) {
    Plane out(from.w / finer, from.h / finer);
    const float part = 1.0f / float(finer * finer);
    for (int y = 0; y < from.h; y++) {
        const float* row = from.Row(y);
        float* to = out.Row(y / finer);
        for (int x = 0; x < out.w; x++)
            for (int i = 0; i < finer; i++) to[x] += row[x * finer + i] * part;
    }
    return out;
}

// a bell curve this wide, both ways
void Smooth(Plane& p, float wide) {
    const int reach = std::max(1, int(std::ceil(2.5f * wide)));
    std::vector<float> bell(size_t(reach) + 1);
    float sum = 0;
    for (int i = 0; i <= reach; i++) {
        bell[size_t(i)] = std::exp(-0.5f * float(i * i) / (wide * wide));
        sum += bell[size_t(i)] * (i ? 2 : 1);
    }
    for (float& b : bell) b /= sum;
    Plane across(p.w, p.h);
    std::vector<float> padded(size_t(p.w + 2 * reach));
    for (int y = 0; y < p.h; y++) {
        const float* row = p.Row(y);
        std::fill_n(padded.begin(), reach, row[0]);
        std::copy_n(row, p.w, padded.begin() + reach);
        std::fill_n(padded.end() - reach, reach, row[p.w - 1]);
        const float* middle = &padded[size_t(reach)];
        float* to = across.Row(y);
        for (int x = 0; x < p.w; x++) to[x] = middle[x] * bell[0];
        for (int i = 1; i <= reach; i++)
            for (int x = 0; x < p.w; x++) to[x] += (middle[x - i] + middle[x + i]) * bell[size_t(i)];
    }
    for (int y = 0; y < p.h; y++) {
        const float* row = across.Row(y);
        float* to = p.Row(y);
        for (int x = 0; x < p.w; x++) to[x] = row[x] * bell[0];
        for (int i = 1; i <= reach; i++) {
            const float *above = across.Row(std::max(y - i, 0)), *below = across.Row(std::min(y + i, p.h - 1));
            for (int x = 0; x < p.w; x++) to[x] += (above[x] + below[x]) * bell[size_t(i)];
        }
    }
}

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
        Plane wrong = Reduce(fine, finer);
        for (size_t i = 0; i < wrong.at.size(); i++) wrong.at[i] = covered.at[i] - wrong.at[i];
        Plane right = Enlarge(wrong, finer, Straight);
        for (size_t i = 0; i < fine.at.size(); i++) fine.at[i] += right.at[i];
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
    Plane covered(page.w, page.h);
    for (size_t i = 0; i < covered.at.size(); i++) covered.at[i] = float(page.pixels[i * 4 + 3]) / 255;
    // some are see-through even in their middle, and stay so
    const float whole = std::ranges::max(covered.at);
    std::vector<uint32_t> out(covered.at.size() * size_t(finer) * size_t(finer));
    if (whole <= 0) return out;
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

}  // namespace fine_letters
