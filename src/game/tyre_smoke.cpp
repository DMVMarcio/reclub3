// The game lets go of some 19 puffs a second at a wheel, whatever its speed, each small and gone in a second. Of a car
// that turns on the spot they fly apart in shreds, and of one that slides along a bend they are metres from one another
// and behind the camera at once. Here a wheel that smokes leaves clouds as close together as its way is long. The car
// pulls them along, the air stops them, and they spread and stay for some seconds.
#include "game/tyre_smoke.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

#include "game/race_cars.h"
#include "game/weather.h"

using namespace scene;

namespace {

constexpr float kFresh = 0.3f;   // the game's puffs begin at 0.39 of strength and lose it all in 1.3 seconds
constexpr float kAround = 1.2f;  // metres around a car's box in which a puff is of its wheels
constexpr float kSmokes = 0.2f;  // seconds a wheel goes on after the last puff heard of: the game leaves gaps
constexpr float kSlides = 1.8f, kSliding = 1.5f;  // or, for these seconds, while the car goes sideways at that speed
// The game keeps silent of a car that slides at speed. So a rear wheel also begins by itself, on a dry road, once it goes
// sideways this fast; from there to the second there is more and more smoke
constexpr float kBreaks = 1.6f, kAllOut = 3.6f;
constexpr float kFarthest = 150;  // metres from the camera
constexpr float kJump = 6;        // metres a car cannot go between two frames
constexpr float kApart = 0.45f;   // metres between the clouds of a wheel that moves
constexpr float kPause = 0.07f;   // seconds between those of one that stands
constexpr int kAtOnce = 10;       // of a wheel in a frame
constexpr size_t kMost = 600;     // the oldest go first
constexpr int kOwn = 64;          // of them that differ
constexpr float kFast = 9;        // metres a second at which there is one cloud at a place, not one over another
constexpr float kAlone = 0.62f, kStacked = 0.2f;  // strength of one then, and of one of a wheel that stands
constexpr float kThick = 1.9f;                    // times as strong when the wheel stays where it is
constexpr float kThrown = 1.8f;                   // metres a second at which such a wheel throws it to the rear
constexpr float kPull = 0.4f;                     // part of the car's speed that its smoke takes on
constexpr float kDrag = 1.6f;                     // of its speed that a cloud loses in a second, as a power of e
constexpr float kRises = 0.3f;                    // metres a second
// A rival that slides ahead leaves its smoke in the player's way: it stays lower than the player's, and thinner
constexpr float kRivalGrows = 0.55f, kRivalStrength = 0.6f;

struct Wheel {
    float quiet = 1e9f;  // seconds since the game last made a puff at it
    Vec3 at{};           // in the car's axes
    Vec3 colour{};
    Vec3 last{};      // where in the world it left the last cloud
    float since = 0;  // seconds ago
    Vec3 was{};       // where it was a frame ago
    bool smoking = false, known = false;
};
struct Driven {
    Vec3 place{}, speed{};
    Wheel wheels[4];
    bool known = false, seen = false;
};
std::unordered_map<uint32_t, Driven> g_cars;  // by drawing
std::vector<race_cars::Car> g_list;           // as they are in this frame
std::vector<tyre_smoke::Cloud> g_clouds;
Vec3 g_colour{0.8f, 0.8f, 0.8f};  // as the game last gave it
int g_made = 0;

// 0 to 1, another one every time and the same in every run
float Any() {
    static uint32_t state = 1;
    state = state * 1664525 + 1013904223;
    return float(state >> 8) / float(1 << 24);
}

Vec3 InWorld(const race_cars::Car& car, const Vec3& at) {
    return car.place + car.axes[0] * at[0] + car.axes[1] * at[1] + car.axes[2] * at[2];
}

void Leave(const Wheel& wheel, const Vec3& place, const Vec3& going, float strength, float age, float grows = 1) {
    Vec3 aside{Any() - 0.5f, Any() * 0.5f, Any() - 0.5f};
    g_clouds.push_back({.place = place + aside * 0.25f,
                        .going = going + aside * 1.4f,
                        .colour = wheel.colour,
                        .strength = strength,
                        .life = 2.4f + 1.2f * Any(),
                        .age = age,
                        .own = g_made++ % kOwn,
                        .grows = grows});
}

// not in a jump nor on its side, and on a road whose water does not cool the tyres
bool Grounded(const race_cars::Car& car, const Vec3& speed) {
    return car.axes[1][1] > 0.85f && std::abs(speed[1]) < 1.5f && weather::Now() != weather::kRainy;
}

void Roll(Wheel& wheel, bool rear, bool rival, const race_cars::Car& car, const Vec3& speed, float passed) {
    wheel.quiet += passed;
    wheel.since += passed;
    const Vec3 now = InWorld(car, wheel.at);
    const float side = wheel.known ? std::abs(Dot(now - wheel.was, car.axes[0])) / passed : 0;
    wheel.was = now;
    wheel.known = true;
    float much = 1;
    if (const bool slides = wheel.smoking && side > kSlides; wheel.quiet > (slides ? kSliding : kSmokes))
        much = rear && Grounded(car, speed) ? std::clamp((side - kBreaks) / (kAllOut - kBreaks), 0.0f, 1.0f) : 0;
    if (much <= 0) {
        wheel.smoking = false;
        return;
    }
    if (!wheel.smoking) {
        wheel.smoking = true;
        wheel.last = now;
        wheel.since = 0;
        Leave(wheel, now, speed * kPull, kStacked * much, 0);
        return;
    }
    const Vec3 way = now - wheel.last;
    const float far = std::sqrt(Dot(way, way));
    const int many = std::min(int(far / kApart), kAtOnce);
    if (!many && wheel.since < kPause) return;
    const float stays = many ? 0 : 1 - far / kApart;
    const float fast = std::min(std::sqrt(Dot(speed, speed)) / kFast, 1.0f);
    float strength = (kStacked + (kAlone - kStacked) * fast) * much * (1 + (kThick - 1) * stays);
    float grows = 1;
    if (rival) {
        strength *= 1 - (1 - kRivalStrength) * fast;
        grows = 1 - (1 - kRivalGrows) * fast;
    }
    const Vec3 going = speed * kPull + car.axes[2] * (kThrown * stays);
    // the first of them were left earlier in the frame
    for (int i = 1; i <= std::max(many, 1); i++) {
        float part = float(i) / float(std::max(many, 1));
        Leave(wheel, wheel.last + way * part, going, strength, (1 - part) * passed, grows);
    }
    wheel.last = now;
    wheel.since = 0;
}

}  // namespace

