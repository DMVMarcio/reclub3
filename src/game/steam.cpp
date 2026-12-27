// The console's streets have no steam. Here it comes out of manholes that are always at the same places, more on a cold
// or wet night. The wind bends it, and a car that drives through it takes it along. A road is what lies between two
// pavements that face each other.
#include "game/steam.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "common/effects.h"
#include "game/menus.h"
#include "game/pavements.h"
#include "game/street_air.h"
#include "game/weather.h"

using namespace scene;

namespace {

constexpr float kApart = 85;              // metres between two places, about
constexpr float kNarrow = 7, kWide = 36;  // metres across a road
constexpr float kKerb = 0.15f;            // metres, of a pavement over the road
constexpr float kSeen = 110;              // metres from the camera
constexpr size_t kAtOnce = 5;             // the nearest places
constexpr float kPause = 0.17f;           // seconds between the clouds of one
constexpr float kThick[weather::kKinds] = {0.25f, 0.29f, 0.33f};
constexpr float kRises = 1.1f;     // metres a second as it comes out
constexpr float kGives = 1.4f;     // how fast it takes on the air's speed, in a second
constexpr float kDragged = 0.55f;  // part of a car's wake that it takes on
constexpr float kShortest = 2.8f;
constexpr float kLongest = 4.2f;  // seconds

std::vector<Vec3> g_vents, g_covers;
uint64_t g_city = 0;
std::unordered_map<size_t, float> g_open;  // by the vent's number, seconds since its last cloud
std::vector<steam::Cloud> g_clouds;
int g_made = 0;

float Any() {
    static uint32_t state = 77;
    state = state * 1664525 + 1013904223;
    return float(state >> 8) / float(1 << 24);
}

// how far it is over the road from the middle of a pavement's edge to the pavement on the other side, or 0
float Across(const pavements::Edge& from, const Vec3& middle) {
    for (const pavements::Edge& to : pavements::Edges()) {
        if (Dot(to.out, from.out) > -0.95f) continue;
        const Vec3 way = to.to - to.from, there = to.from - middle;
        const float far = Dot(there, from.out);
        if (far < kNarrow || far > kWide || std::abs(there[1]) > 1.5f) continue;
        // it has to pass right in front of here
        const Vec3 along{-from.out[2], 0, from.out[0]};
        const float a = Dot(there, along), b = a + Dot(way, along);
        if (a * b < 0) return far;
    }
    return 0;
}

// not two close to each other, and always the same ones
void FindVents() {
    g_vents.clear();
    g_open.clear();
    g_clouds.clear();
    std::unordered_map<int64_t, size_t> taken;
    for (const pavements::Edge& edge : pavements::Edges()) {
        const Vec3 way = edge.to - edge.from;
        const float far = std::sqrt(Dot(way, way));
        if (far < 6) continue;
        const Vec3 middle = edge.from + way * 0.4f;
        const float road = Across(edge, middle);
        if (road <= 0) continue;
        const Vec3 place = middle + edge.out * (road * 0.29f) - Vec3{0, kKerb, 0};
        const int64_t cell =
            int64_t(std::floor(place[0] / kApart)) << 32 | uint32_t(int(std::floor(place[2] / kApart)));
        if (taken.try_emplace(cell, g_vents.size()).second) g_vents.push_back(place);
    }
}

void Go(steam::Cloud& c, float passed) {
    const Vec3 air = street_air::Wind(c.place) * 0.55f + street_air::Wake(c.place) * kDragged +
                     Vec3{0, 0.3f + 0.7f * std::exp(-c.age), 0};
    c.age += passed;
    c.going = c.going + (air - c.going) * std::min(kGives * passed, 1.0f);
    c.place = c.place + c.going * passed;
}

void Let(const Vec3& vent, float age) {
    const float thick = weather::Of(kThick);
    g_clouds.push_back({.place = vent + Vec3{(Any() - 0.5f) * 0.3f, 0.05f, (Any() - 0.5f) * 0.3f},
                        .going = {(Any() - 0.5f) * 0.3f, kRises * (0.8f + 0.4f * Any()), (Any() - 0.5f) * 0.3f},
                        .strength = thick * (0.75f + 0.5f * Any()),
                        .life = kShortest + (kLongest - kShortest) * Any(),
                        .age = 0,
                        .own = g_made++ % 64});
    // left earlier than in this frame
    for (float left = age; left > 0; left -= 0.1f) Go(g_clouds.back(), std::min(left, 0.1f));
}

}  // namespace

namespace steam {

float Half(const Cloud& c) { return 0.2f + 1.9f * (1 - std::exp(-c.age / 2.6f)); }

float Strength(const Cloud& c) {
    const float left = std::max(1 - c.age / c.life, 0.0f);
    return c.strength * std::min(c.age / 0.2f, 1.0f) * left * std::sqrt(left);
}

bool Wanted() { return effects::g_steam && !menus::InFrontEnd(); }

void Step(const Vec3& viewer) {
    if (const uint64_t city = pavements::City(); city != g_city) {
        g_city = city;
        FindVents();
    }
    const float passed = street_air::Passed();
    if (passed <= 0) return;
    for (Cloud& c : g_clouds) Go(c, passed);
    std::erase_if(g_clouds, [](const Cloud& c) { return c.age >= c.life; });
    std::vector<std::pair<float, size_t>> near;
    for (size_t i = 0; i < g_vents.size(); i++) {
        const Vec3 to = g_vents[i] - viewer;
        if (const float far = Dot(to, to); far < kSeen * kSeen) near.push_back({far, i});
    }
    std::ranges::sort(near);
    if (near.size() > kAtOnce) near.resize(kAtOnce);
    g_covers.clear();
    for (const auto& [far, i] : near) g_covers.push_back(g_vents[i]);
    std::erase_if(g_open, [&](const auto& it) {
        return std::ranges::none_of(near, [&](const auto& n) { return n.second == it.first; });
    });
    for (const auto& [far, i] : near) {
        auto [it, first] = g_open.try_emplace(i, 0.0f);
        // one that comes into reach has been steaming for long
        if (first)
            for (float age = kLongest; age > 0; age -= kPause) Let(g_vents[i], age);
        for (it->second += passed; it->second >= kPause; it->second -= kPause) Let(g_vents[i], it->second - kPause);
    }
    std::erase_if(g_clouds, [](const Cloud& c) { return c.age >= c.life; });
}

const std::vector<Cloud>& All() { return g_clouds; }
const std::vector<Vec3>& Covers() { return g_covers; }

}  // namespace steam
