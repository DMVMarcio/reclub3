// Light of lamps and headlights on what the picture shows. On the console the city's light is painted in its textures
// and no lamp reaches a car or a wall: only the player's headlights show, as a patch on the ground.
//
// Each pixel's depth tells the place it shows and which way the surface faces. The light of every lamp that reaches it
// is added up in a picture of its own, and then goes over the scene in the colours the surface already has.
#include "game/city_lights.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <span>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/crowns.h"
#include "game/light_hlsl.h"
#include "game/light_sources.h"
#include "game/materials.h"
#include "game/ray_shadows.h"
#include "game/smoke_shade.h"
#include "game/view.h"
#include "xdk/d3d8.h"

using namespace scene;
using light_sources::Light;

namespace {

struct Constants {
    view::View view;
    float up[3];    // of the world, as the camera sees it
    float shadows;  // 1 when any light casts them
    float right[3], unused0, over[3], unused1, back[3], unused2, place[3], unused3;  // the camera in the world
    Light light;  // places and directions as the camera sees them: right, up and back
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);
constexpr uint32_t kLightFloats = sizeof(Light) / sizeof(float);
constexpr uint32_t kHeadFloats = kFloats - kLightFloats;
struct LightConstants : Constants {
    smoke_shade::Map smoke;
};
struct SurfaceConstants : LightConstants {
    crowns::List crowns;
};
static_assert(sizeof(SurfaceConstants) <= gpu::kPassBytes && kLightFloats == 16 && kHeadFloats == 32);

const char* const kHlsl = VIEW_HLSL(
    "float3 up; float shadows; float3 eye_right; float un0; float3 eye_up; float un1; float3 eye_back; float un2; "
    "float3 eye_place; float un3; float4 light_[4];" SMOKE_MAP CROWNS) LIGHT_HLSL FACES_HLSL CROWNS_HLSL R"(
Light Sent() {
    Light l = {light_[0].xyz, light_[0].w, light_[1].xyz, light_[1].w, light_[2].xyz, light_[2].w,
               light_[3].x, light_[3].y, light_[3].z, light_[3].w};
    return l;
}

Texture2D<float4> first_picture : register(t1);
Texture2D<float4> second_picture : register(t2);
Texture2D<float4> third_picture : register(t3);
#define smoke second_picture  // for `light`, that of smoke_shade.cpp
)" SMOKE_HLSL R"(
float3 World(float3 v) { return eye_right * v.x + eye_up * v.y + eye_back * v.z; }

static const float FAR = 150;
static const int STEPS = 18;
static const float OWN = 1.8;    // metres around a lamp, where its own car or arm is
static const float MOST = 0.5;   // a headlight's this close to a car still leaves its shape to be seen
static const float PAINTED = 0.55;  // the most a street lamp's shadow takes of the light painted on the city

float4 mark(float4 p : SV_Position) : SV_Target { return min(Ahead(p.xy), 60000); }

// which way the surface faces, over a few pixels so that the flat faces of cars blend, and whether it is of the city
float4 surface(float4 p : SV_Position) : SV_Target {
    float3 at = Place(p.xy);
    if (-at.z > FAR) return 0;
    float3 sum = Normal(p.xy, at);
    float2 steps[4] = {float2(3, 1), float2(-1, 3), float2(-3, -1), float2(1, -3)};
    for (int i = 0; i < 4; i++) {
        float2 there = clamp(p.xy + steps[i], first, last);
        float3 place = Place(there);
        if (abs(place.z - at.z) < 0.02 * -at.z) sum += Normal(there, place);
    }
    float before = first_picture.Load(int3(p.xy, 0)).r;
    bool same = abs(before + at.z) < 0.03 + 0.01 * -at.z;
    // in this pass alone, which has no light: whether the city's relief is known
    float4 face = same && light_[0].x > 0 ? second_picture.Load(int3(p.xy, 0)) : 0;
    float3 normal = face.z > 0 ? Unpacked(face.xy) : normalize(sum);
    float radius;
    float4 crown = Crown(at, radius);
    normal = normalize(lerp(normal, crown.xyz + 1e-3, crown.w));
    return float4(normal * 0.5 + 0.5, same ? 0.5 : 1);
}

float4 none(float4 p : SV_Position) : SV_Target { return 0; }

// whether the lamp is seen from a place: the way to it is followed over the picture, and what the picture shows a
// little closer than the way is in the way
bool Hidden(Light l, float2 pixel, float3 at, float3 normal) {
    bool hangs = Hangs(l, up);
    float3 to = Shining(l, up, pixel);
    float3 from = at + normal * (0.03 + 0.004 * -at.z);
    float3 end = to + normalize(from - to) * min(OWN, length(from - to));
    end = from + (end - from) * min(1, l.follow / max(length(end - from), 1e-3));
    if (end.z > -0.5) end = lerp(from, end, (from.z + 0.5) / (from.z - end.z));
    float2 begin = Pixel(from), by = Pixel(end) - begin;
    by = abs(by) < 1e-3 ? 1e-3 : by;
    float2 room = (by > 0 ? last - begin : first - begin) / by;
    float whole = saturate(min(room.x, room.y));
    float near = 1 / -from.z, far = 1 / -end.z, before = -from.z;
    for (int i = 0; i < STEPS; i++) {
        float t = whole * (i + Begin(pixel)) / STEPS;
        float away = 1 / lerp(near, far, t);
        float2 there = begin + by * t;
        float gap = away - Ahead(there);
        // the picture shows the near side only: cars are taken for deeper than poles and railings
        float deep = first_picture.Load(int3(clamp(there, first, last), 0)).a > 0.75 ? (hangs ? 3 : 2) : 0.6;
        if (gap > 0.05 + 0.006 * away && gap < deep + 1.2 * abs(away - before)) return true;
        before = away;
    }
    return false;
}

float4 light(float4 p : SV_Position) : SV_Target {
    float4 kept = first_picture.Load(int3(p.xy, 0));
    if (kept.a == 0) return 0;
    Light l = Sent();
    float3 at = Place(p.xy);
    float amount = Amount(l, up, at, kept);
    // nested, as && works out both of its sides
    [branch] if (l.casts > 0) {
        [branch] if (amount > 0.01) {
            if (Hidden(l, p.xy, at, normalize(kept.xyz * 2 - 1))) amount *= Shaded(l, up, kept);
        }
    }
    [branch] if (smoke_on > 0 && abs(amount) > 0.01) {
        float3 to = l.lamp - at;
        amount *= PastSmoke(eye_place + World(at), World(normalize(to)), length(to), (Turn(p.xy) * 15 + Begin(p.xy)) / 16);
    }
    return float4(l.colour * amount, 0);
}

// the light gathered at a pixel: the edges of shadows are found in sixteen ways in each 4 x 4 pixels
float3 Gathered(float4 p) {
    float3 lit = second_picture.Load(int3(p.xy, 0)).rgb;
    [branch] if (shadows > 0) {
        float away = Ahead(p.xy);
        if (away > FAR) return 0;
        float4 kept = third_picture.Load(int3(p.xy, 0));
        float3 normal = kept.xyz * 2 - 1, sum = 0;
        float strict = kept.a < 0.75 ? 20 : 3;  // the city's relief would be smoothed away
        float weights = 1e-4;
        for (int y = -2; y < 2; y++) {
            for (int x = -2; x < 2; x++) {
                int3 there = int3(clamp(p.xy + float2(x, y), first, last), 0);
                float weight = saturate(1 - abs(Ahead(there.xy + 0.5) - away) / (0.03 * away));
                weight *= saturate(dot(third_picture.Load(there).xyz * 2 - 1, normal) * strict + 1 - strict);
                sum += second_picture.Load(there).rgb * weight;
                weights += weight;
            }
        }
        lit = weights > 0.01 ? sum / weights : lit;
    }
    return lit;
}

// how much is left of the light painted on the city where a street lamp's does not come
float4 shade(float4 p : SV_Position) : SV_Target {
    float3 lit = Gathered(p);
    float less = max(-min(lit.r, min(lit.g, lit.b)), 0);
    return float4((1 - PAINTED * (1 - exp(-14 * less))).xxx, 1);
}

float4 apply(float4 p : SV_Position) : SV_Target {
    float3 lit = max(Gathered(p), 0);
    float3 seen = first_picture.Load(int3(p.xy, 0)).rgb;
    float3 more = Own(seen, dot(third_picture.Load(int3(p.xy, 0)).xyz * 2 - 1, up)) * lit * 1.4;
    more /= 1 + max(more.r, max(more.g, more.b)) / MOST;  // all three alike, for red paint to stay red
    return float4((1 - seen) * more, 0);
}
)";

