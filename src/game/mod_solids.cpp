#include "game/mod_solids.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "modding/runtime.h"
#include "modding/solids.h"

using modding::Car;
using modding::Dot;
using modding::operator+, modding::operator-, modding::operator*;
using modding::Object;
using modding::Vec3;

namespace mod_solids {

namespace {

constexpr float kToldAgain = 0.5f;                // seconds between two tellings of the same two
constexpr float kWheels = 0.25f, kSlopes = 0.8f;  // metres over the road up to which the wheels climb an edge, a slope
std::map<std::pair<uint32_t, uint32_t>, float> g_told;
float g_clock = 0;

bool Tell(uint32_t object, bool person, uint32_t other, float speed) {
    float& when = g_told.try_emplace({object, other << 1 | uint32_t(person)}, -1e9f).first->second;
    const bool fresh = g_clock - when > kToldAgain;
    when = g_clock;
    if (fresh) modding::Collided(object, person, other, speed);
    return fresh;
}

// balls along the car, as wide as it
struct Deepest {
    modding::Touch touch;
    Vec3 at{};
};
Deepest TouchOf(const Object& o, const Car& car, float seconds) {
    Deepest out;
    const modding::Above above{car.place, car.up, kWheels, kSlopes};
    const float radius = std::clamp((car.high[0] - car.low[0]) * 0.5f, 0.3f, 1.5f);
    const float from = std::min(car.low[2] + radius, 0.0f), to = std::max(car.high[2] - radius, 0.0f);
    for (float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        const Vec3 at =
            car.place + car.up * std::max(car.low[1] + radius * 0.7f, 0.5f) - car.ahead * (from + (to - from) * t);
        modding::Touch touch = modding::Touches(o, at, radius, &above);
        // so fast that it may have gone through a wall since the last time
        const Vec3 way = (car.velocity - o.velocity) * seconds;
        if (Vec3 facing{}; touch.depth <= 0 && Dot(way, way) > radius * radius * 0.5f)
            if (const float share = modding::Meets(o, at - way, at, facing); share <= 1 && std::abs(facing[1]) < 0.7f)
                touch = {radius - Dot(way * (1 - share), facing), facing, at - way * (1 - share)};
        if (touch.depth > out.touch.depth) out = {touch, at};
    }
    return out;
}

// what moves takes along who stands on it
void Carry(modding::World& world, const Object& o, const Car& car, float seconds) {
    Vec3 way = o.velocity * seconds, facing{};
    way[1] = 0;  // the wheels see to that
    if (car.kind == Car::kOther || Dot(way, way) < 1e-8f) return;
    if (modding::Meets(o, car.place + car.up, car.place - car.up * 0.4f, facing) > 1 || facing[1] < 0.5f) return;
    world.Put(car, car.place + way, car.ahead, car.up);
}

void Meet(modding::World& world, const Object& o, const Car& car, float seconds) {
    const Deepest hit = TouchOf(o, car, seconds);
    if (hit.touch.depth <= 0) return;
    Vec3 out = hit.touch.out;
    // the street holds it from below: pushed down it goes to the side
    if (out[1] < 0) {
        const Vec3 away = car.place - o.place;
        out = {away[0], 0, away[2]};
        const float length = std::sqrt(Dot(out, out));
        out = length > 0.01f ? out * (1 / length) : Vec3{1, 0, 0};
    }
    const float closing = -Dot(car.velocity - o.velocity, out);
    Tell(o.id, false, car.id, std::max(closing, 0.0f));
    const float moves = std::sqrt(Dot(o.velocity, o.velocity));
    if (car.kind == Car::kTraffic && closing < 0.5f && hit.touch.depth < 0.05f) return;
    Vec3 velocity = car.velocity, spin = car.spin;
    if (closing > 0) {
        // what moves throws it, what stands stops it
        const float thrown = closing * 1.15f + moves * 0.5f * o.push;
        velocity = velocity + out * thrown + Vec3{0, std::min(moves * 0.35f * o.push, 12.0f), 0};
        const Vec3 arm = hit.at - car.place;
        const Vec3 turn{arm[1] * out[2] - arm[2] * out[1], arm[2] * out[0] - arm[0] * out[2],
                        arm[0] * out[1] - arm[1] * out[0]};
        spin = spin + turn * std::min(thrown * 0.15f, 3.0f);
    }
    if (hit.touch.depth > 0.02f && car.kind != Car::kOther)
        world.Put(car, car.place + out * std::min(hit.touch.depth, 1.0f), car.ahead, car.up);
    world.SetVelocity(car, velocity, spin);
}

}  // namespace

void Forget() {
    g_told.clear();
    g_clock = 0;
}

void Step(modding::World& world, float seconds) {
    g_clock += seconds;
    const bool any =
        std::ranges::any_of(modding::All(), [](const Object& o) { return o.solid.shape != modding::Solid::kNone; });
    if (!any) return;
    const std::vector<Car> cars = world.Cars();
    const std::vector<modding::Person> people = world.People();
    for (const Object& o : modding::All()) {
        if (o.solid.shape == modding::Solid::kNone) continue;
        for (const Car& car : cars) Carry(world, o, car, seconds), Meet(world, o, car, seconds);
        for (const modding::Person& person : people) {
            const modding::Touch touch = modding::Touches(o, person.place + Vec3{0, 0.9f, 0}, 0.3f);
            const float fast = std::sqrt(Dot(o.velocity, o.velocity));
            if (touch.depth <= 0 || fast < 0.8f) continue;
            if (Tell(o.id, true, person.id, fast))
                world.Knock(person, o.velocity * std::min(o.push, 3.0f) + touch.out * 2 + Vec3{0, 1.5f, 0});
        }
    }
}

}  // namespace mod_solids
