// Sunlight and moonlight. On the console the city has the light of its hour painted on: walls that face the sun are
// warmer at dusk, whatever stands before them, and no building throws a shadow. Here what faces the sun or the moon gets
// their light on top of that where nothing is in its way: city_shade.cpp knows it for the whole city, sun_casters.cpp for
// the cars, people and trees near the camera, and with ray tracing all that is near it throws a shadow of its own.
//
// The air between the buildings shows the same light as beams.
#include "game/sky_light.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/city_shade.h"
#include "game/crowns.h"
#include "game/light_hlsl.h"
#include "game/materials.h"
#include "game/menus.h"
#include "game/ray_scene.h"
#include "game/smoke_shade.h"
#include "game/sun_casters.h"
#include "game/sun_moon.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr float kSun = 1.5f, kMoon = 1.15f;              // times what a surface has of its own
constexpr float kThick[] = {0.0013f, 0.0020f, 0.0024f};  // of a metre of air: how much of the light it sends on
constexpr float kLeast = 0.1f;                           // of the light clouds let through, for any of it to be shown
constexpr float kMoonAir = 0.75f;                        // of what the sun's beams have

struct Constants {
    ray_scene::Eye eye;  // the view first
    float way[3];        // to the light, in the world
    float thick;
    float colour[3];
    float traced;  // 1 when `lit` holds what rays found
    city_shade::Land land;
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);
struct LightConstants : Constants {
    sun_casters::Map casters;
    smoke_shade::Map smoke;
    crowns::List crowns;
};

#define SKY_CONSTANTS "float3 sun; float thick; float3 colour; float traced;" SHADE_LAND CASTERS_MAP SMOKE_MAP CROWNS

const std::string kHlsl = VIEW_HLSL(
    "float3 eye_right; float un0; float3 eye_up; float un1; float3 eye_back; float un2; "
    "float3 eye_place; float un3;" SKY_CONSTANTS) FACES_HLSL LIGHT_HLSL R"(
Texture2D<float4> picture : register(t1);  // for `light`, its alpha is how much comes through smoke
Texture2D<float4> shade : register(t2);
Texture2D<float4> lit : register(t3);
#define casters lit  // without rays, the picture of sun_casters.cpp is there instead
#define smoke lit    // for `smoked`, that of smoke_shade.cpp
SamplerState clamped : register(s0);

static const float MOST = 0.75;
static const float FAR = 500;  // metres over which the beams are followed
static const int STEPS = 20;

