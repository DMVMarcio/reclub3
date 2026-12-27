// The way from the camera to what a pixel shows is followed through the layer over the ground, and at some places of it
// is looked up how thick the mist is and what light it has. low_land.cpp says where it gathers; a noise that drifts with
// the wind parts it into banks. It is worked out at half the size of the picture, at places that differ from pixel to
// pixel, and evened out as it goes over the scene.
#include "game/low_mist.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "game/air.h"
#include "game/city_shape.h"
#include "game/light_hlsl.h"
#include "game/menus.h"
#include "game/street_air.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

namespace {

constexpr float kThick[] = {0.17f, 0.25f, 0.20f};  // of a metre's light it takes at its densest: clear, cloudy, rain
constexpr float kDrift = 0.35f;                    // of the wind's speed
constexpr float kWrap = 4096;                      // metres, after which the noise repeats
constexpr float kHeadlightScatter = 0.22f;
constexpr float kHeadlightCone = 0.42f;  // cosine of the softer edge in mist

struct Constants {
    air::Air air;
    float colour[3], thick;
    float middle[2], size, unused;
    float drift[4];
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);
static_assert(sizeof(Constants) <= gpu::kPassBytes);

const char* const kHlsl = AIR_HLSL(
    "float3 colour; float thick; float2 land_middle; float land_size; float unused4; "
    "float4 drift;") R"(
Texture2D<float4> low : register(t1);   // metres of the floor, and how much mist gathers there
Texture2D<float4> mist_ : register(t2);
SamplerState clamped : register(s0);

static const int STEPS = 12;
static const float TALL = 2.1;    // metres over the floor in which it thins to a third
static const float LAYER = 8;   // metres of it that are looked at
static const float FAR = 240;     // metres
static const float MOST = 0.52;   // of what is behind it that it hides
static const float LAMPS = 1.05;

float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }
float2 Low(float2 at) { return low.SampleLevel(clamped, (at - land_middle) / land_size + 0.5, 0).rg; }

float Noise(float2 p) {
    float2 cell = floor(p), f = p - cell;
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Random(float3(cell, 1)), Random(float3(cell + float2(1, 0), 1)), f.x),
                lerp(Random(float3(cell + float2(0, 1), 1)), Random(float3(cell + 1, 1)), f.x), f.y);
}
// how thick at a place of the world, 0 to 1
float Dense(float3 at) {
    float2 ground = Low(at.xz);
    float up_ = at.y - ground.x;
    if (ground.y <= 0.01 || up_ > LAYER || up_ < -3) return 0;
    float2 there = at.xz - drift.xy;
    float bank = Noise(there / 46) * 0.62 + Noise(there / 15 + 31 - drift.zw / 15) * 0.38;
    // the more of it gathers in a place, the fewer the gaps; its top rises and falls
    float much = smoothstep(0.66 - 0.38 * ground.y, 0.82 - 0.30 * ground.y, bank);
    float tall = TALL * (0.55 + 0.9 * Noise(there / 9 + 7 - drift.zw / 9));
    return ground.y * much * exp(-max(up_, 0) / tall) * (1 - smoothstep(LAYER * 0.6, LAYER, up_));
}

// the light it sends on, and how much of what is behind comes through
float4 march(float4 p : SV_Position) : SV_Target {
    float3 end = Place(Whole(p.xy));
    float away = min(length(end), FAR);
    float3 way = normalize(end), to = World(way);
    float roof = max(Low(place.xz).x, Low(place.xz + to.xz * away).x) + LAYER;
    float from = 1, until = away;
    if (place.y > roof) {
        if (to.y > -1e-4) return float4(0, 0, 0, 1);
        from = max(from, (roof - place.y) / to.y);
    } else if (to.y > 1e-4) {
        until = min(until, (roof - place.y) / to.y);
    }
    if (from >= until) return float4(0, 0, 0, 1);
    float3 light = 0;
    float left = 1, turn = (Turn(p.xy) * 15 + Begin(p.xy)) / 16;
    for (int i = 0; i < STEPS; i++) {
        // the places lie closer together near the camera
        float a = float(i) / STEPS, b = float(i + 1) / STEPS, s = lerp(a, b, turn);
        float t = from + (until - from) * s * s, wide_ = (until - from) * (b * b - a * a);
        float dense = Dense(place + to * t);
        if (dense <= 0.002) continue;
        // none right before the camera: it would veil all of the picture
        float stops = 1 - exp(-dense * thick * wide_ * smoothstep(2, 16, t));
        float3 at = way * t, lit = colour;
        for (uint l = 0; l < uint(lights); l++) {
            Light lamp = Sent(l);
            float3 there = lamp.lamp - at;
            float far = length(there);
            lit += lamp.colour * InAir(lamp, there / max(far, 1e-3), max(far, 1.2)) * LAMPS;
        }
        light += left * stops * lit;
        left *= 1 - stops;
    }
    return float4(light, left);
}

