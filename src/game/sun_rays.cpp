// Rays that spread from the sun or the moon. What stands before it, a cloud or a roof, cuts its light all the way to the
// camera, so the dark behind each cloud and the light through each gap point away from it. Seen from the street that is
// a matter of the picture alone: from each pixel the way to the disc is followed over it, and what the sky around the
// disc lets through on that side is what the air sends on here.
#include "game/sun_rays.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/effects.h"
#include "game/clouds.h"
#include "game/menus.h"
#include "game/sun_moon.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr float kStrong[] = {0.75f, 1.0f, 0.5f};  // clear, cloudy, where there is more to send it on, and in rain
constexpr float kMoon = 0.7f;                     // of the sun's

struct Constants {
    view::View view;
    float way[3];  // to it, as the camera sees it
    float clouds;  // 1 when `found` holds them
    float colour[3];
    float unused;
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float3 way; float clouds; float3 colour; float unused;") R"(
Texture2D<float4> found : register(t1);  // of clouds.cpp, half the size: in alpha what they let through
SamplerState smooth_ : register(s0);

static const int STEPS = 32;
static const float AROUND = 0.1;  // radians around the disc whose sky sends the rays

float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }
float Angle(float2 at) {
    return acos(clamp(dot(normalize(float3((at - middle) / scale * float2(wide, high), -1)), way), -1, 1));
}

// how much of the light the sky lets through at a place of the picture
float Through(float2 at) {
    if (depth.Load(int3(at, 0)).r > 0) return 0;
    if (clouds <= 0) return 1;
    float2 size;
    found.GetDimensions(size.x, size.y);
    float left = found.SampleLevel(smooth_, at / 2 / size, 0).a;
    // the way through a cloud is long for light this low, and haze hides much of the far ones from the camera alone
    return left < 0 ? 1 : pow(saturate(left), 5);
}

float4 rays(float4 p : SV_Position) : SV_Target {
    float2 at = Whole(p.xy), disc = Pixel(way), to = disc - at;
    float sum = 0, weights = 1e-3;
    for (int i = 0; i < STEPS; i++) {
        // closer steps close to the disc, where most of the light comes from
        float t = 1 - (i + (Turn(p.xy) * 15 + Begin(p.xy)) / 16) / STEPS;
        float2 there = at + to * (1 - t * t);
        if (any(there < first) || any(there > last)) continue;
        float share = exp(-Angle(there) / AROUND) * (t + 0.1);
        sum += Through(there) * share;
        weights += share;
    }
    // the part of its light that goes this way: between two rays it is dark, not a little less bright
    float part = smoothstep(0.1, 0.8, sum / weights);
    // with nothing in the way there are no rays, but the even glow that the sky has already
    float open = 0;
    for (int j = 0; j < 16; j++) {
        float turn = j * 2.3999632;  // spread evenly over a disc
        open += Through(clamp(disc + float2(cos(turn), sin(turn)) * sqrt((j + 0.5) / 16) * AROUND * 1.3 * abs(scale.y) / high, first, last));
    }
    open = smoothstep(0.1, 0.8, open / 16);
    part = saturate(part - 0.9 * open) + 0.5 * part * (1 - open);
    float angle = Angle(at);
    // the air close by holds little of it
    float air = depth.Load(int3(at, 0)).r <= 0 ? 1 : 1 - exp(-Ahead(at) / 160);
    // the disc out of the picture: its rays go before what they come from is lost
    float2 out_ = max(max(first - disc, disc - last), 0) / (last.y - first.y);
    float shown = saturate(1 - max(out_.x, out_.y) / 0.35) * smoothstep(0.1, 0.35, -way.z);
    return float4(colour * part * (0.9 * exp(-angle / 0.2) + 1.1 * exp(-angle / 0.55)) * air * shown, 0);
}
)";

Constants g_sent{};
bool g_known = false;  // g_sent is of the view being drawn

}  // namespace

namespace sun_rays {

bool Wanted() { return effects::g_sun_rays && !menus::InFrontEnd(); }

void Send(const Camera& c) {
    const sun_moon::Body body = sun_moon::Now();
    const float strong = weather::Of(kStrong) * std::sqrt(body.light) * (body.moon ? kMoon : 1);
    Constants values{.view = view::Of(c),
                     .way = {Dot(body.way, c.right), Dot(body.way, c.up), Dot(body.way, c.back)},
                     .clouds = float(clouds::Wanted())};
    for (size_t i = 0; i < 3; i++) values.colour[i] = body.colour[i] * strong;
    d3d::Post(scene::kSunRays, reinterpret_cast<const float*>(&values), kFloats);
}

void Keep(const float* values, uint32_t count) {
    g_known = count == kFloats;
    if (g_known) std::memcpy(&g_sent, values, sizeof(g_sent));
}

void AddAir(gpu::RenderContext& context, const gpu::TargetBase& picture, gpu::Picture* depth, gpu::Picture& air) {
    if (!std::exchange(g_known, false) || g_sent.way[2] > -0.1f) return;
    Constants c = g_sent;
    gpu::Picture* found = c.clouds > 0 ? clouds::Found() : nullptr;
    if (!found || found->w != air.w) c.clouds = 0;
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "rays",
                       .in = {depth, c.clouds > 0 ? found : nullptr},
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Add};
    if (!view::Fit(c.view, picture, pass.rect)) return;
    for (int i = 0; i < 4; i++) pass.rect[i] = (pass.rect[i] + i / 2) / 2;
    context.RunPass(pass, air);
}

}  // namespace sun_rays
