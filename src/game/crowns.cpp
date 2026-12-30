#include "game/crowns.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "common/effects.h"
#include "game/menus.h"

using namespace scene;

namespace {

constexpr float kLeast = 0.8f, kLargest = 9;  // metres of radius: a hedge or a row of trees is no single round crown
constexpr float kFar = 160;                   // metres from the camera
constexpr float kSame = 0.5f;                 // of a radius between two parts of one crown

struct One {
    Vec3 middle;
    float radius;
};
std::vector<One> g_crowns;

float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }

}  // namespace

namespace crowns {

bool Wanted() { return (effects::g_sky_light || effects::g_city_lights) && !menus::InFrontEnd(); }

void Clear() { g_crowns.clear(); }

void Add(const Vec3& middle, float radius) {
    if (radius < kLeast || radius > kLargest || middle[2] > radius || Length(middle) > kFar) return;
    for (One& other : g_crowns) {
        const Vec3 way = middle - other.middle;
        const float between = Length(way);
        if (between > kSame * std::max(radius, other.radius)) continue;
        // the ball that holds both
        if (between + radius <= other.radius) return;
        const float both = std::max({(between + radius + other.radius) / 2, radius, other.radius});
        if (between > 1e-3f)
            other.middle = other.middle + way * std::clamp((both - other.radius) / between, 0.0f, 1.0f);
        other.radius = both;
        return;
    }
    g_crowns.push_back({middle, radius});
}

List Shown() {
    List list{};
    const size_t count = std::min(g_crowns.size(), kMost);
    std::ranges::partial_sort(g_crowns, g_crowns.begin() + ptrdiff_t(count), {},
                              [](const One& c) { return Length(c.middle) / c.radius; });
    for (size_t i = 0; i < count; i++) {
        const auto& [middle, radius] = g_crowns[i];
        list[i] = {middle[0], middle[1], middle[2], radius};
    }
    return list;
}

}  // namespace crowns