namespace tyre_smoke {

float Half(const Cloud& c) { return 0.3f + c.grows * (0.95f * (1 - std::exp(-c.age / 1.1f)) + 0.1f * c.age); }

float Strength(const Cloud& c) {
    constexpr float kRise = 0.12f;
    float left = std::max(1 - c.age / c.life, 0.0f);
    return c.strength * std::min(c.age / kRise + 0.25f, 1.0f) * left * std::sqrt(left);
}

bool Hear(const Vec3& place, const Vec3& colour, float strength) {
    for (const race_cars::Car& car : g_list) {
        const Vec3 to = place - car.place;
        const Vec3 at{Dot(to, car.axes[0]), Dot(to, car.axes[1]), Dot(to, car.axes[2])};
        bool by = true;
        for (size_t i = 0; i < 3; i++) by = by && at[i] > car.low[i] - kAround && at[i] < car.high[i] + kAround;
        if (!by) continue;
        if (strength < kFresh) return true;
        Wheel& wheel = g_cars[car.drawing].wheels[(at[0] > 0 ? 1 : 0) + (at[2] > 0 ? 2 : 0)];
        // they come from around the wheel, whose own place is their middle
        wheel.at = wheel.quiet > kSmokes ? at : wheel.at + (at - wheel.at) * 0.15f;
        wheel.quiet = 0;
        wheel.colour = g_colour = colour;
        return true;
    }
    return false;
}

void Step(float passed, const Vec3& viewer) {
    g_list = race_cars::List();
    std::erase_if(g_list, [&](const race_cars::Car& car) {
        Vec3 to = car.place - viewer;
        return Dot(to, to) > kFarthest * kFarthest;
    });
    for (Cloud& c : g_clouds) {
        c.age += passed;
        c.going = c.going * std::exp(-kDrag * passed);
        c.place = c.place + c.going * passed + Vec3{0, kRises * c.grows * passed, 0};
    }
    std::erase_if(g_clouds, [](const Cloud& c) { return c.age >= c.life; });
    const race_cars::Car* own = race_cars::Followed(g_list, viewer);
    for (const race_cars::Car& car : g_list) {
        Driven& d = g_cars[car.drawing];
        const Vec3 way = car.place - d.place;
        d.seen = true;
        if (!d.known || Dot(way, way) > kJump * kJump) {
            d = {.place = car.place, .known = true, .seen = true};
            for (int i = 0; i < 4; i++) {
                // about where they are, until the game tells
                const Vec3 &low = car.low, &high = car.high;
                d.wheels[i].at = {(i & 1 ? high : low)[0] * 0.85f, low[1] - 0.2f, (i & 2 ? high : low)[2] * 0.65f};
                d.wheels[i].colour = g_colour;
            }
            continue;
        }
        d.speed = way * (1 / passed);
        d.place = car.place;
        for (int i = 0; i < 4; i++) Roll(d.wheels[i], i & 2, &car != own, car, d.speed, passed);
    }
    std::erase_if(g_cars, [](auto& it) { return !std::exchange(it.second.seen, false); });
    if (g_clouds.size() > kMost) g_clouds.erase(g_clouds.begin(), g_clouds.end() - ptrdiff_t(kMost));
}

void Clear() {
    g_cars.clear();
    g_clouds.clear();
}

const std::vector<Cloud>& All() { return g_clouds; }

}  // namespace tyre_smoke
