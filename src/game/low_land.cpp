#include "game/low_land.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "game/city_shape.h"

namespace low_land {

namespace {

constexpr int kAll = kSide * kSide;
constexpr float kNone = city_shape::kNowhere;
constexpr float kBuilding = 32;        // metres, half as wide as those that are taken off the floor
constexpr float kShore = 70;           // metres mist reaches in from the water
constexpr float kCommon = 0.35f;       // of all floors but the water lie lower than the common street
constexpr int kOpen = 2;               // places on each side of one on the water that are as flat as it
constexpr float kFlat = 0.1f;          // metres between the lowest and the highest there
constexpr float kDeep = 4;             // metres under it, where mist is at its most
constexpr float kHighest = 1.5f;       // over it, where there is none any more
constexpr float kShoreHighest = 4.5f;  // metres over it, where the shore has none any more

using Grid = std::vector<float>;

// the least or the most of what is within `reach` places, leaving out those with nothing
template <typename Pick>
Grid Spread(const Grid& in, int reach, Pick pick) {
    Grid from = in, to(size_t(kAll), kNone);
    for (int axis = 0; axis < 2; axis++) {
        for (int i = 0; i < kAll; i++) {
            const int at = axis ? i / kSide : i % kSide, by = axis ? kSide : 1;
            float best = kNone;
            for (int k = std::max(-reach, -at); k <= std::min(reach, kSide - 1 - at); k++) {
                const float there = from[size_t(i + k * by)];
                if (there != kNone) best = best == kNone ? there : pick(best, there);
            }
            to[size_t(i)] = best;
        }
        std::swap(from, to);
    }
    return from;
}

Grid Soften(const Grid& in, int reach) {
    Grid from = in, to(size_t(kAll), 0.0f);
    for (int pass = 0; pass < 4; pass++) {
        for (int i = 0; i < kAll; i++) {
            const int at = pass & 1 ? i / kSide : i % kSide, by = pass & 1 ? kSide : 1;
            float sum = 0;
            for (int k = -reach; k <= reach; k++) sum += from[size_t(i + (std::clamp(at + k, 0, kSide - 1) - at) * by)];
            to[size_t(i)] = sum / float(2 * reach + 1);
        }
        std::swap(from, to);
    }
    return from;
}

// 1 for what has nothing and is joined to the edge of the land: the sea, and what the city ends at
Grid Outside(const Grid& floor) {
    Grid out(size_t(kAll), 0.0f);
    std::vector<int> open;
    auto reach = [&](int x, int z) {
        const int i = z * kSide + x;
        if (x < 0 || z < 0 || x >= kSide || z >= kSide || floor[size_t(i)] != kNone || out[size_t(i)] > 0) return;
        out[size_t(i)] = 1;
        open.push_back(i);
    };
    for (int i = 0; i < kSide; i++) reach(i, 0), reach(i, kSide - 1), reach(0, i), reach(kSide - 1, i);
    while (!open.empty()) {
        const int i = open.back(), x = i % kSide, z = i / kSide;
        open.pop_back();
        reach(x - 1, z), reach(x + 1, z), reach(x, z - 1), reach(x, z + 1);
    }
    return out;
}

// 1 for wide places without a kerb or a slope: rivers and bays, which are part of the city's shape
Grid Water(const Grid& lowest, const Grid& highest) {
    auto as_flat = [&](int i, int as) {
        return lowest[size_t(i)] != kNone && highest[size_t(i)] - lowest[size_t(i)] < kFlat &&
               std::abs(lowest[size_t(i)] - lowest[size_t(as)]) < kFlat;
    };
    auto around = [](int i, auto&& what) {
        for (int z = -kOpen; z <= kOpen; z++)
            for (int x = -kOpen; x <= kOpen; x++) what(i + z * kSide + x);
    };
    Grid out(size_t(kAll), 0.0f);
    for (int i = 0; i < kAll; i++) {
        const int x = i % kSide, z = i / kSide;
        if (std::min(x, z) < kOpen || std::max(x, z) >= kSide - kOpen) continue;
        bool open = true;
        around(i, [&](int there) { open = open && as_flat(there, i); });
        if (open) around(i, [&](int there) { out[size_t(there)] = 1; });
    }
    return out;
}

float Slope(float from, float to, float at) {
    const float t = std::clamp((at - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

}  // namespace

std::vector<Place> Find(std::span<const float> heights, int side, float size) {
    const int each = side / kSide;
    Grid lowest(size_t(kAll), kNone), highest(size_t(kAll), kNone);
    for (int i = 0; i < side * side; i++) {
        const size_t to = size_t(i / side / each * kSide + i % side / each);
        const float h = heights[size_t(i)];
        if (h == kNone) continue;
        lowest[to] = lowest[to] == kNone ? h : std::min(lowest[to], h);
        highest[to] = std::max(highest[to], h);
    }
    Grid water = Water(lowest, highest);
    std::vector<float> known;
    for (size_t i = 0; i < lowest.size(); i++)
        if (lowest[i] != kNone && !(water[i] > 0)) known.push_back(lowest[i]);
    std::vector<Place> out(size_t(kAll), Place{0, 0});
    if (known.empty()) return out;
    auto middle = known.begin() + std::ptrdiff_t(float(known.size()) * kCommon);
    std::ranges::nth_element(known, middle);
    const float common = *middle, place = size / kSide;

    const int wide = std::max(int(kBuilding / place), 1);
    auto less = [](float a, float b) { return std::min(a, b); };
    auto more = [](float a, float b) { return std::max(a, b); };
    Grid floor = Spread(Spread(lowest, wide, less), wide, more);
    for (float& h : floor) h = h == kNone ? common : h;
    floor = Soften(floor, 1);
    // a flat roof or a square is no water
    const Grid outside = Outside(lowest);
    for (size_t i = 0; i < water.size(); i++)
        water[i] = outside[i] > 0 || (water[i] > 0 && lowest[i] < common - 0.5f) ? 1.0f : 0.0f;
    const Grid shore = Soften(water, std::max(int(kShore / place / 2), 1));
    Grid much(floor.size());
    for (size_t i = 0; i < much.size(); i++) {
        const float low = 1 - Slope(-kDeep, kHighest, floor[i] - common);
        const float near_water = Slope(0.04f, 0.45f, shore[i]) * (1 - Slope(1, kShoreHighest, floor[i] - common));
        much[i] = std::max(low, near_water);
    }
    much = Soften(much, 1);
    for (size_t i = 0; i < out.size(); i++) out[i] = {floor[i], much[i]};
    return out;
}

}  // namespace low_land
