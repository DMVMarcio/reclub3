// Rays of the sun or the moon, let down through the gaps between the clouds. They stand over the city as the clouds do:
// along the way to each pixel the air is lit where the light, followed back up to the clouds, finds none, and no building
// before it. So a ray stays over its street whichever way the camera turns, with the disc in the picture or not.
#include "game/sun_rays.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/effects.h"
#include "game/city_shade.h"
#include "game/clouds.h"
#include "game/menus.h"
#include "game/ray_scene.h"
#include "game/sky_light.h"
#include "game/sun_moon.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

// of a metre of air, clear, cloudy and in rain. The sun is low and lights the whole sky, which more would wash out
constexpr float kSun[] = {0.0007f, 0.0040f, 0.0030f}, kMoon[] = {0.0005f, 0.0074f, 0.0042f};

struct Constants {
    ray_scene::Eye eye;  // the view first
    float sun[3];        // where the light of the city comes from
    float thick;
    float way[3];   // to the disc, never as low as the horizon
    float clouded;  // 1 when `map` holds the clouds
    float colour[3];
    float unused0;
    clouds::Layer layer;
    float unused1;
    city_shade::Land land;
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL(
    "float3 eye_right; float un0; float3 eye_up; float un1; float3 eye_back; float un2; "
    "float3 eye_place; float un3; float3 sun; float thick; float3 way; float clouded; float3 colour; float un4; "
    "float seconds; float cover; float base; float un5;" SHADE_LAND) R"(
Texture2D<float4> shade : register(t1);
Texture2D<float4> map : register(t2);
SamplerState smooth_ : register(s0);
#define clamped smooth_
)" SHADE_HLSL CLOUD_SHAPE_HLSL SENT_ON_HLSL R"(
static const int STEPS = 18;
static const float FAR = 2200;  // metres over which they are followed

float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }

// how much of the light the clouds let down to a place
float Through(float3 at) {
    float2 land = at.xz + way.xz * (base + THICK * 0.3 - at.y) / way.y + WIND * seconds;
    float frayed = Map((land + WIND * seconds * 0.35) / DETAIL).g;
    return exp(-lerp(7, 3.5, cover) * saturate(Body(land) - (0.80 - frayed) * 0.5));
}

float4 rays(float4 p : SV_Position) : SV_Target {
    float2 pixel = Whole(p.xy);
    float3 look = normalize(float3((pixel - middle) / scale * float2(wide, high), -1));
    float away = depth.Load(int3(pixel, 0)).r <= 0 ? FAR : min(length(Place(pixel)), FAR);
    float3 along = eye_right * look.x + eye_up * look.y + eye_back * look.z;
    // over the clouds there is nothing to see them by
    if (along.y > 0) away = min(away, max(base - eye_place.y, 0) / along.y);
    float sum = 0, all = 1e-3, turn = (Turn(p.xy) * 15 + Begin(p.xy)) / 16;
    for (int i = 0; i < STEPS; i++) {
        float from = pow(i / float(STEPS), 1.6) * away, to = pow((i + 1) / float(STEPS), 1.6) * away;
        float t = lerp(from, to, turn);
        float3 at = eye_place + along * t;
        float lit = ShadeAir(at) * (to - from) * exp(-t / 700 - max(at.y - eye_place.y, 0) / 350);
        all += lit;
        [branch] if (clouded > 0 && lit > 0) lit *= Through(at);
        sum += lit;
    }
    // between two rays it is dark, not a little less bright, and an open sky has no rays but an even glow
    float part = sum / all;
    sum = all * part * part * (1.5 - part);
    return float4(colour * sum * thick * SentOn(dot(along, way)) * land_known, 0);
}
)";

Constants g_sent{};
bool g_known = false;  // g_sent is of the view being drawn

}  // namespace

namespace sun_rays {

bool Wanted() { return effects::g_sun_rays && !menus::InFrontEnd(); }

void Send(const Camera& c) {
    const sun_moon::Body body = sun_moon::Now();
    // light that comes in level would be followed to clouds beyond the horizon
    const float rise = std::max(body.way[1], 0.12f), flat = std::hypot(body.way[0], body.way[2]);
    const float across = std::sqrt(1 - rise * rise) / std::max(flat, 1e-3f);
    Constants values{.eye = {.view = view::Of(c)},
                     .sun = {body.lights[0], body.lights[1], body.lights[2]},
                     .thick = weather::Of(body.moon ? kMoon : kSun) * std::sqrt(body.light),
                     .way = {body.way[0] * across, rise, body.way[2] * across},
                     .clouded = float(clouds::Wanted()),
                     .colour = {body.colour[0], body.colour[1], body.colour[2]},
                     .layer = clouds::Now()};
    std::ranges::copy(c.right, values.eye.right);
    std::ranges::copy(c.up, values.eye.up);
    std::ranges::copy(c.back, values.eye.back);
    std::ranges::copy(c.place, values.eye.place);
    d3d::Post(scene::kSunRays, reinterpret_cast<const float*>(&values), kFloats);
}

void Keep(const float* values, uint32_t count) {
    g_known = count == kFloats;
    if (g_known) std::memcpy(&g_sent, values, sizeof(g_sent));
}

void AddAir(gpu::RenderContext& context, const gpu::TargetBase& picture, gpu::Picture* depth, gpu::Picture& air) {
    if (!std::exchange(g_known, false)) return;
    Constants c = g_sent;
    gpu::Picture* shade = city_shade::Find(context, {c.sun[0], c.sun[1], c.sun[2]}, c.land);
    gpu::Picture* map = c.clouded > 0 ? clouds::Map() : nullptr;
    if (!map) c.clouded = 0;
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "rays",
                       .in = {depth, shade, map},
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Add};
    if (!view::Fit(c.eye.view, picture, pass.rect)) return;
    // none before the buildings are known, but its shader is made then: that stops the game for a moment
    static bool ready = false;
    if (!shade && std::exchange(ready, true)) return;
    for (int i = 0; i < 4; i++) pass.rect[i] = (pass.rect[i] + i / 2) / 2;
    context.RunPass(pass, air);
}

}  // namespace sun_rays