gpu::Picture* g_city = nullptr;     // metres ahead, before any car is drawn
gpu::Picture* g_surface = nullptr;  // see `surface`
gpu::Picture* g_light = nullptr;
bool g_marked = false;

struct Targets {
    gpu::TargetBase* picture;
    gpu::TargetBase* depth;
};

bool Find(gpu::RenderContext& context, const gpu::State& state, Targets& t) {
    t = {context.FindTarget(state.rt, false), context.FindTarget(state.zs, true)};
    return t.picture && t.depth && t.picture->w == t.depth->w && t.picture->h == t.depth->h;
}

void PutHead(const scene::Camera& c, std::vector<float>& out) {
    Constants values{
        .view = view::Of(c),
        .up = {c.right[1], c.up[1], c.back[1]},
        .shadows = float(effects::g_headlight_shadows || effects::g_lamp_shadows || ray_tracing::Shadows())};
    std::ranges::copy(c.right, values.right);
    std::ranges::copy(c.up, values.over);
    std::ranges::copy(c.back, values.back);
    std::ranges::copy(c.place, values.place);
    const float* floats = reinterpret_cast<const float*>(&values);
    out.assign(floats, floats + kHeadFloats);
}

void AddLights(gpu::RenderContext& context, gpu::PassInfo pass, const Constants& head, std::span<const float> lights) {
    LightConstants c{head, {}};
    pass.ps = "light";
    pass.in[1] = g_surface;
    pass.in[2] = smoke_shade::Find(context, c.smoke);
    pass.constants = &c;
    pass.bytes = sizeof(c);
    pass.blend = gpu::PassBlend::Add;
    int32_t whole[4];
    std::copy(pass.rect, pass.rect + 4, whole);
    for (size_t i = 0; i < lights.size(); i += kLightFloats) {
        std::memcpy(&c.light, &lights[i], sizeof(c.light));
        std::copy(whole, whole + 4, pass.rect);
        if (light_sources::Bounds(c.view, c.light, pass.rect)) context.RunPass(pass, *g_light);
    }
}

}  // namespace

