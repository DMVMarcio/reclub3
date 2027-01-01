// Where the lights are. The game keeps no list of them. Those of cars are read from their glows, all of which pass by one
// function as they are offered, before it decides how strong each is from where the camera stands: a headlight seen from
// behind has no glow, but lights the wall ahead. Lamps of the city are offered only while the camera sees them, and would
// light a car or not by where one looks: they are read from the city's props, which know theirs.
#include "game/light_sources.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/car_paint.h"
#include "game/city_lights.h"
#include "game/event_lights.h"
#include "game/light_beams.h"
#include "game/litter_pass.h"
#include "game/live_signs.h"
#include "game/mod_objects.h"
#include "game/low_mist.h"
#include "game/menus.h"
#include "game/puffs.h"
#include "game/race_cars.h"
#include "game/rain.h"
#include "xdk/hle.h"

using namespace kernel;
using namespace scene;
using light_sources::Light;

namespace {

// a glow: its colour and strength, and the matrix's last rows
constexpr uint32_t kColour = 0x0, kStrength = 0xC, kForward = 0x58, kPlace = 0x64;

// who offers it, by where the call returns
constexpr uint32_t kTrafficHead = 0x97637;
constexpr uint32_t kTrafficTail = 0x9781B, kTrafficBrake = 0x979EB, kRaceTail = 0x97216;

constexpr float kFar = 130, kFadeFrom = 90;  // metres from the camera
constexpr float kFaintest = 0.03f;
constexpr size_t kMost = 40;
constexpr float kLampFollow = 9;                    // see Light::follow; what stands on the street
constexpr size_t kMostShadows = 6;                  // street lamps that cast them, the nearest
constexpr float kShadowFar = 45, kShadowFade = 15;  // metres from the camera, and over which they come
constexpr float kPair = 2.4f;                       // metres between the two lamps of a car, which make one light

std::vector<Light> g_cars;  // lamps of cars, offered since the last call

Vec3 Read(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

// The city's props lie in lists, one for each cell of its grid and the first for those of none. A lamp that is out, as
// that of a pole knocked down, has no kLit
constexpr uint32_t kCity = 0x50715C, kParts = 0x507104, kProps = 4, kCellSize = 0x4B01A4;
constexpr uint32_t kColumns = 0x4D4, kRows = 0x4D8, kFirstColumn = 0x4DC, kFirstRow = 0x4E0;  // of the city
constexpr uint32_t kCells = 0x28;                                                             // of the props' part
constexpr uint32_t kNextProp = 0x8, kPropFlags = 0xC, kPropKind = 0x10, kShown = 0x80;
constexpr uint32_t kKindLamps = 0x97;  // a byte, how many
constexpr uint32_t kGetLamp = 0x24;    // in the vtable: thiscall(index)
constexpr uint32_t kFacing = 0x10, kPhase = 0x18, kLampKind = 0x1C, kLampFlags = 0x22, kLit = 4;
// what the lamps of a kind are like: colour and strength, then bytes, the last for a cone of light that hangs
constexpr uint32_t kLampColour = 0x60, kLampBits = 0x80, kLampHangs = 0x82, kLampSize = 0xA4;
constexpr uint8_t kBlinks = 1, kOneWay = 2;
constexpr uint32_t kGlows = 0x50710C, kAllStrength = 0xB0, kAllSize = 0xA4;  // the last of the city
constexpr uint32_t kBlinkTime = 0x53475C;

// The garage is a room of the city. Its props share a place and an angle, by the name each begins with, but for the
// marks of the tubes on its ceiling, which only have places: the tubes lie along the room
constexpr uint32_t kRoomProp = 0x465DB8;  // a vtable
constexpr uint32_t kPropAngle = 0x20, kKindName = 0xC;
constexpr std::string_view kRoom = "s_prop_garage_", kTubeMark = "s_prop_garage_glow";

bool Named(uint32_t kind, std::string_view start) {
    uint32_t name = R32(kind + kKindName);
    return name && std::string_view(&G<char>(name), start.size()) == start;
}

void AddLamp(uint32_t lamp, std::vector<Light>& out) {
    if (!(G<uint8_t>(lamp + kLampFlags) & kLit)) return;
    uint32_t kind = R32(lamp + kLampKind);
    uint8_t bits = G<uint8_t>(kind + kLampBits);
    float strength = G<float>(kind + kLampColour + 0xC) * G<float>(R32(kGlows) + kAllStrength);
    Vec3 place = Read(lamp);
    if (bits & kBlinks) {
        // as at 0xA0257: neighbours do not blink together
        strength *= std::cos((place[0] + place[2]) * G<float>(0x44E804) +
                             (G<float>(lamp + kPhase) + G<float>(0x44ABEC)) * G<float>(kBlinkTime));
    }
    if (!(strength > kFaintest)) return;
    Light light{.place = place, .colour = Read(kind + kLampColour) * strength, .city = 0.5f, .ground = 0.5f};
    light.reach = std::clamp(4 + 5 * G<float>(kind + kLampSize) * G<float>(R32(kCity) + kAllSize), 8.0f, 22.0f);
    light.core = 4;
    light.cone = light_sources::kAllAround;
    if (G<uint8_t>(kind + kLampHangs)) {
        light.direction = {0, -1, 0};
        light.cone = 0.2f;
        light.reach = 26;
        light.core = 9;
        light.follow = kLampFollow;
    } else if (bits & kOneWay) {
        light.direction = Read(lamp + kFacing) * -1;
        light.cone = 0.1f;
        light.reach = 8;
    }
    out.push_back(light);
}

void AddCity(X86Context& ctx, const Camera& camera, std::vector<Light>& out) {
    uint32_t city = R32(kCity), parts = R32(kParts), props = parts ? R32(parts + kProps * 4) : 0;
    uint32_t cells = props ? R32(props + kCells) : 0;
    if (!city || !cells) return;
    uint32_t kept = ctx.ecx;
    const bool in_garage = menus::InGarage();
    std::optional<float> room;
    std::vector<size_t> tubes;
    auto add = [&](int cell) {
        for (uint32_t prop = R32(cells + uint32_t(cell) * 4); prop; prop = R32(prop + kNextProp)) {
            if (!(G<uint8_t>(prop + kPropFlags) & kShown)) continue;
            uint32_t kind = R32(prop + kPropKind);
            int lamps = G<int8_t>(kind + kKindLamps);
            if (in_garage && !lamps && R32(prop) == kRoomProp && Named(kind, kRoom)) room = G<float>(prop + kPropAngle);
            const size_t before = out.size();
            for (int i = 0; i < lamps; i++) {
                ctx.ecx = prop;
                uint32_t lamp = CallGuest(ctx, R32(R32(prop) + kGetLamp), {uint32_t(i)});
                if (!lamp) continue;
                Vec3 to = Read(lamp) - camera.place;
                if (Dot(to, to) < kFar * kFar) AddLamp(lamp, out);
            }
            if (in_garage && out.size() > before && Named(kind, kTubeMark)) tubes.push_back(before);
        }
    };
    add(0);
    float size = G<float>(kCellSize);
    int columns = G<int32_t>(city + kColumns), rows = G<int32_t>(city + kRows);
    auto first = [&](int axis, uint32_t from, float by) {
        return int(std::floor((camera.place[axis] + by) / size)) - G<int32_t>(city + from);
    };
    int last_x = std::min(first(0, kFirstColumn, kFar), columns - 1),
        last_z = std::min(first(2, kFirstRow, kFar), rows - 1);
    for (int z = std::max(first(2, kFirstRow, -kFar), 0); z <= last_z; z++)
        for (int x = std::max(first(0, kFirstColumn, -kFar), 0); x <= last_x; x++)
            if (int cell = z * columns + x; cell > 0) add(cell);
    ctx.ecx = kept;
    if (!room) return;
    for (size_t tube : tubes) {
        out[tube].cone = light_sources::kTube;
        out[tube].direction = {std::cos(*room), 0, -std::sin(*room)};
    }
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
constexpr float kHeadlightFollow = 45;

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
            .follow = kHeadlightFollow};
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
    if (!(strength > kFaintest)) return;
    Vec3 place = Read(glow + kPlace), direction = Read(glow + kForward) * -1;
    Vec3 colour = Read(glow + kColour) * strength;
    if (from == kTrafficHead) AddCarLight(Headlights(place, direction, colour));
    if (from == kTrafficTail || from == kTrafficBrake || from == kRaceTail)
        AddCarLight(Taillights(place, direction, colour));
    if (event_lights::Wanted() && event_lights::IsLightBar())
        g_cars.push_back(event_lights::LightBar(place, direction, colour));
}

// the headlights of the race's cars have no glow of the same kind: they are at the front of the car's box
void AddRaceCars(const Camera& camera, std::vector<Light>& out) {
    if (menus::InGarage()) return;  // their lamps are off
    const std::vector<race_cars::Car> cars = race_cars::List();
    const race_cars::Car* own = race_cars::Followed(cars, camera.place);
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
    if (city_lights::Wanted() || light_beams::Wanted() || car_paint::Wanted() || puffs::Wanted() || rain::Wanted() ||
        litter_pass::Wanted() || low_mist::Wanted())
        Offer(R32(ctx.esp), R32(ctx.esp + 4));
    __imp__sub_00095F50(ctx, base);
}

namespace light_sources {

bool IsHeadlight(const Light& light) { return light.follow == kHeadlightFollow; }

std::vector<Light> Take(X86Context& ctx, const Camera& camera) {
    std::vector<Light> all;
    all.swap(g_cars);
    event_lights::Add(all);
    AddRaceCars(camera, all);
    AddCity(ctx, camera, all);
    live_signs::Add(camera, all);
    mod_objects::AddLights(all);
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

Light SeenBy(const Camera& c, Light light) {
    auto seen = [&](const Vec3& v) { return Vec3{Dot(v, c.right), Dot(v, c.up), Dot(v, c.back)}; };
    light.place = seen(light.place - c.place);
    light.direction = seen(light.direction);
    return light;
}

void Put(const Camera& c, Light light, std::vector<float>& out) {
    light = SeenBy(c, light);
    const float* floats = reinterpret_cast<const float*>(&light);
    out.insert(out.end(), floats, floats + sizeof(light) / sizeof(float));
}

bool Bounds(const view::View& v, const Light& light, int32_t rect[4]) {
    float low[2] = {1e9f, 1e9f}, high[2] = {-1e9f, -1e9f};
    int behind = 0;
    for (int i = 0; i < 8; i++) {
        float at[3];
        for (int j = 0; j < 3; j++) at[j] = light.place[j] + (i >> j & 1 ? light.reach : -light.reach);
        float away = -at[2];
        if (away < 0.2f) {
            behind++;
            continue;
        }
        float slopes[2] = {v.wide, v.high};
        for (int j = 0; j < 2; j++) {
            float pixel = v.middle[j] + at[j] / away / slopes[j] * v.scale[j];
            low[j] = std::min(low[j], pixel), high[j] = std::max(high[j], pixel);
        }
    }
    if (behind) return behind < 8;
    for (int j = 0; j < 2; j++) {
        rect[j] = int32_t(std::clamp(std::floor(low[j]), float(rect[j]), float(rect[j + 2])));
        rect[j + 2] = int32_t(std::clamp(std::ceil(high[j]), float(rect[j]), float(rect[j + 2])));
    }
    return rect[0] < rect[2] && rect[1] < rect[3];
}

}  // namespace light_sources
