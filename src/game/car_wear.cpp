// The console knows a brake's temperature by name, and never sets it, and its cars leave a race as clean as they came.
//
// A disc takes the energy that the car loses as it brakes, and gives it to the air. Dirt comes with the metres driven,
// more of it from a street that is wet when no rain falls to wash it. car_paint.cpp draws both.
#include "game/car_wear.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/effects.h"
#include "game/menus.h"
#include "game/race_cars.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr float kFarthest = 120;   // metres from the camera: none of it shows beyond
constexpr float kJump = 8;         // metres a car cannot go between two frames
constexpr float kSmoothed = 0.1f;  // seconds, of its speed

// the energy, in joules a kilogram, that heats the discs of the front and of the rear through: one hard stop
// from 110 km/h
constexpr float kHeats[2] = {470, 850};
constexpr float kBrakes = 4, kCrash = 45;  // metres a second lost in one: less is the air's, and more a wall's
constexpr float kCools = 7;                // seconds
constexpr float kHottest = 1.15f;

constexpr float kDryWay = 26000, kWetWay = 8000;  // metres driven that make it as dirty as it gets
constexpr float kWashes = 75;                     // seconds of hard rain that make it clean
constexpr float kRivals = 0.3f;                   // the most they come with

struct Wear {
    Vec3 place{};
    float speed = 0, dirt = 0;
    std::array<float, 4> heat{};
    bool known = false, seen = false;
};
std::unordered_map<uint32_t, Wear> g_cars;  // by drawing
float g_own_dirt = 0;                       // the player's, which a new city does not wash
float g_seconds = 0;

struct Sent {
    float place[3], dirt;
    float axes[3][3];
    float low, high, half_long;
    float wheels[4][3], heat[4];
};
constexpr size_t kFloats = sizeof(Sent) / sizeof(float);
std::vector<Sent> g_sent;  // on the render thread

// for tests: MC3_WEAR="<dirt> <heat>" keeps every car so
bool Asked(float& dirt, float& heat) {
    static const char* const text = std::getenv("MC3_WEAR");
    return text && std::sscanf(text, "%f %f", &dirt, &heat) == 2;
}

void Drive(Wear& w, const Vec3& place, float passed) {
    const Vec3 way = place - w.place;
    const float went = std::sqrt(Dot(way, way));
    w.place = place;
    if (!w.known || went > kJump) {
        w.known = true;
        w.speed = 0;
        return;
    }
    const float before = w.speed;
    w.speed += (went / passed - w.speed) * (1 - std::exp(-passed / kSmoothed));
    const float loses = (before - w.speed) / passed;
    const float energy = loses > kBrakes && loses < kCrash ? (before * before - w.speed * w.speed) / 2 : 0;
    for (size_t i = 0; i < 4; i++)
        w.heat[i] = std::min(w.heat[i] * std::exp(-passed / kCools) + energy / kHeats[i % 2], kHottest);
    const float falls = weather::Falls();
    w.dirt += went / std::lerp(kDryWay, kWetWay, weather::Ground()) * (1 - falls) - falls * passed / kWashes;
    w.dirt = std::clamp(w.dirt, 0.0f, 1.0f);
}

}  // namespace