namespace city_lights {

bool Wanted() { return effects::g_city_lights; }

void SendCity(const scene::Camera& c) {
    std::vector<float> values;
    PutHead(c, values);
    d3d::Post(scene::kCityDrawn, values.data(), uint32_t(values.size()));
}

void SendLights(const scene::Camera& c, const std::vector<Light>& lights) {
    if (lights.empty()) return;
    std::vector<float> values;
    PutHead(c, values);
    for (const Light& light : lights) light_sources::Put(c, light, values);
    d3d::Post(scene::kLights, values.data(), uint32_t(values.size()));
}

void Mark(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    g_marked = false;
    Targets t;
    if (count != kHeadFloats || !Find(context, state, t)) return;
    gpu::Picture* depth = context.ReadTarget(*t.depth);
    if (!depth || !view::Ensure(context, g_city, t.depth->w, t.depth->h, DXGI_FORMAT_R16_FLOAT)) return;
    Constants c{};
    std::memcpy(&c, values, count * sizeof(float));
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "mark", .in = {depth}, .constants = &c, .bytes = sizeof(c)};
    g_marked = view::Fit(c.view, *t.picture, pass.rect) && context.RunPass(pass, *g_city);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    Targets t;
    if (!g_marked || count < kFloats || !Find(context, state, t)) return;
    g_marked = false;
    uint32_t w = t.picture->w, h = t.picture->h;
    if (g_city->w != w || g_city->h != h) return;
    gpu::Picture* depth = context.ReadTarget(*t.depth);
    gpu::Picture* seen = context.CopyTarget(*t.picture);
    if (!depth || !seen || !view::Ensure(context, g_surface, w, h, DXGI_FORMAT_R8G8B8A8_UNORM) ||
        !view::Ensure(context, g_light, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;

    Constants c{};
    std::memcpy(&c, values, kHeadFloats * sizeof(float));
    gpu::Picture* faces = materials::Faces();
    if (faces && (faces->w != w || faces->h != h)) faces = nullptr;
    c.light.place[0] = faces ? 1.0f : 0.0f;
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "surface", .in = {depth, g_city, faces}};
    if (!view::Fit(c.view, *t.picture, pass.rect)) return;
    const SurfaceConstants surface{{c, {}}, crowns::Shown()};
    pass.constants = &surface;
    pass.bytes = sizeof(surface);
    if (!context.RunPass(pass, *g_surface)) return;
    pass.constants = &c;
    pass.bytes = sizeof(c);
    pass.in[2] = nullptr;
    pass.ps = "none";
    if (!context.RunPass(pass, *g_light)) return;

    // those that nothing stands in the way of come after the others, whose shadows are light below zero there
    std::vector<float> lights, through;
    for (uint32_t i = kHeadFloats; i + kLightFloats <= count; i += kLightFloats) {
        auto& to = values[i + offsetof(Light, casts) / sizeof(float)] < 0 ? through : lights;
        to.insert(to.end(), values + i, values + i + kLightFloats);
    }
    if (!ray_tracing::Shadows() || !ray_shadows::Light(context, *t.picture, depth, g_surface, c.up, lights, *g_light))
        AddLights(context, pass, c, lights);
    bool lamps = false;  // any whose shadow falls on the light painted on the city
    for (size_t i = 0; i < lights.size(); i += kLightFloats) {
        std::memcpy(&c.light, &lights[i], sizeof(c.light));
        lamps |= c.light.casts > 0 && Dot(c.light.direction, {c.up[0], c.up[1], c.up[2]}) < -0.9f;
    }

    if (lamps) {
        pass.ps = "shade";
        pass.in[2] = g_light;
        pass.in[3] = g_surface;
        pass.blend = gpu::PassBlend::Multiply;
        context.RunPass(pass, *t.picture);
    }
    pass.ps = "apply";
    pass.in[1] = seen;
    pass.in[2] = g_light;
    pass.in[3] = g_surface;
    pass.blend = gpu::PassBlend::Add;
    context.RunPass(pass, *t.picture);

    if (through.empty()) return;
    c.shadows = 0;
    gpu::PassInfo own{.hlsl = kHlsl, .ps = "none", .in = {depth, g_city}, .constants = &c, .bytes = sizeof(c)};
    std::copy(pass.rect, pass.rect + 4, own.rect);
    if (!context.RunPass(own, *g_light)) return;
    AddLights(context, own, c, through);
    context.RunPass(pass, *t.picture);
}

void Reset() {
    g_city = g_surface = g_light = nullptr;
    g_marked = false;
}

}  // namespace city_lights
