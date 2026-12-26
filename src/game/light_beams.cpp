// Beams of light in the air. On the console a lamp is a glow laid over the picture, the same in rain as on a clear night,
// and nothing is seen of the way its light goes.
//
// For each pixel the way from the camera to what it shows is followed through the space each lamp lights, and what the
// air there sends to the camera is added up. That is smooth, so it is worked out at half the size of the picture, at a
// few places of the way that differ from pixel to pixel, and evened out as it goes over the scene, whose depth tells
// which of the pixels belong together.
#include "game/light_beams.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/beam_hlsl.h"
#include "game/light_hlsl.h"
#include "game/ray_beams.h"
#include "game/sky_light.h"
#include "game/sun_rays.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;
using light_sources::Light;

namespace {

constexpr float kThick[] = {0.030f, 0.055f, 0.140f};  // what the air sends of the light, clear, cloudy and in rain
constexpr float kShadowFar = 70, kShadowFade = 25;    // metres to a lamp whose beam things cut
constexpr float kLeast = 7;  // metres of reach: tail lamps and signs light too little air to be worth it

struct Constants {
    view::View view;
    float up[3];  // the world's, as the camera sees it
    float thick;
    Light light;
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);
constexpr uint32_t kLightFloats = sizeof(Light) / sizeof(float);
constexpr uint32_t kHeadFloats = kFloats - kLightFloats;
static_assert(sizeof(Constants) <= gpu::kPassBytes && kHeadFloats == 16);

const char* const kHlsl = VIEW_HLSL("float3 up; float thick; float4 light_[4];") LIGHT_HLSL BEAM_HLSL R"(
Texture2D<float4> air : register(t1);

static const float MOST = 0.7;   // the brightest it gets, for what is behind to stay readable
static const int STEPS = 14;     // of the way to a lamp
static const float OWN = 1.3;    // metres around a lamp, where its own glass and housing are
static const float DEEP = 1.2;   // metres that what the picture shows is taken for

float4 none(float4 p : SV_Position) : SV_Target { return 0; }

// whether something the picture shows stands between a place in the air and the lamp
bool Cut(Light l, float3 from, float2 pixel) {
    float3 way = l.lamp - from;
    float distance = length(way);
    if (distance < OWN) return false;
    float3 end = from + way * (1 - OWN / distance);
    if (end.z > -0.5) end = lerp(from, end, saturate((from.z + 0.5) / (from.z - end.z)));
    if (from.z > -0.5) return false;
    float2 begin = Pixel(from), by = Pixel(end) - begin;
    by = abs(by) < 1e-3 ? 1e-3 : by;
    float2 room = (by > 0 ? last - begin : first - begin) / by;
    float whole = saturate(min(room.x, room.y)), near = 1 / -from.z, far = 1 / -end.z, before = -from.z;
    for (int i = 0; i < STEPS; i++) {
        float t = whole * (i + Turn(pixel + 1)) / STEPS;
        float away = 1 / lerp(near, far, t), gap = away - Ahead(begin + by * t);
        if (gap > 0.08 + 0.01 * away && gap < DEEP + abs(away - before)) return true;
        before = away;
    }
    return false;
}

float4 beam(float4 p : SV_Position) : SV_Target {
    Light l = {light_[0].xyz, light_[0].w, light_[1].xyz, light_[1].w, light_[2].xyz, light_[2].w,
               light_[3].x, light_[3].y, light_[3].z, light_[3].w};
    float3 lit;
    float amount = Beam(l, Place(Whole(p.xy)), p.xy, lit);
    [branch] if (l.casts > 0) {
        [branch] if (amount * max(l.colour.r, max(l.colour.g, l.colour.b)) > 0.002) {
            if (Cut(l, lit, p.xy)) amount *= 1 - l.casts;
        }
    }
    return float4(l.colour * amount, 0);
}

// any 4 x 4 neighbours hold the sixteen ways the places were chosen in
float4 lay(float4 p : SV_Position) : SV_Target {
    float away = min(Ahead(p.xy), 500);
    float2 half_ = p.xy / 2 - 2;  // of the first of them
    int2 corner = int2(floor(half_));
    float2 part = frac(half_);
    float3 sum = 0;
    float weights = 1e-5;
    for (int y = 0; y < 5; y++) {
        for (int x = 0; x < 5; x++) {
            int2 there = corner + int2(x, y);
            float2 whole = there * 2 + 0.5;
            if (any(whole < first - 1) || any(whole > last + 1)) continue;
            // the first and last of the row by how far the pixel is between them: no steps from one pixel to the next
            float2 share = float2(x == 0 ? 1 - part.x : x == 4 ? part.x : 1, y == 0 ? 1 - part.y : y == 4 ? part.y : 1);
            float other = min(Ahead(Whole(there + 0.5)), 500);
            float weight = share.x * share.y / (0.02 + abs(other - away) / min(other, away));
            sum += air.Load(int3(max(there, 0), 0)).rgb * weight;
            weights += weight;
        }
    }
    float3 lit = sum / weights;
    lit /= 1 + max(lit.r, max(lit.g, lit.b)) / MOST;
    // half a step of noise: a slope this soft shows its steps in 8 bits
    lit += (frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715)))) - 0.5) / 255 * (lit.g > 0.002);
    return float4(max(lit, 0), 0);
}
)";