namespace car_wear {

bool Wanted() { return effects::g_brake_glow || effects::g_car_dirt; }

void Step(const Vec3& viewer) {
    if (!Wanted()) return;
    const float now = weather::Seconds(), passed = now - std::exchange(g_seconds, now);
    if (menus::InGarage()) {
        g_own_dirt = 0;
        g_cars.clear();
    }
    const std::vector<race_cars::Car> cars = race_cars::List();
    const race_cars::Car* own = race_cars::Followed(cars, viewer);
    std::vector<Sent> sent;
    float dirt = 0, heat = 0;
    const bool asked = Asked(dirt, heat);
    for (const race_cars::Car& car : cars) {
        auto [it, fresh] = g_cars.try_emplace(car.drawing);
        Wear& w = it->second;
        if (fresh && !menus::InGarage())
            w.dirt = &car == own ? g_own_dirt : kRivals * float(car.drawing / 64 % 101) / 100;
        w.seen = true;
        if (menus::InFrontEnd()) w.dirt = 0;
        if (passed > 0 && passed < 0.5f) Drive(w, car.place, passed);
        if (asked) w.dirt = dirt, w.heat.fill(heat);
        if (&car == own) g_own_dirt = w.dirt;
        const Vec3 to = car.place - viewer;
        if (Dot(to, to) > kFarthest * kFarthest) continue;
        Sent s{.place = {car.place[0], car.place[1], car.place[2]},
               .dirt = effects::g_car_dirt ? w.dirt : 0,
               .low = car.low[1],
               .high = car.high[1],
               .half_long = std::max(car.high[2], -car.low[2])};
        for (size_t i = 0; i < 3; i++) std::ranges::copy(car.axes[i], s.axes[i]);
        const std::vector<race_cars::Wheel> wheels = race_cars::Wheels(car);
        for (size_t i = 0; i < 4; i++) {
            const bool has = i < wheels.size();
            if (has) s.low = std::min(s.low, Dot(wheels[i].place - car.place, car.axes[1]) - wheels[i].radius * 0.5f);
            std::ranges::copy(has ? wheels[i].place : Vec3{0, -1000, 0}, s.wheels[i]);
            s.heat[i] = has && effects::g_brake_glow ? w.heat[i] : 0;
        }
        sent.push_back(s);
    }
    std::erase_if(g_cars, [](auto& it) { return !std::exchange(it.second.seen, false); });
    d3d::Post(scene::kCarWear, reinterpret_cast<const float*>(sent.data()), uint32_t(sent.size() * kFloats));
}

void Keep(const float* values, uint32_t count) {
    g_sent.resize(count / kFloats);
    if (!g_sent.empty()) std::memcpy(g_sent.data(), values, g_sent.size() * sizeof(Sent));
}

void Tell(const Vec3& piece, float (*registers)[4]) {
    constexpr float kOfWheel = 0.45f;                        // metres from its middle
    constexpr float kAside = 1.3f, kOver = 2, kMore = 0.5f;  // the middle of another car is never this near
    const Sent* car = nullptr;
    auto away = [&](const float (&place)[3]) {
        const Vec3 to = piece - Vec3{place[0], place[1], place[2]};
        return Dot(to, to);
    };
    for (const Sent& s : g_sent) {
        const Vec3 to = piece - Vec3{s.place[0], s.place[1], s.place[2]};
        auto along = [&](size_t i) {
            return std::abs(to[0] * s.axes[i][0] + to[1] * s.axes[i][1] + to[2] * s.axes[i][2]);
        };
        if (along(0) < kAside && along(1) < kOver && along(2) < s.half_long + kMore) car = &s;
    }
    for (size_t i = 0; i < kRegisters; i++)
        for (size_t k = i ? 0 : 1; k < 4; k++) registers[i][k] = 0;
    registers[4][0] = registers[4][1] = 1;
    if (!car) return;
    registers[0][1] = car->dirt;
    registers[0][3] = car->low;
    for (size_t i = 0; i < 3; i++) {
        std::copy_n(car->axes[i], 3, registers[1 + i]);
        registers[1 + i][3] =
            -(car->axes[i][0] * car->place[0] + car->axes[i][1] * car->place[1] + car->axes[i][2] * car->place[2]);
    }
    registers[4][0] = std::max(car->high - car->low, 0.5f);
    registers[4][1] = std::max(car->half_long, 1.0f);
    for (size_t i = 0; i < 4; i++) {
        if (away(car->wheels[i]) > kOfWheel * kOfWheel) continue;
        registers[0][2] = car->heat[i];
        registers[4][2] = 1;
    }
}

}  // namespace car_wear