float4 lay(float4 p : SV_Position) : SV_Target {
    float away = min(Ahead(p.xy), 500);
    float2 half_ = p.xy / 2 - 2;
    int2 corner = int2(floor(half_));
    float2 part = frac(half_);
    float4 sum = 0;
    float weights = 1e-5;
    for (int y = 0; y < 5; y++) {
        for (int x = 0; x < 5; x++) {
            int2 there = corner + int2(x, y);
            float2 whole = there * 2 + 0.5;
            if (any(whole < first - 1) || any(whole > last + 1)) continue;
            float2 share = float2(x == 0 ? 1 - part.x : x == 4 ? part.x : 1, y == 0 ? 1 - part.y : y == 4 ? part.y : 1);
            float other = min(Ahead(Whole(there + 0.5)), 500);
            float weight = share.x * share.y / (0.02 + abs(other - away) / min(other, away));
            sum += mist_.Load(int3(max(there, 0), 0)) * weight;
            weights += weight;
        }
    }
    float4 mist = sum / weights;
    float hidden = 1 - mist.a, kept = MOST * (1 - exp(-hidden / MOST));
    float3 lit = mist.rgb * (kept / max(hidden, 1e-3));
    lit /= 1 + max(lit.r, max(lit.g, lit.b)) * 1.45;
    lit += (frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715)))) - 0.5) / 255 * (kept > 0.004);
    return float4(max(lit, 0), kept);
}
)";

gpu::Picture* g_mist = nullptr;  // half the picture's size

}  // namespace

namespace low_mist {

bool Wanted() { return effects::g_low_mist; }

void Send(const scene::Camera& camera, const std::vector<light_sources::Light>& lights) {
    if (menus::InGarage() || menus::InFrontEnd()) return;
    Constants c{.air = air::Of(camera, lights), .thick = weather::Of(kThick)};
    // Headlights are tuned to light surfaces. Putting that full beam into dense mist makes a bright patch near the car.
    for (uint32_t i = 0; i < uint32_t(c.air.lights); i++) {
        auto& light = c.air.light[i];
        if (!light_sources::IsHeadlight(light)) continue;
        light.colour = scene::operator*(light.colour, kHeadlightScatter);
        light.cone = kHeadlightCone;
    }
    // carried on by the wind of the moment, so that a change of it does not move all of the noise at once
    static float drift[4] = {};
    const scene::Vec3 wind = street_air::Wind(camera.place);
    for (int i = 0; i < 2; i++) {
        const float by = wind[size_t(i) * 2] * kDrift * street_air::Passed();
        drift[i] = std::fmod(drift[i] + by, kWrap);
        drift[2 + i] = std::fmod(drift[2 + i] + by * 0.7f, kWrap);
    }
    std::ranges::copy(drift, c.drift);
    d3d::Post(scene::kLowMist, reinterpret_cast<const float*>(&c), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    if (count != kFloats) return;
    Constants c;
    std::memcpy(&c, values, sizeof(c));
    gpu::TargetBase* picture = nullptr;
    int32_t rect[4];
    gpu::Picture* depth = air::Fit(context, state, c.air, picture, rect);
    if (!depth) return;
    city_shape::Land land{};
    gpu::Picture* low = city_shape::LowLand(context, land);
    if (!low ||
        !view::Ensure(context, g_mist, (picture->w + 1) / 2, (picture->h + 1) / 2, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;
    std::ranges::copy(land.middle, c.middle);
    c.size = land.size;
    // the colour the game gives its haze: the darker the hour, the more of the mist's light is the city's
    const uint32_t haze = state.rs[gpu::kRsFogColor];
    float most = 0.02f;
    for (int i = 0; i < 3; i++) most = std::max(most, c.colour[i] = float(haze >> (16 - 8 * i) & 0xFF) / 255);
    for (float& f : c.colour) f *= std::pow(most, -0.45f) * 0.65f;

    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "march", .in = {depth, low}, .constants = &c, .bytes = sizeof(c)};
    if (!context.RunPass(pass, *g_mist)) return;
    pass.ps = "lay";
    pass.in[1] = nullptr;
    pass.in[2] = g_mist;
    pass.blend = gpu::PassBlend::Over;
    std::copy(rect, rect + 4, pass.rect);
    context.RunPass(pass, *picture);
}

void Reset() { g_mist = nullptr; }

}  // namespace low_mist