float3 World(float3 v) { return eye_right * v.x + eye_up * v.y + eye_back * v.z; }
float3 Seen(float3 v) { return float3(dot(v, eye_right), dot(v, eye_up), dot(v, eye_back)); }
)" SHADE_HLSL CASTERS_HLSL SMOKE_HLSL CROWNS_HLSL R"(
float4 smoked(float4 p : SV_Position) : SV_Target {
    float3 seen = picture.Load(int3(p.xy, 0)).rgb, at = Place(p.xy);
    return float4(seen, PastSmoke(eye_place + World(at), sun, 60, (Turn(p.xy) * 15 + Begin(p.xy)) / 16));
}

// over a few pixels, for the flat faces of cars to blend
float3 Facing(float2 pixel, float3 at) {
    float3 sum = Normal(pixel, at);
    float2 steps[4] = {float2(3, 1), float2(-1, 3), float2(-3, -1), float2(1, -3)};
    for (int i = 0; i < 4; i++) {
        float2 there = clamp(pixel + steps[i], first, last);
        float3 place = Place(there);
        if (abs(place.z - at.z) < 0.02 * -at.z) sum += Normal(there, place);
    }
    return normalize(sum);
}

// what the rays found, their sixteen ways in each 4 x 4 pixels evened out
float Traced(float2 pixel, float away) {
    float sum = 0, weights = 1e-4;
    for (int y = -2; y < 2; y++) {
        for (int x = -2; x < 2; x++) {
            float2 there = clamp(pixel + float2(x, y), first, last);
            float weight = saturate(1 - abs(Ahead(there) - away) / (0.03 * away)) + 1e-4;
            sum += lit.Load(int3(there, 0)).r * weight;
            weights += weight;
        }
    }
    return sum / weights;
}

float4 light(float4 p : SV_Position) : SV_Target {
    if (depth.Load(int3(p.xy, 0)).r <= 0) return 0;
    float3 at = Place(p.xy), way = Seen(sun), up = Seen(float3(0, 1, 0));
    float3 normal = Facing(p.xy, at);
    float radius;
    float4 crown = Crown(at, radius);
    normal = normalize(lerp(normal, crown.xyz + 1e-3, crown.w));
    // some of it comes through the leaves to the crown's other side
    float faces = lerp(dot(normal, way), 0.3 + 0.7 * dot(crown.xyz, way), crown.w);
    if (faces <= 0) return 0;
    // light that only grazes a wall comes and goes with its flat faces
    faces *= smoothstep(0, 0.10, faces);
    float comes;
    [branch] if (traced > 0) {
        comes = Traced(p.xy, -at.z);
    } else {
        // off the surface and its own cell, which is as dark as it is high
        comes = Shade(eye_place + World(at + normal * 1.6) + sun * 2.2, 0.1);
        if (comes > 0) {
            // a crown's own cards would throw their straight shadows on each other: from where it ends
            float along = dot(crown.xyz, way);
            float out_ = crown.w > 0.5 ? sqrt(max(along * along + 1.08 - dot(crown.xyz, crown.xyz), 0)) - along : 0;
            float3 from = eye_place + World(at + Normal(p.xy, at) * (0.05 + 0.002 * -at.z)) + sun * out_ * radius;
            comes *= PastCasters(from, sun, Turn(p.xy));
        }
    }
    float4 seen4 = picture.Load(int3(p.xy, 0));
    if (smoke_on > 0) comes *= seen4.a;
    if (comes <= 0.003) return 0;
    float3 seen = seen4.rgb;
    float3 more = Own(seen, dot(normal, up)) * colour * faces * comes * land_known;
    more /= 1 + max(more.r, max(more.g, more.b)) / MOST;
    return float4((1 - seen) * more, 0);
}

float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }

)" SENT_ON_HLSL R"(
// what the air on the way to a pixel sends of the light that comes to it
float4 air(float4 p : SV_Position) : SV_Target {
    float2 pixel = Whole(p.xy);
    float3 way = normalize(float3((pixel - middle) / scale * float2(wide, high), -1));
    float away = depth.Load(int3(pixel, 0)).r <= 0 ? FAR : min(length(Place(pixel)), FAR);
    float3 along = World(way);
    float sum = 0, turn = (Turn(p.xy) * 15 + Begin(p.xy)) / 16;
    // closer steps close by
    for (int i = 0; i < STEPS; i++) {
        float from = pow(i / float(STEPS), 1.6) * away, to = pow((i + 1) / float(STEPS), 1.6) * away;
        float t = lerp(from, to, turn);
        float3 place = eye_place + along * t;
        // the air is thicker low over the streets
        sum += ShadeAir(place) * (to - from) * exp(-t / 260 - max(place.y - eye_place.y, 0) / 70);
    }
    return float4(colour * sum * thick * SentOn(dot(along, sun)) * land_known, 0);
}
)";

const std::string kRays = RAY_VIEW_HLSL(SKY_CONSTANTS) R"(
Texture2D<float4> shade : register(t1);

SamplerState clamped : register(s0);
)" SHADE_HLSL CROWNS_HLSL R"(
static const float REACH = 220;  // metres around the camera whose shapes are known
static const float SUN = 0.009;  // how far from its middle light comes from, twice the sun's

void shadow(float4 p : SV_Position) {
    float comes = 0;
    if (depth.Load(int3(p.xy, 0)).r > 0) {
        float3 at = Place(p.xy), normal = Normal(p.xy, at);
        float3 to = Seen(sun);
        float radius;
        float4 crown = Crown(at, radius);
        if (dot(normal, to) > 0 || crown.w > 0.5) {
            float3 from = Above(at, normal);
            // from where the crown ends: its own cards would throw their straight shadows on each other
            if (crown.w > 0.5) {
                float along = dot(crown.xyz, to);
                float out_ = sqrt(max(along * along + 1.08 - dot(crown.xyz, crown.xyz), 0)) - along;
                from = eye_place + World(at) + sun * out_ * radius;
            }
            float3 side = normalize(cross(sun, float3(0, 1, 0))), over = cross(side, sun);
            float turn = (Turn(p.xy) * 15 + Begin(p.xy)) * 0.3927, far = sqrt(Turn(p.xy + 1) + 0.03);
            float3 way = normalize(sun + (side * cos(turn) + over * sin(turn)) * far * SUN);
            comes = 1;
            if (-at.z < REACH && Blocked(from, way, REACH)) comes = 0;
            // farther off, and what was never drawn as it stands behind the camera: the city's own shadow, taken for
            // less than it is where rays know better
            if (comes > 0) comes = min(Shade(from + way * REACH, 0.5), Shade(from + World(normal) * 1.6 + sun * 2.2, -at.z < REACH ? 3 : 0.1));
        }
    }
    drawn[uint2(p.xy)] = comes;
}
)";

gpu::Picture *g_lit = nullptr, *g_smoked = nullptr;
Constants g_sent{};
bool g_known = false;  // g_sent is of the view being drawn
bool g_light_ready = false, g_air_ready = false;