gpu::Picture* g_air = nullptr;  // half the picture's size

bool InSky() { return sky_light::WantedInAir() || sun_rays::Wanted(); }

bool Shadowed(std::span<const float> lights) {
    for (size_t i = offsetof(Light, casts) / sizeof(float); i < lights.size(); i += kLightFloats)
        if (lights[i] > 0) return true;
    return false;
}

}  // namespace

namespace light_beams {

bool Wanted() { return effects::g_light_beams || InSky(); }

void Send(const scene::Camera& c, const std::vector<Light>& lights) {
    float strength = float(effects::g_light_beams_percent) / 100;
    Constants head{
        .view = view::Of(c), .up = {c.right[1], c.up[1], c.back[1]}, .thick = weather::Of(kThick) * strength};
    const float* floats = reinterpret_cast<const float*>(&head);
    std::vector<float> values(floats, floats + kHeadFloats);
    for (Light light : lights) {
        if (light.reach <= kLeast || !effects::g_light_beams) continue;
        Vec3 to = light.place - c.place;
        float near = std::clamp((kShadowFar - std::sqrt(Dot(to, to))) / kShadowFade, 0.0f, 1.0f);
        light.casts = effects::g_beam_shadows ? near : 0;
        light_sources::Put(c, light, values);
    }
    if (values.size() > kHeadFloats || InSky()) d3d::Post(scene::kLightBeams, values.data(), uint32_t(values.size()));
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count < kHeadFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    if (!read ||
        !view::Ensure(context, g_air, (picture->w + 1) / 2, (picture->h + 1) / 2, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;

    Constants c{};
    std::memcpy(&c, values, kHeadFloats * sizeof(float));
    gpu::PassInfo pass{.hlsl = kHlsl, .in = {read}, .constants = &c, .bytes = sizeof(c)};
    int32_t whole[4];
    if (!view::Fit(c.view, *picture, whole)) return;
    pass.ps = "none";
    if (!context.RunPass(pass, *g_air)) return;

    std::span lights(values + kHeadFloats, (count - kHeadFloats) / kLightFloats * kLightFloats);
    bool traced = ray_tracing::Shadows() && Shadowed(lights) &&
                  ray_beams::Draw(context, *picture, read, c.up, c.thick, lights, *g_air);
    pass.ps = "beam";
    pass.blend = gpu::PassBlend::Add;
    for (size_t i = 0; i < lights.size() && !traced; i += kLightFloats) {
        std::memcpy(&c.light, &lights[i], sizeof(c.light));
        int32_t rect[4];
        std::copy(whole, whole + 4, rect);
        if (!light_sources::Bounds(c.view, c.light, rect)) continue;
        for (int j = 0; j < 4; j++) pass.rect[j] = (rect[j] + j / 2) / 2;
        if (pass.rect[0] < pass.rect[2] && pass.rect[1] < pass.rect[3]) context.RunPass(pass, *g_air);
    }

    sky_light::AddAir(context, *picture, read, *g_air);
    sun_rays::AddAir(context, *picture, read, *g_air);

    pass.ps = "lay";
    pass.blend = gpu::PassBlend::Add;
    pass.in[1] = g_air;
    std::copy(whole, whole + 4, pass.rect);
    context.RunPass(pass, *picture);
}

void Reset() { g_air = nullptr; }

}  // namespace light_beams
