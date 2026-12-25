#include "menu/fine_pictures.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace planes;

namespace fine_pictures {

namespace {

constexpr int kSteps = 3;                     // more draw a second edge beside each
constexpr float kAlong = 1;                   // how far an edge is smoothed along itself, in the picture's pixels
constexpr float kAround = 0.8f;               // how far around a point is asked where its edge runs
constexpr float kSteep = 1.3f;                // how much each step sharpens across an edge
constexpr float kRight = 0.6f;                // how soft what puts the pixels right is
constexpr float kShade = 0.1f, kEdge = 0.5f;  // a difference up to the first is a shade, from the second an edge
constexpr size_t kChannels = 4, kAlpha = 3;

using Color = std::array<float, kChannels>;

struct Channel {
    Plane page, low, high, fine;
};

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

std::vector<Channel> Split(const Page& page, int finer) {
    std::vector<Channel> out;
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
        out.push_back({std::move(p), std::move(low), std::move(high), std::move(fine)});
    }
    return out;
}

// How much of an edge is at each point: one measure for all channels, or an edge would take colours of its own
Plane Edges(const std::vector<Channel>& channels) {
    Plane edge(channels[0].fine.w, channels[0].fine.h);
    for (const Channel& c : channels)
        for (size_t i = 0; i < edge.at.size(); i++) edge.at[i] = std::max(edge.at[i], c.high.at[i] - c.low.at[i]);
    for (float& e : edge.at) {
        e = std::clamp((e - kShade) / (kEdge - kShade), 0.0f, 1.0f);
        e = e * e * (3 - 2 * e);
    }
    return edge;
}

// The slopes of all channels, squared and averaged around each point. Slopes to both sides of a line would cancel each
// other out; their squares do not
struct Slopes {
    Plane across, both, down;
};

Slopes Measure(const std::vector<Channel>& channels, float around) {
    const int w = channels[0].fine.w, h = channels[0].fine.h;
    Slopes s{Plane(w, h), Plane(w, h), Plane(w, h)};
    for (const Channel& c : channels)
        for (int y = 0; y < h; y++) {
            const float *above = c.fine.Row(std::max(y - 1, 0)), *here = c.fine.Row(y);
            const float* below = c.fine.Row(std::min(y + 1, h - 1));
            float *across = s.across.Row(y), *both = s.both.Row(y), *down = s.down.Row(y);
            for (int x = 0; x < w; x++) {
                const int l = std::max(x - 1, 0), r = std::min(x + 1, w - 1);
                const float to_x = above[r] - above[l] + 2 * (here[r] - here[l]) + below[r] - below[l];
                const float to_y = below[l] - above[l] + 2 * (below[x] - above[x]) + below[r] - above[r];
                across[x] += to_x * to_x;
                both[x] += to_x * to_y;
                down[x] += to_y * to_y;
            }
        }
    for (Plane* p : {&s.across, &s.both, &s.down}) Smooth(*p, around);
    return s;
}

// the colour between four pixels
Color Between(const std::vector<Color>& from, int w, int h, float x, float y) {
    x = std::clamp(x, 0.0f, float(w - 1));
    y = std::clamp(y, 0.0f, float(h - 1));
    const int left = int(x), top = int(y);
    const float f = x - float(left), g = y - float(top);
    const Color* a = &from[size_t(top) * size_t(w) + size_t(left)];
    const ptrdiff_t next = left + 1 < w, row = top + 1 < h ? w : 0;
    Color out;
    for (size_t c = 0; c < kChannels; c++)
        out[c] = (a[0][c] * (1 - f) + a[next][c] * f) * (1 - g) + (a[row][c] * (1 - f) + a[row + next][c] * f) * g;
    return out;
}

// Each point averaged with those before and after it on its edge, which takes the steps out of a slanting one and
// leaves it as sharp. Where no direction rules, a corner or a plain area, it stays.
std::vector<Color> AlongEdges(const std::vector<Channel>& channels, float along, float around) {
    const Slopes slopes = Measure(channels, around);
    const int w = channels[0].fine.w, h = channels[0].fine.h;
    std::vector<Color> from(slopes.both.at.size()), out(from.size());
    for (size_t i = 0; i < from.size(); i++)
        for (size_t c = 0; c < kChannels; c++) from[i][c] = channels[c].fine.at[i];
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const size_t at = size_t(y) * size_t(w) + size_t(x);
            const float a = slopes.across.at[at], b = slopes.both.at[at], d = slopes.down.at[at];
            constexpr float kNone = 2e-3f;  // slopes this small are noise
            const float rules = std::sqrt((a - d) * (a - d) + 4 * b * b) / (a + d + kNone);
            const float reach = along * rules * rules;
            out[at] = from[at];
            if (reach < 0.3f) continue;
            const float turn = std::atan2(2 * b, a - d) / 2, to_x = -std::sin(turn), to_y = std::cos(turn);
            float sum = 1;
            for (int i = 1; i <= int(std::ceil(2 * reach)); i++) {
                const float weight = std::exp(-0.5f * float(i * i) / (reach * reach));
                for (float way : {float(-i), float(i)}) {
                    const Color c = Between(from, w, h, float(x) + to_x * way, float(y) + to_y * way);
                    for (size_t k = 0; k < kChannels; k++) out[at][k] += weight * c[k];
                    sum += weight;
                }
            }
            for (float& v : out[at]) v /= sum;
        }
    return out;
}

std::vector<uint32_t> Join(const std::vector<Channel>& channels) {
    std::vector<uint32_t> out(channels[0].fine.at.size());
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

}  // namespace

std::vector<uint32_t> Redraw(const Page& page, int finer) {
    const auto n = float(finer);
    std::vector<Channel> channels = Split(page, finer);
    const Plane edge = Edges(channels);
    for (int step = 0; step < kSteps; step++) {
        const std::vector<Color> smooth = AlongEdges(channels, kAlong * n, kAround * n);
        for (size_t c = 0; c < kChannels; c++) {
            auto& [original, low, high, fine] = channels[c];
            for (size_t i = 0; i < smooth.size(); i++) {
                const float middle = (low.at[i] + high.at[i]) / 2;
                const float v = (smooth[i][c] - middle) * (1 + (kSteep - 1) * edge.at[i]) + middle;
                fine.at[i] = std::min(std::max(v, low.at[i]), high.at[i]);
            }
            PutRight(fine, original, finer, kRight * n);
            for (size_t i = 0; i < fine.at.size(); i++)
                fine.at[i] = std::min(std::max(fine.at[i], low.at[i]), high.at[i]);
        }
    }
    return Join(channels);
}

}  // namespace fine_pictures