// The first use of a shader stops the game for a moment: that comes as a city begins, not once its shadow is known. It
// adds nothing to a pixel
template <typename Target>
void Prepare(gpu::RenderContext& context, const char* shader, Target& target, bool& ready) {
    if (std::exchange(ready, true)) return;
    Constants none{};
    context.RunPass({.hlsl = kHlsl.c_str(),
                     .ps = shader,
                     .constants = &none,
                     .bytes = sizeof(none),
                     .blend = gpu::PassBlend::Add,
                     .rect = {0, 0, 1, 1}},
                    target);
}

}  // namespace

namespace sky_light {

// the menus are read off the walls of a building, which the sun would wash out
bool Wanted() { return effects::g_sky_light && !menus::InFrontEnd(); }
bool WantedInAir() { return effects::g_sky_beams && !menus::InFrontEnd(); }
bool Any() { return Wanted() || WantedInAir(); }

void Send(const Camera& c) {
    sun_moon::Body body = sun_moon::Now();
    float light = body.light < kLeast ? 0 : body.light * (body.moon ? kMoon : kSun);
    Constants values{.eye = {.view = view::Of(c)},
                     .way = {body.lights[0], body.lights[1], body.lights[2]},
                     .thick = weather::Of(kThick) * (body.moon ? kMoonAir : 1)};
    std::ranges::copy(c.right, values.eye.right);
    std::ranges::copy(c.up, values.eye.up);
    std::ranges::copy(c.back, values.eye.back);
    std::ranges::copy(c.place, values.eye.place);
    for (size_t i = 0; i < 3; i++) values.colour[i] = body.colour[i] * light;
    d3d::Post(scene::kSkyLight, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    g_known = false;
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    std::memcpy(&g_sent, values, sizeof(g_sent));
    g_known = g_sent.colour[1] > 0;
    if (!g_known || !Wanted()) return;
    LightConstants c{g_sent, {}, {}, crowns::Shown()};
    // no light before its shadows: walls in the dark would flash up as a city begins
    gpu::Picture* shade = city_shade::Find(context, {c.way[0], c.way[1], c.way[2]}, c.land);
    if (!shade) return Prepare(context, "light", *picture, g_light_ready);
    gpu::Picture* read = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    int32_t rect[4];
    if (!read || !seen || !view::Fit(c.eye.view, *picture, rect)) return;
    if (ray_tracing::Shadows() && ray_scene::View() &&
        view::Ensure(context, g_lit, picture->w, picture->h, DXGI_FORMAT_R16G16B16A16_FLOAT)) {
        c.traced = ray_scene::Run(context, {.hlsl = &kRays,
                                            .ps = "shadow",
                                            .in = {read, shade},
                                            .out = g_lit,
                                            .constants = &c,
                                            .bytes = sizeof(c),
                                            .rect = rect});
    }
    if (gpu::Picture* smoke = smoke_shade::Find(context, c.smoke)) {
        gpu::PassInfo pass{.hlsl = kHlsl.c_str(),
                           .ps = "smoked",
                           .in = {read, seen, nullptr, smoke},
                           .constants = &c,
                           .bytes = sizeof(c),
                           .rect = {rect[0], rect[1], rect[2], rect[3]}};
        const bool made = view::Ensure(context, g_smoked, picture->w, picture->h, DXGI_FORMAT_R16G16B16A16_FLOAT) &&
                          context.RunPass(pass, *g_smoked);
        if (made) seen = g_smoked;
        c.smoke.on = made;
    }
    gpu::Picture* way = c.traced > 0 ? g_lit : nullptr;
    if (!way && sun_casters::Wanted()) way = sun_casters::Find(context, {c.way[0], c.way[1], c.way[2]}, c.casters);
    gpu::PassInfo pass{.hlsl = kHlsl.c_str(),
                       .ps = "light",
                       .in = {read, seen, shade, way},
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Add};
    std::copy(rect, rect + 4, pass.rect);
    context.RunPass(pass, *picture);
}

void AddAir(gpu::RenderContext& context, const gpu::TargetBase& picture, gpu::Picture* depth, gpu::Picture& air) {
    if (!g_known || !WantedInAir()) return;
    Constants c = g_sent;
    gpu::Picture* shade = city_shade::Find(context, {c.way[0], c.way[1], c.way[2]}, c.land);
    if (!shade) return Prepare(context, "air", air, g_air_ready);
    gpu::PassInfo pass{.hlsl = kHlsl.c_str(),
                       .ps = "air",
                       .in = {depth, nullptr, shade},
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Add};
    if (!view::Fit(c.eye.view, picture, pass.rect)) return;
    for (int i = 0; i < 4; i++) pass.rect[i] = (pass.rect[i] + i / 2) / 2;
    context.RunPass(pass, air);
}

void Reset() {
    g_lit = g_smoked = nullptr;
    g_known = g_light_ready = g_air_ready = false;
    city_shade::Reset();
}

}  // namespace sky_light
