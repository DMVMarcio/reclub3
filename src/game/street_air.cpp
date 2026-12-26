#include "game/street_air.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

#include "game/city_parts.h"
#include "game/race_cars.h"
#include "game/weather.h"

using namespace scene;

namespace {

constexpr float kStrength[weather::kKinds] = {1.6f, 2.6f, 3.2f};  // of the wind, metres a second
constexpr float kFarthest = 90;                                   // metres from the camera to a car that counts
constexpr float kSlowest = 4;                                     // metres a second below which a car moves no air
constexpr float kLongest = 0.1f;                                  // seconds that count of a frame
constexpr float kJump = 8;                                        // metres no car goes in one

// drawings of traffic: where the place is, the model, and in it how far the vehicle reaches from its middle
constexpr uint32_t kTraffic = 0x44D1B4, kTrafficPlace = 0x48, kTrafficModel = 0x128, kTrafficRadius = 0x270;
constexpr float kTrafficHalfWidth = 1.0f;

struct Mover {
    Vec3 place, way;  // the way is a direction along the ground
    float speed, along, across;
};
struct Seen {
    Vec3 place;
    bool now;
};
std::vector<Mover> g_movers;
std::unordered_map<uint32_t, Seen> g_seen;  // by drawing
float g_seconds = 0, g_passed = 0;

void Add(uint32_t id, const Vec3& place, float along, float across, const Vec3& viewer) {
    const Vec3 to = place - viewer;
    if (Dot(to, to) > kFarthest * kFarthest) return;
    auto [it, first] = g_seen.try_emplace(id, Seen{place, true});
    Vec3 way = place - it->second.place;
    it->second = {place, true};
    if (first || Dot(way, way) > kJump * kJump) return;
    way[1] = 0;
    const float far = std::sqrt(Dot(way, way)), speed = far / g_passed;
    if (speed > kSlowest) g_movers.push_back({place, way * (1 / far), speed, along, across});
}

}  // namespace

namespace street_air {

float Passed() { return g_passed; }

void Step(const Vec3& viewer) {
    const float now = weather::Seconds();
    const float passed = std::exchange(g_seconds, now);
    // a pause, or the second view of a split screen
    g_passed = std::clamp(now - passed, 0.0f, kLongest);
    if (now == passed) return;
    if (now < passed) g_seen.clear();
    g_movers.clear();
    if (g_passed <= 0) return;
    for (const race_cars::Car& car : race_cars::List()) Add(car.drawing, car.place, car.high[2], car.high[0], viewer);
    city_parts::ForEach(city_parts::kTraffic, kTraffic, [&](uint32_t it) {
        const uint32_t model = kernel::R32(it + kTrafficModel);
        if (model)
            Add(it, city_parts::Read(it + kTrafficPlace), kernel::G<float>(model + kTrafficRadius), kTrafficHalfWidth,
                viewer);
    });
    std::erase_if(g_seen, [](auto& it) { return !std::exchange(it.second.now, false); });
}

Vec3 Wind(const Vec3& place) {
    const float t = weather::Seconds(), turned = 0.9f + 0.5f * std::sin(t * 0.043f);
    const Vec3 way{std::cos(turned), 0, std::sin(turned)};
    // gusts go along with it, over a street in some seconds
    const float at = Dot(place, way) * 0.06f - t * 0.55f, aside = (place[0] - place[2]) * 0.021f;
    const float gust = 0.5f + 0.28f * std::sin(at + aside) + 0.22f * std::sin(at * 2.3f - aside * 1.7f + 1.3f);
    return way * (weather::Of(kStrength) * (0.35f + 1.3f * gust * gust));
}

Vec3 Wake(const Vec3& place) {
    Vec3 all{};
    for (const Mover& m : g_movers) {
        const Vec3 to = place - m.place, across{-m.way[2], 0, m.way[0]};
        const float behind = -Dot(to, m.way) - m.along, side = Dot(to, across);
        if (behind < -2 * m.along || behind > 18 || std::abs(to[1]) > 4) continue;
        const float wide = m.across + 0.35f + 0.12f * std::max(behind, 0.0f), out = side / wide;
        const float there =
            std::exp(-1.3f * out * out) * (behind > 0 ? std::exp(-behind / 7) : 1 + behind / (2 * m.along));
        const float air = m.speed * there;
        // along with the car, away from its sides and, behind it, up
        all = all + m.way * (0.38f * air) + across * (0.22f * air * out) + Vec3{0, 0.19f * air, 0};
    }
    return all;
}

}  // namespace street_air
