// Beams of light in the air. On the console a lamp is a glow laid over the picture, the same in rain as on a clear night,
// and nothing is seen of the way its light goes.
//
// For each pixel the way from the camera to what it shows is followed through the space each lamp lights, and what the
// air there sends to the camera is added up. That is smooth, so it is worked out at half the size of the picture, at a
// few places of the way that differ from pixel to pixel, and evened out as it goes over the scene, whose depth tells
// which of the pixels belong together.
#include "game/light_beams.h"

#include <cstring>
#include <span>

#include "common/effects.h"
#include "game/light_hlsl.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;
using light_sources::Light;

namespace {

constexpr float kThick[] = {0.030f, 0.055f, 0.140f};  // what the air sends of the light, clear, cloudy and in rain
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

const char* const kHlsl = VIEW_HLSL("float3 up; float thick; float4 light_[4];") LIGHT_HLSL R"(
Texture2D<float4> air : register(t1);

static const int STEPS = 6;
static const float BULB = 2.6;   // metres around a lamp over which its light no longer grows
static const float FADES = 90;   // metres over which the air takes most of a beam on its way here
static const float MOST = 0.7;   // the brightest it gets, for what is behind to stay readable

float4 none(float4 p : SV_Position) : SV_Target { return 0; }

// of the whole picture, the pixel one of half its size stands for
float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }

// how the lamp's light is spread around it
float Spread(Light l, float3 from) {
    if (l.cone < -1) return 0.6;
    float along = dot(from, normalize(l.direction));
    // tighter than what the surfaces get, whose edge lies too far out for a beam to have a shape
    if (Hangs(l, up)) return smoothstep(0.55, 0.92, along);
    float beam = smoothstep(0.8, 0.99, along);
    return 0.2 * smoothstep(0.55, 0.9, along) + 1.6 * beam * beam;
}

float4 beam(float4 p : SV_Position) : SV_Target {
    float2 at = Whole(p.xy);
    float3 place = Place(at);
    float far = min(length(place), 400);
    float3 way = normalize(place);
    Light l = {light_[0].xyz, light_[0].w, light_[1].xyz, light_[1].w, light_[2].xyz, light_[2].w,
               light_[3].x, light_[3].y, light_[3].z, light_[3].w};
    // where the way passes closest to the lamp, and the part of it that is in its reach
    float nearest = dot(way, l.lamp), apart2 = max(dot(l.lamp, l.lamp) - nearest * nearest, 0);
    float inside = l.reach * l.reach - apart2;
    if (inside <= 0) return 0;
    inside = sqrt(inside);
    float begin = max(nearest - inside, 0.3), end = min(nearest + inside, far);
    if (end <= begin) return 0;
    // places at equal angles as the lamp sees them, which are closer together where the light is strong
    float apart = sqrt(apart2 + BULB * BULB);
    float low = atan((begin - nearest) / apart), high = atan((end - nearest) / apart);
    float sum = 0;
    for (int i = 0; i < STEPS; i++) {
        float t = nearest + apart * tan(lerp(low, high, (i + (Turn(p.xy) + Begin(p.xy) / 16)) / STEPS));
        float3 from = way * t - l.lamp;
        float away = length(from);
        from /= max(away, 1e-3);
        float left = saturate(1 - away / l.reach);
        // drops send light on more than back: a lamp ahead shows more of its beam than one shining away
        float on = 0.5 + 0.5 * dot(from, -way);
        // within a beam itself the camera would see only a veil over everything
        float clear = smoothstep(1, 7, t);
        sum += Spread(l, from) * left * clear * (0.35 + 1.5 * on * on * on);
    }
    float amount = sum / STEPS * (high - low) / apart * thick * exp(-max(nearest, 0) / FADES);
    return float4(l.colour * amount * l.core, 0);
}

// sixteen neighbours hold the sixteen ways the places were chosen in
float4 lay(float4 p : SV_Position) : SV_Target {
    float away = min(Ahead(p.xy), 500);
    float2 half_ = p.xy / 2 - 0.5;
    int2 corner = int2(floor(half_)) - 1;
    float2 part = frac(half_);
    float3 sum = 0;
    float weights = 1e-5;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            int2 there = corner + int2(x, y);
            float2 whole = there * 2 + 0.5;
            if (any(whole < first - 1) || any(whole > last + 1)) continue;
            // the first and last of the row by how far the pixel is between them: no steps from one pixel to the next
            float2 share = float2(x == 0 ? 1 - part.x : x == 3 ? part.x : 1, y == 0 ? 1 - part.y : y == 3 ? part.y : 1);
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

}  // namespace

namespace light_beams {

bool Wanted() { return effects::g_light_beams; }

void Send(const scene::Camera& c, const std::vector<Light>& lights) {
    float strength = float(effects::g_light_beams_percent) / 100;
    Constants head{
        .view = view::Of(c), .up = {c.right[1], c.up[1], c.back[1]}, .thick = weather::Of(kThick) * strength};
    const float* floats = reinterpret_cast<const float*>(&head);
    std::vector<float> values(floats, floats + kHeadFloats);
    for (const Light& light : lights)
        if (light.reach > kLeast) light_sources::Put(c, light, values);
    if (values.size() > kHeadFloats) d3d::Post(scene::kLightBeams, values.data(), uint32_t(values.size()));
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count < kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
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

    pass.ps = "beam";
    pass.blend = gpu::PassBlend::Add;
    std::span lights(values + kHeadFloats, (count - kHeadFloats) / kLightFloats * kLightFloats);
    for (size_t i = 0; i < lights.size(); i += kLightFloats) {
        std::memcpy(&c.light, &lights[i], sizeof(c.light));
        int32_t rect[4];
        std::copy(whole, whole + 4, rect);
        if (!light_sources::Bounds(c.view, c.light, rect)) continue;
        for (int j = 0; j < 4; j++) pass.rect[j] = (rect[j] + j / 2) / 2;
        if (pass.rect[0] < pass.rect[2] && pass.rect[1] < pass.rect[3]) context.RunPass(pass, *g_air);
    }

    pass.ps = "lay";
    pass.in[1] = g_air;
    std::copy(whole, whole + 4, pass.rect);
    context.RunPass(pass, *picture);
}

void Reset() { g_air = nullptr; }

}  // namespace light_beams
