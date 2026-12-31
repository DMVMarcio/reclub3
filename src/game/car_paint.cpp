// The console mixes one picture of the city, a grey one, into every painted panel at nearly the same strength, which
// leaves the colour milky, and no lamp shines on a car. Here the reflection is weak where a panel is seen straight and
// strong where it is grazed, as under a clear coat, and each lamp around shines on it, in a sharp spot of its own colour
// and a wide one of the paint's.
//
// The game has a class for each material and draws each piece of a car by its class: that names the material, and the
// draw takes the name along in a register that only people's bones use. The shaders are the console's, written to at
// their ends: the vertex program hands on which way the surface faces and where it is, for each pixel to be lit.
#include "game/car_paint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>
#include <vector>

#include "common/effects.h"
#include "game/car_damage_hlsl.h"
#include "game/car_paint_hlsl.h"
#include "game/car_wear.h"
#include "game/city_mirror.h"
#include "game/glass_damage_hlsl.h"
#include "game/menus.h"
#include "game/weather.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;
using namespace scene;
using light_sources::Light;

namespace {

enum Material : uint32_t { kOther, kPaint, kCarbon, kChrome, kGlass, kPlastic, kRubber, kLamp, kMaterialCount };

struct Class {
    uint32_t vtable;
    Material material;
};
// those of 0x1BED20, which makes a material by its name. Hoods, decals and the casings of tail lamps have another inside
constexpr Class kClasses[] = {
    {0x467888, kPaint},    // carpaint
    {0x4679F0, kPaint},    // carpaint_novinyl
    {0x468650, kPaint},    // ambient_body, of the traffic
    {0x4679A8, kCarbon},   // carbon_fiber
    {0x467960, kChrome},   // chrome
    {0x467FB8, kChrome},   // exhaust_chrome
    {0x468000, kChrome},   // masked_chrome
    {0x468530, kChrome},   // aa_chrome
    {0x4680D8, kChrome},   // more_chrome_wheel
    {0x468128, kChrome},   // more_chrome_wheel_hi_lod
    {0x468170, kChrome},   // more_chrome_wheel_hi_lod_aa
    {0x4681B8, kChrome},   // tex_overlay_chrome_wheel_hi_lod
    {0x468200, kChrome},   // single_pass_wheel
    {0x468250, kChrome},   // davin_speed_reflector_insert
    {0x468090, kChrome},   // brake_rotor
    {0x467A50, kGlass},    // car_window
    {0x467F28, kGlass},    // colored_glass
    {0x4684E8, kPlastic},  // aa_trim
    {0x4682F0, kPlastic},  // default_shiny and default_shiny_rim
    {0x468048, kPlastic},  // brake_caliper
    {0x468578, kPlastic},  // lit_textured
    {0x4683C8, kRubber},   // rubber
    {0x467B20, kRubber},   // tire
    {0x467EE0, kLamp},     // emissive_headlight
    {0x467DC0, kLamp},     // emissive_taillight
    {0x467E08, kLamp},     // emissive_brakelight
    {0x467E50, kLamp},     // emissive_thirdbrakelight
    {0x467E98, kLamp},     // emissive_reverselight
};

Material Find(uint32_t vtable) {
    for (const Class& c : kClasses)
        if (c.vtable == vtable) return c.material;
    return kOther;
}

// registers of the vertex programs, D3D's and 96: cars leave free those that hold the bones of people
constexpr size_t kMark = 0, kEye = 1, kFirstLight = 2, kState = 50, kSeenFrom = 55,
                 kWorld = 96 + 38;  // the last, rows of the piece's matrix
constexpr size_t kLightRegisters = 3, kMostLights = 16;
static_assert(kFirstLight + kLightRegisters * kMostLights <= kState && kState < 58, "58 and 59 are the viewport");
static_assert(kState + car_wear::kRegisters <= kSeenFrom);
constexpr float kMarked = 4096;  // more than a bone's matrix ever has there

// a draw's variant: the material, and which of the settings are on
constexpr uint32_t kFirstVariant = 0x100, kCoat = 0x10, kShine = 0x20, kWet = 0x40, kRoom = 0x80, kDamage = 0x200,
                   kBroken = 0x400, kDirt = 0x800, kDisc = 0x1000, kCity = 0x2000, kMaterialBits = 0xF;
constexpr uint32_t kCityStage = 14;  // the first of two bits: the stage with the city's picture
// how much of it the console's share is taken from. It is laid over the paint, not added to it, so that a dark street
// would put the car's own colour out.
constexpr const char* kCityShare = "lerp(0.15, 0.5, saturate(max(car_city.r, max(car_city.g, car_city.b)) * 2.5))";

// The game breaks all windows of a car at once, by drawing them with car_window_blank_dmg in place of a clear texture
constexpr uint32_t kCracksFormat = 0xF, kCracksSize = 256, kCracksHashed = 4096;  // DXT5, and bytes of it that tell it
constexpr uint64_t kCracks = 0x6C30DF5A279D1927;

// Each vertex of a body has its zone, and register 118 on how far those are bent, in w: the rest of these registers is
// unused, and takes how scratched they are. `[[[drawing + kCar] + kLooks] + kCustom]` keeps both, see game-internals.md
constexpr uint32_t kCar = 0x4, kLooks = 0xC, kCustom = 0x2F0, kZones = 0x1828, kScratched = 0x2308, kZoneSize = 0x34;
constexpr size_t kMostZones = 16, kZoneRegister = 118;
// The picture over the paint holds the vinyl, and the game copies the zones of a scratched one into it: a byte for each
// zone copied and to copy, one for a car with a picture of its own, and one that has the clean picture made again
constexpr uint32_t kCopied = 0x262C, kToCopy = 0x263C, kOwnPicture = 0x121D, kMakeClean = 0x3132;

constexpr uint32_t kRotor = 0x468090;  // the class of a brake's disc, chrome like others

constexpr float kGlow = 0.8f;    // the most the lit city shows in the paint
constexpr float kGlowFrom = 90;  // metres, of the lamps that make it: many, for it to change little as cars move
constexpr float kShows = 1.5f;   // times its reach, how far a lamp shines on a car
constexpr size_t kSent = 64;     // lights
constexpr float kBlown = 45, kMoved = 120;  // metres a second: water flies back, and the camera only jumped
constexpr uint32_t kSentFloats = 12,
                   kHeadFloats = 6;  // of each, and before them: the eye, seconds, rain and the garage

struct Lamp {
    Vec3 place;
    float reach;
    Vec3 colour;
    float core;
    Vec3 direction;
    float cone;
};
static_assert(sizeof(Lamp) == kSentFloats * sizeof(float));

// on the game's thread
Material g_material = kOther;  // of the piece being drawn
bool g_disc = false;           // which is a brake's disc
bool g_in_view = false, g_changed = false;
std::array<float, kMostZones> g_scratched{};  // of the car being drawn
bool g_scratched_new = false;
std::array<float, 4> g_kept;
std::vector<Light> g_lights;

// on the render thread
Vec3 g_eye;
float g_seconds = 0;
float g_run = 0, g_fast = 0;  // of the water on them: seconds it ran for, and 0 to 1 how much it is blown back
float g_rains = 0;            // how wet they are, 0 to 1
bool g_in_room = false;       // the garage
std::vector<Lamp> g_lamps;
std::array<std::array<float, 4>, kLightRegisters * kMostLights> g_near;  // those that matter most to a car
Vec3 g_near_to;
uint32_t g_near_count = 0;
Vec3 g_near_glow;  // the colour of their light together
bool g_near_known = false;

// replaces one text once, false when it is not there
bool Put(std::string& in, std::string_view what, std::string_view by) {
    size_t at = in.find(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

// how much a lamp matters to a place
float Weight(const Lamp& lamp, const Vec3& place) {
    Vec3 to = lamp.place - place;
    float away = std::sqrt(Dot(to, to)), bright = std::max({lamp.colour[0], lamp.colour[1], lamp.colour[2]});
    float end = std::max(1 - away / (lamp.reach * kShows), 0.0f);
    return bright * end * end / (1 + away * away / (lamp.core * lamp.core));
}

void ChooseNear(const Vec3& place) {
    std::vector<std::pair<float, const Lamp*>> order;
    for (const Lamp& lamp : g_lamps)
        if (float weight = Weight(lamp, place); weight > 0.002f) order.push_back({weight, &lamp});
    std::sort(order.begin(), order.end(), std::greater<>());
    g_near_glow = {};
    for (const Lamp& lamp : g_lamps) {
        Vec3 to = lamp.place - place;
        float end = std::max(1 - std::sqrt(Dot(to, to)) / kGlowFrom, 0.0f);
        // a car's own move with it, and those of others pass by
        if (lamp.direction[1] < -0.9f || lamp.cone < -1) g_near_glow = g_near_glow + lamp.colour * (end * end);
    }
    float most = std::max({g_near_glow[0], g_near_glow[1], g_near_glow[2], 0.001f});
    g_near_glow = g_near_glow * (kGlow / (most + 1));
    // the last ones fade, or they would come and go as others take their place
    float cut = order.size() > kMostLights ? order[kMostLights].first : 0;
    g_near_count = uint32_t(std::min(order.size(), kMostLights));
    for (size_t i = 0; i < g_near_count; i++) {
        auto [weight, lamp] = order[i];
        float level = cut > 0 ? std::min((weight - cut) / cut, 1.0f) : 1;
        Vec3 colour = lamp->colour * level;
        g_near[i * 3] = {lamp->place[0], lamp->place[1], lamp->place[2], lamp->reach};
        g_near[i * 3 + 1] = {colour[0], colour[1], colour[2], lamp->core};
        g_near[i * 3 + 2] = {lamp->direction[0], lamp->direction[1], lamp->direction[2], lamp->cone};
    }
    g_near_to = place;
    g_near_known = true;
}

bool Rains() { return effects::g_rain && effects::g_wet_cars && weather::Cars() > 0.02f && !menus::InGarage(); }

bool HoldsWater(uint32_t material) { return material != kOther && material != kChrome && material != kRubber; }

// The car that is looked at goes as fast as the camera, near enough for its water
void Blow(const Vec3& eye, float seconds) {
    const Vec3 went = eye - std::exchange(g_eye, eye);
    const float passed = seconds - std::exchange(g_seconds, seconds);
    if (!(passed > 0) || passed > 0.5f) return;
    const float speed = std::sqrt(Dot(went, went)) / passed;
    if (speed < kMoved) g_fast += (std::min(speed / kBlown, 0.95f) - g_fast) * (1 - std::exp(-passed / 0.6f));
    g_run = std::fmod(g_run + passed * (1 + 4 * g_fast), 600.0f);
}

bool Cracked(const gpu::State& state) {
    gpu::TextureDesc d;
    return gpu::DescribeStage(state, 0, d) && d.format == kCracksFormat && d.width == kCracksSize &&
           d.height == kCracksSize && gpu::Hash(kernel::HostPtr(d.data), kCracksHashed) == kCracks;
}

}  // namespace

// a piece is about to be drawn by its material's class
void DrawMaterial(X86Context& ctx, uint8_t*) {
    g_material = Find(R32(ctx.ecx));
    g_disc = R32(ctx.ecx) == kRotor;
}
void MaterialDrawn(X86Context&, uint8_t*) { g_material = kOther; }

// how far the zones of a car are bent goes to the vertex programs: thiscall()
X86_EXTERN_FUNC(__imp__sub_000F9D00);
X86_FUNC(sub_000F9D00) {
    const uint32_t custom = R32(R32(R32(ctx.ecx + kCar) + kLooks) + kCustom);
    const size_t count = std::min<size_t>(R32(custom + kZones), kMostZones);
    g_scratched = {};
    for (size_t i = 0; i < count; i++) g_scratched[i] = GF(custom + kScratched + uint32_t(i) * kZoneSize);
    __imp__sub_000F9D00(ctx, base);
    g_scratched_new = true;
}

// copies the zones scratched since the last time: thiscall(). They wait while ours are drawn, over the clean picture
X86_EXTERN_FUNC(__imp__sub_000F2900);
X86_FUNC(sub_000F2900) {
    const uint32_t custom = ctx.ecx;
    if (!effects::g_car_damage) {
        if (G<uint8_t>(custom + kMakeClean) && G<uint8_t>(custom + kOwnPicture)) return Return(ctx, 0, 0);
        return __imp__sub_000F2900(ctx, base);
    }
    for (uint32_t i = 0; i < kMostZones; i++) {
        if (!G<uint8_t>(custom + kCopied + i)) continue;
        G<uint8_t>(custom + kCopied + i) = 0;
        G<uint8_t>(custom + kToCopy + i) = 1;
        G<uint8_t>(custom + kMakeClean) = 1;
    }
    Return(ctx, 0, 0);
}

namespace car_paint {

bool Wanted() {
    return effects::g_car_paint || effects::g_car_shine || effects::g_car_damage || effects::g_broken_glass ||
           Rains() || car_wear::Wanted() || city_mirror::Wanted();
}

void Keep(std::vector<Light> lights) { g_lights = std::move(lights); }

void SendBegin(const scene::Camera& camera) {
    g_in_view = true;
    std::vector<std::pair<float, const Light*>> order;
    for (const Light& light : g_lights) {
        Vec3 to = light.place - camera.place;
        order.push_back({Dot(to, to), &light});
    }
    size_t count = std::min(order.size(), kSent);
    std::partial_sort(order.begin(), order.begin() + ptrdiff_t(count), order.end());
    std::vector<float> values(camera.place.begin(), camera.place.end());
    values.push_back(weather::Seconds());
    values.push_back(Rains() ? weather::Cars() : 0);
    values.push_back(menus::InGarage() ? 1.0f : 0.0f);
    for (size_t i = 0; i < count; i++) {
        const Light& l = *order[i].second;
        float length = std::sqrt(Dot(l.direction, l.direction));
        Lamp lamp{l.place, l.reach, l.colour, l.core, length > 0 ? l.direction * (1 / length) : l.direction, l.cone};
        const float* floats = reinterpret_cast<const float*>(&lamp);
        values.insert(values.end(), floats, floats + kSentFloats);
    }
    d3d::Post(scene::kCarPaint, values.data(), uint32_t(values.size()));
}

void SendEnd() { g_in_view = false; }

void BeforeDraw(gpu::State& state) {
    if (g_scratched_new)
        for (size_t i = 0; i < kMostZones; i++) state.vsc[kZoneRegister + i][0] = g_scratched[i];
    g_scratched_new = false;
    g_changed = g_in_view && g_material != kOther && (state.vs_handle & 1) && Wanted();
    if (!g_changed) return;
    g_kept = state.vsc[kMark];
    const bool broken = effects::g_broken_glass && g_material == kGlass && Cracked(state);
    state.vsc[kMark] = {kMarked + float(g_material), broken ? 1.0f : 0.0f, g_disc ? 1.0f : 0.0f, 0};
}

void AfterDraw(gpu::State& state) {
    if (g_changed) state.vsc[kMark] = g_kept;
    g_changed = false;
}

void Begin(const float* values, uint32_t count) {
    g_lamps.clear();
    g_near_known = false;
    if (count < kHeadFloats) return;
    Blow({values[0], values[1], values[2]}, values[3]);
    g_rains = values[4];
    g_in_room = values[5] > 0;
    g_lamps.resize((count - kHeadFloats) / kSentFloats);
    std::memcpy(g_lamps.data(), values + kHeadFloats, g_lamps.size() * sizeof(Lamp));
}

scene::Vec3 Eye() { return g_eye; }

uint32_t Variant(const gpu::State& state) {
    float mark = state.vsc[kMark][0] - kMarked;
    if (!(state.vs_handle & 1) || !(mark >= 1 && mark < float(kMaterialCount))) return 0;
    const int city = g_in_room ? -1 : city_mirror::Stage(state, uint32_t(mark) == kRubber);
    return kFirstVariant | uint32_t(mark) | (city >= 0 ? kCity | uint32_t(city) << kCityStage : 0) |
           (effects::g_car_paint ? kCoat : 0) | (effects::g_car_shine ? kShine : 0) |
           (g_rains > 0 && HoldsWater(uint32_t(mark)) ? kWet : 0) | (g_in_room ? kRoom : 0) |
           (effects::g_car_damage && uint32_t(mark) == kPaint ? kDamage : 0) | (state.vsc[kMark][1] > 0 ? kBroken : 0) |
           (effects::g_car_dirt && !g_in_room ? kDirt : 0) |
           (effects::g_brake_glow && !g_in_room && state.vsc[kMark][2] > 0 ? kDisc : 0);
}

std::string Vertex(std::string hlsl) {
    // programs without a normal light nothing: their pieces stay as they are, as COLOR3's w of 0 says
    if (hlsl.find("float4 v2;") == std::string::npos) return hlsl;
    // a body that bends: where it is then, how far it is bent over COLOR3's 1, and how scratched
    const bool bends = hlsl.find("c[clamp(a0 + 118, 0, 191)]") != std::string::npos;
    const std::string zone = bends ? R"(
    float4 zone = c[clamp(a0 + 118, 0, 191)];
    i.v0.xyz += (i.v3.xyz - c[116].y) * zone.w;
)"
                                   : "\n    float4 zone = 0;\n";
    Put(hlsl, "    o.b0 = saturate(oB0);\n    o.b1 = saturate(oB1);\n", zone + R"(
    float3 across = float3(c[134].x, c[135].x, c[136].x), upward = float3(c[134].y, c[135].y, c[136].y),
           along = float3(c[134].z, c[135].z, c[136].z);
    o.b0 = float4(across * i.v2.x / dot(across, across) + upward * i.v2.y / dot(upward, upward) +
                      along * i.v2.z / dot(along, along), 1 + zone.w);
    o.b1 = float4(dot(c[134], float4(i.v0.xyz, 1)), dot(c[135], float4(i.v0.xyz, 1)),
                  dot(c[136], float4(i.v0.xyz, 1)), zone.x);
)");
    return hlsl;
}

std::string Pixel(std::string hlsl, uint32_t variant) {
    std::string material = std::to_string(variant & kMaterialBits);
    std::string start = "    float3 car_at = i.b1.xyz, car_faces = normalize(i.b0.xyz);\n    Finish car = FINISHES[" +
                        material + "];\n";
    const std::string vinyl = "float4 t1 = tex1.Sample(smp1, (tc1.xy / tc1.w) + texsize[1].zw);\n";
    const bool damage = (variant & kDamage) && Put(hlsl, vinyl, vinyl + "t1 = Over(scratches, t1);\n");
    if (damage)
        start +=
            "    car_faces = Bent(car_at, car_faces, i.b0.w - 1);\n"
            "    float4 scratches = Scratches(car, car_faces, car_at, i.b1.w);\n";
    // before rain, whose drops stand on what is left of the window
    const std::string cracks = "float4 t0 = tex0.Sample(smp0, (tc0.xy / tc0.w) + texsize[0].zw);\n";
    const bool broken = (variant & kBroken) && Put(hlsl, cracks, "float4 t0 = glass;\n");
    if (broken)
        start +=
            "    float cracked;\n"
            "    float4 glass = Broken(car, car_faces, car_at, (tc0.xy / tc0.w) + texsize[0].zw, cracked);\n"
            "    clip(glass.a - 0.004);\n";
    if (variant & kDirt) start += "    float car_hides = i.b0.w > 0 ? Dirty(car, car_at) : 0;\n";
    if (variant & kWet) start += "    float car_water = i.b0.w > 0 ? Wet(car, car_at, car_faces) : 0;\n";
    if (variant & kCoat)
        start += "    if (i.b0.w > 0) v0.a = saturate(v0.a * " + std::string(variant & kRoom ? "0.6 * " : "") +
                 "Reflects(car, car_at, car_faces));\n";
    // in place of what the console reads of its own drawing
    std::string stage = std::to_string(variant >> kCityStage & 3);
    bool city = variant & kCity;
    if (size_t from = hlsl.find("float4 t" + stage + " = "); city && from != std::string::npos) {
        start += "    float3 car_city = i.b0.w > 0 ? City(car_at, car_faces) : 0;\n";
        hlsl.replace(from, hlsl.find('\n', from) - from,
                     "float4 t" + stage + " = float4(saturate(car_city), " + kCityShare + ");");
    } else {
        city = false;
    }
    // before the fog, whose share is in the console's colour already
    std::string end = "outc.rgb = saturate(outc.rgb);\n";
    if (variant & kWet) end += "outc.rgb *= 1 + car_water;\n";
    if (variant & kDirt) end += "outc.rgb = Under(outc.rgb, car_hides);\n";
    if (broken && (variant & kShine)) end += "outc.rgb += Spread(car_at, car_faces) * cracked * fogin.a;\n";
    if (variant & (kShine | kWet)) {
        end +=
            "if (i.b0.w > 0) {\n    float3 own = outc.rgb / (max(outc.r, max(outc.g, outc.b)) + 0.1);\n"
            "    outc.rgb += (Shine(car, car_at, car_faces, own) + " +
            std::string(variant & kRoom ? "Room(car, car_at, car_faces)"
                        : city          ? "Coat(car, car_at, car_faces, car_city)"
                                        : "Horizon(car, car_at, car_faces)") +
            ") * fogin.a;\n}\n";
    }
    if (variant & kDisc) end += "if (i.b0.w > 0) outc.rgb += Hot(car_at) * fogin.a;\n";
    const std::string head = "    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));\n";
    if (!Put(hlsl, head, head + start) || !Put(hlsl, "outc.rgb = saturate(outc.rgb);\n", end)) return hlsl;
    Put(hlsl, "float4 main(",
        std::string(CAR_PAINT_HLSL) +
            (city ? "\n#define MIRROR tex" + stage + "\n#define MIRROR_SAMPLER smp" + stage + CITY_MIRROR_HLSL : "") +
            (variant & (kDirt | kDisc) ? CAR_WEAR_HLSL : "") + (damage ? CAR_DAMAGE_HLSL : "") +
            (broken ? GLASS_DAMAGE_HLSL : "") + "float4 main(");
    return hlsl;
}

void Constants(float (*registers)[4]) {
    if (!(registers[kMark][0] > kMarked)) return;
    Vec3 place{registers[kWorld][3], registers[kWorld + 1][3], registers[kWorld + 2][3]};
    Vec3 moved = place - g_near_to;
    if (!g_near_known || Dot(moved, moved) > 0.01f) ChooseNear(place);
    float eye[4] = {g_eye[0], g_eye[1], g_eye[2], float(g_near_count) + g_fast};
    registers[kMark][0] = g_run;
    registers[kState][0] = g_rains;
    city_mirror::Tell(registers[kSeenFrom]);
    if (car_wear::Wanted()) car_wear::Tell(place, registers + kState);
    std::copy(g_near_glow.begin(), g_near_glow.end(), registers[kMark] + 1);
    std::memcpy(registers[kEye], eye, sizeof(eye));
    std::memcpy(registers[kFirstLight], g_near.data(), g_near_count * kLightRegisters * sizeof(g_near[0]));
}

}  // namespace car_paint
