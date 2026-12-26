// Where the lights are. The game keeps no list of them: it has glows, drawn where a lamp is, and each part of the city
// offers its own as it is drawn. All pass by one function, which decides how strong each is from where the camera
// stands, and it is there that they are read: a headlight seen from behind has no glow, but lights the wall ahead.
#include "game/light_sources.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/car_paint.h"
#include "game/city_lights.h"
#include "game/race_cars.h"
#include "xdk/hle.h"

using namespace kernel;
using namespace scene;
using light_sources::Light;

namespace {

// a glow: its colour and strength, the matrix's last rows, its size, and what it is like
constexpr uint32_t kColour = 0x0, kStrength = 0xC, kForward = 0x58, kPlace = 0x64, kSize = 0x70;
constexpr uint32_t kOneWay = 0xA4, kShape = 0xA7;  // bytes; shape 8: a cone of light hangs from it

// who offers it, by where the call returns
constexpr uint32_t kCityLamp = 0x99B89, kTrafficHead = 0x97637;
constexpr uint32_t kTrafficTail = 0x9781B, kTrafficBrake = 0x979EB, kRaceTail = 0x97216;

constexpr float kFar = 130, kFadeFrom = 90;  // metres from the camera
constexpr float kRemembered = 50;            // a lamp behind the camera, which the game leaves out
constexpr size_t kMost = 40;
constexpr float kLampFollow = 9;                    // see Light::follow; what stands on the street
constexpr size_t kMostShadows = 6;                  // street lamps that cast them, the nearest
constexpr float kShadowFar = 45, kShadowFade = 15;  // metres from the camera, and over which they come
constexpr float kPair = 2.4f;                       // metres between the two lamps of a car, which make one light

struct Lamp {
    Light light;
    float level;
    bool offered;
};
std::unordered_map<uint64_t, Lamp> g_lamps;  // of the city, by place
std::vector<Light> g_cars;                   // lamps of cars, offered since the last call

Vec3 Read(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

uint64_t Key(const Vec3& p) {
    uint64_t key = 0;
    for (float f : p) key = key << 21 | (uint64_t(int64_t(std::lround(f * 4))) & 0x1FFFFF);
    return key;
}

void AddLamp(uint32_t glow, float strength) {
    Light light{.place = Read(glow + kPlace), .colour = Read(glow + kColour) * strength, .city = 0.5f, .ground = 0.5f};
    float size = G<float>(glow + kSize);
    light.reach = std::clamp(4 + 5 * size, 8.0f, 22.0f);
    light.core = 4;
    light.cone = light_sources::kAllAround;
    if (G<uint8_t>(glow + kShape) & 8) {
        light.direction = {0, -1, 0};
        light.cone = 0.2f;
        light.reach = 26;
        light.core = 9;
        light.follow = kLampFollow;
    } else if (G<uint8_t>(glow + kOneWay)) {
        light.direction = Read(glow + kForward) * -1;
        light.cone = 0.1f;
        light.reach = 8;
    }
    auto [it, fresh] = g_lamps.try_emplace(Key(light.place), Lamp{light, 0, true});
    if (fresh) return;
    it->second.light = light;
    it->second.offered = true;
}

void AddCarLight(const Light& light) {
    if (!g_cars.empty()) {
        Light& last = g_cars.back();
        Vec3 apart = light.place - last.place;
        if (last.cone == light.cone && Dot(apart, apart) < kPair * kPair &&
            Dot(last.direction, light.direction) > 0.9f) {
            last.place = (last.place + light.place) * 0.5f;
            for (int i = 0; i < 3; i++) last.colour[i] = std::max(last.colour[i], light.colour[i]);
            return;
        }
    }
    g_cars.push_back(light);
}

// The road is dark, and headlights only graze it: at its true share it would stay black beside a bright wall. The game
// lights it for the player's car alone, faintly and as a flat patch, which counts for a part of this
constexpr float kRoadShare = 0.6f, kPlayerRoadShare = 1.5f;

Light Headlights(const Vec3& place, const Vec3& direction, const Vec3& colour) {
    Vec3 down = direction + Vec3{0, -0.05f, 0};
    return {.place = place,
            .reach = 45,
            .colour = colour * 2.0f,
            .city = 1,
            .direction = down,
            .cone = 0.55f,
            .ground = kRoadShare,
            .core = 9,
            .casts = effects::g_headlight_shadows ? 1.0f : 0.0f,
            .follow = 45};
}

Light Taillights(const Vec3& place, const Vec3& direction, const Vec3& colour) {
    return {.place = place,
            .reach = 6,
            .colour = colour * 2.0f,
            .city = 1,
            .direction = direction,
            .cone = 0.0f,
            .ground = 1,
            .core = 1.2f};
}

void Offer(uint32_t from, uint32_t glow) {
    float strength = G<float>(glow + kStrength);
    if (!(strength > 0.03f)) return;
    if (from == kCityLamp) return AddLamp(glow, strength);
    Vec3 place = Read(glow + kPlace), direction = Read(glow + kForward) * -1;
    Vec3 colour = Read(glow + kColour) * strength;
    if (from == kTrafficHead) AddCarLight(Headlights(place, direction, colour));
    if (from == kTrafficTail || from == kTrafficBrake || from == kRaceTail)
        AddCarLight(Taillights(place, direction, colour));
}

// the headlights of the race's cars have no glow of the same kind: they are at the front of the car's box
void AddRaceCars(const Camera& camera, std::vector<Light>& out) {
    const race_cars::Car* own = nullptr;
    std::vector<race_cars::Car> cars = race_cars::List();
    float nearest = 12;
    for (const race_cars::Car& car : cars) {
        Vec3 to = car.place - camera.place;
        float distance = std::sqrt(Dot(to, to));
        if (distance < nearest) nearest = distance, own = &car;
    }
    for (const race_cars::Car& car : cars) {
        Vec3 middle = (car.low + car.high) * 0.5f;
        middle[1] = 0.65f;
        middle[2] = car.low[2] - 0.1f;
        Vec3 place = car.place;
        for (int i = 0; i < 3; i++) place = place + car.axes[i] * middle[i];
        Light light = Headlights(place, car.axes[2] * -1, {1, 0.93f, 0.84f});
        if (&car == own && effects::g_headlights) light.ground = kPlayerRoadShare;
        out.push_back(light);
    }
}

// how much of the picture it can change; 0 when it reaches none of it
float Weight(const Camera& c, Light& light) {
    Vec3 to = light.place - c.place;
    float distance = std::sqrt(Dot(to, to)), ahead = -Dot(to, c.back);
    if (!(distance < kFar) || ahead < -light.reach) return 0;
    float slope = std::max(c.wide, c.high) * 1.2f;
    if (std::hypot(Dot(to, c.right), Dot(to, c.up)) > (ahead + light.reach) * slope + light.reach * 2) return 0;
    light.colour = light.colour * std::clamp((kFar - distance) / (kFar - kFadeFrom), 0.0f, 1.0f);
    float bright = std::max({light.colour[0], light.colour[1], light.colour[2]});
    return bright * light.reach / std::max(distance, light.reach * 0.5f);
}

// the nearest street lamps cast shadows, which come and go little by little
void CastShadows(const Camera& c, std::vector<Light>& lights) {
    if (!effects::g_lamp_shadows && !ray_tracing::Shadows()) return;
    std::vector<std::pair<float, Light*>> lamps;
    for (Light& light : lights) {
        if (light.follow != kLampFollow) continue;
        Vec3 to = light.place - c.place;
        lamps.push_back({std::sqrt(Dot(to, to)), &light});
    }
    std::sort(lamps.begin(), lamps.end());
    float far = lamps.size() > kMostShadows ? std::min(lamps[kMostShadows].first, kShadowFar) : kShadowFar;
    for (auto [distance, light] : lamps) light->casts = std::clamp((far - distance) / kShadowFade, 0.0f, 1.0f);
}

}  // namespace

// how strong a glow is from where the camera stands, thiscall(glow)
X86_EXTERN_FUNC(__imp__sub_00095F50);
X86_FUNC(sub_00095F50) {
    if (city_lights::Wanted() || car_paint::Wanted()) Offer(R32(ctx.esp), R32(ctx.esp + 4));
    __imp__sub_00095F50(ctx, base);
}

namespace light_sources {

std::vector<Light> Take(const Camera& camera) {
    static auto before = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    float step = std::min(std::chrono::duration<float>(now - before).count() * 4, 1.0f);
    before = now;

    std::vector<Light> all;
    all.swap(g_cars);
    AddRaceCars(camera, all);
    for (auto it = g_lamps.begin(); it != g_lamps.end();) {
        Lamp& lamp = it->second;
        Vec3 to = lamp.light.place - camera.place;
        float distance = std::sqrt(Dot(to, to));
        // one that went out of the picture still shines; one in it that is no longer offered went out, or blinks
        bool on = lamp.offered || (distance < kRemembered && -Dot(to, camera.back) < distance * 0.6f);
        lamp.level = std::clamp(lamp.level + (on ? step : -step), 0.0f, 1.0f);
        lamp.offered = false;
        if (lamp.level == 0 || distance > kFar * 1.2f) {
            it = g_lamps.erase(it);
            continue;
        }
        all.push_back(lamp.light);
        all.back().colour = lamp.light.colour * lamp.level;
        ++it;
    }
    return all;
}

std::vector<Light> Seen(const Camera& camera, std::vector<Light> all) {
    std::vector<std::pair<float, size_t>> order;
    for (size_t i = 0; i < all.size(); i++)
        if (float weight = Weight(camera, all[i]); weight > 0.02f) order.push_back({weight, i});
    std::sort(order.begin(), order.end(), std::greater<>());
    if (order.size() > kMost) {
        // the last ones fade, or they would come and go as others take their place
        float cut = order[kMost].first;
        order.resize(kMost);
        for (auto [weight, i] : order) all[i].colour = all[i].colour * std::min((weight - cut) / cut, 1.0f);
    }
    std::vector<Light> out;
    for (auto [weight, i] : order) out.push_back(all[i]);
    CastShadows(camera, out);
    return out;
}

}  // namespace light_sources
