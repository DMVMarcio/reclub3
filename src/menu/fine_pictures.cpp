#include "menu/fine_pictures.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace planes;

namespace fine_pictures {

namespace {

constexpr int kSteps = 5, kLastSteps = 3;  // more change nothing that shows
constexpr float kRound = 0.32f;            // how much each step smooths, in the picture's pixels
constexpr float kLastRound = 0.2f;
constexpr float kSteep = 1.7f;                 // how much each step sharpens
constexpr float kLastSteep = 0.4f;             // of a pixel for each of its own
constexpr float kRightRound = 0.35f;           // of what the last steps put right
constexpr float kShade = 0.15f, kEdge = 0.6f;  // a difference up to the first is a shade, from the second an edge
constexpr size_t kChannels = 4, kAlpha = 3;

// the least or most of the pixels around each
template <class Pick>
Plane Around(const Plane& p, int finer, Pick pick) {
    Plane out(p.w, p.h);
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++) {
            float v = p.Row(y)[x];
            for (int to_y = std::max(y - 1, 0); to_y <= std::min(y + 1, p.h - 1); to_y++)
                for (int to_x = std::max(x - 1, 0); to_x <= std::min(x + 1, p.w - 1); to_x++)
                    v = pick(v, p.Row(to_y)[to_x]);
            out.Row(y)[x] = v;
        }
    Smooth(out, 0.5f);
    return Enlarge(out, finer, Straight);
}

struct Channel {
    Plane page, low, high, fine;
};

void Sharpen(Channel& c, const Plane& edge, float steep) {
    for (size_t i = 0; i < c.fine.at.size(); i++) {
        const float low = c.low.at[i], high = c.high.at[i], middle = (low + high) / 2;
        const float v = (c.fine.at[i] - middle) * (1 + (steep - 1) * edge.at[i]) + middle;
        c.fine.at[i] = std::min(std::max(v, low), high);
    }
}

}  // namespace

std::vector<uint32_t> Redraw(const Page& page, int finer) {
    const auto n = float(finer);
    std::vector<Channel> channels;
    for (size_t c = 0; c < kChannels; c++) {
        Plane p(page.w, page.h);
        // a colour counts for as much as it covers, or what see-through pixels hide would show at the edges
        for (size_t i = 0; i < p.at.size(); i++) {
            const float alpha = float(page.pixels[i * 4 + kAlpha]) / 255;
            p.at[i] = c == kAlpha ? alpha : float(page.pixels[i * 4 + c]) / 255 * alpha;
        }
        Plane low = Around(p, finer, [](float a, float b) { return std::min(a, b); });
        Plane high = Around(p, finer, [](float a, float b) { return std::max(a, b); });
        Plane fine = Enlarge(p, finer, Curve);
        channels.push_back({std::move(p), std::move(low), std::move(high), std::move(fine)});
    }
    // one measure for all channels, or an edge would take colours of its own
    Plane edge(page.w * finer, page.h * finer);
    for (const Channel& c : channels)
        for (size_t i = 0; i < edge.at.size(); i++) edge.at[i] = std::max(edge.at[i], c.high.at[i] - c.low.at[i]);
    for (float& e : edge.at) {
        e = std::clamp((e - kShade) / (kEdge - kShade), 0.0f, 1.0f);
        e = e * e * (3 - 2 * e);
    }
    for (Channel& c : channels) {
        for (int step = 0; step < kSteps; step++) {
            Smooth(c.fine, kRound * n);
            Sharpen(c, edge, kSteep);
            PutRight(c.fine, c.page, finer);
        }
        Smooth(c.fine, kLastRound * n);
        Sharpen(c, edge, std::max(1.0f, kLastSteep * n));
        for (int step = 0; step < kLastSteps; step++) {
            PutRight(c.fine, c.page, finer, kRightRound * n);
            Sharpen(c, edge, 1);
        }
    }
    std::vector<uint32_t> out(edge.at.size());
    for (size_t i = 0; i < out.size(); i++) {
        const float alpha = std::clamp(channels[kAlpha].fine.at[i], 0.0f, 1.0f);
        if (alpha * 255 < 0.5f) continue;
        uint32_t color = uint32_t(alpha * 255 + 0.5f) << 24;
        for (size_t c = 0; c < kAlpha; c++)
            color |= uint32_t(std::clamp(channels[c].fine.at[i] / alpha, 0.0f, 1.0f) * 255 + 0.5f) << (8 * c);
        out[i] = color;
    }
    return out;
}

}  // namespace fine_pictures
