#include "game/lens_drops.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "common/effects.h"
#include "game/rain.h"
#include "game/weather.h"

using namespace scene;

namespace {

constexpr float kWets = 2.5f, kDries = 1.5f;  // seconds
constexpr float kFast = 28;                   // metres a second at which none stands still any more
constexpr float kCut = 6;                     // metres: the camera is another one

const char* const kHlsl = R"(
cbuffer B : register(b1) {
    float4 part;  // of the picture: left, top, width and height
    float amount; float seconds; float wind; float blown;
};
Texture2D<float4> picture : register(t0);
SamplerState smooth : register(s0);

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 at = float2((id << 1) & 2, id & 2);
    return float4(at * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 Random(float3 cell) {
    uint3 u = uint3(int3(cell)) * uint3(1597334677u, 3812015801u, 2798796415u);
    uint n = u.x ^ u.y ^ u.z;
    uint3 r = n * uint3(1597334677u, 3812015801u, 2798796415u);
    r ^= r >> 15;
    r *= 2246822519u;
    return float3((r ^ (r >> 13)) & 0xFFFFFF) / 16777215;
}

// a drop as a lens: how it leans at this place, and how much of it there is
void Add(float2 from, float radius, float strength, inout float3 water) {
    float away = length(from) / radius;
    if (away >= 1) return;
    float there = smoothstep(1, 0.72, away) * strength;
    water = lerp(water, float3(from / radius * (0.35 + 0.65 * away * away), 1), there);
}

// Drops that stand where they fell, each for a time of its own; `cell` in heights of the picture
void Standing(float2 at, float cell, float seed, float share, inout float3 water) {
    float2 in_cells = at / cell, id = floor(in_cells);
    float3 r = Random(float3(id, seed));
    float beat = seconds * (0.10 + 0.10 * r.z) + r.x * 17, t = frac(beat);
    r = Random(float3(id, seed + 7 + floor(beat)));
    if (r.z > share) return;
    float radius = lerp(0.10, 0.30, r.x * r.y);
    float2 from = in_cells - id - lerp(radius + 0.02, 0.98 - radius, r.xy);
    // not quite round, and longer below
    from.x *= 1 + 0.25 * r.z;
    from.y *= from.y > 0 ? 0.85 : 1.1;
    Add(from, radius, smoothstep(0, 0.02, t) * smoothstep(1, 0.75, t), water);
}

// Drops heavy enough to run down, by fits and starts, over columns
void Running(float2 at, float seed, float share, inout float3 water) {
    static const float WIDE = 0.085, TALL = 0.62;
    float column = floor(at.x / WIDE);
    float3 r = Random(float3(column, seed, 3));
    float down = seconds * (0.05 + 0.05 * r.x) + 0.05 * sin(seconds * (0.7 + r.y) + r.z * 6.28) + r.y * 5;
    float y = at.y / TALL - down, row = floor(y);
    r = Random(float3(column, seed + 11, row));
    if (r.z > share) return;
    float x = (at.x / WIDE - column - 0.5 - (r.x - 0.5) * 0.4 - 0.07 * sin(at.y * 38 + r.y * 6.28)) * WIDE;
    float along = (frac(y) - 0.72) * TALL;  // 0 at the drop, less above it
    float radius = lerp(0.007, 0.012, r.y);
    Add(float2(x, along * (along > 0 ? 1 : 0.65)), radius, 1, water);
    // the wet way it leaves, which breaks up into beads
    float trail = -along / (0.4 * TALL);
    if (trail > 0 && trail < 1) {
        float bead = (frac(at.y * 46 + r.x) - 0.5) / 46;
        Add(float2(x, bead), radius * 0.42 * (1 - trail), 0.8 * (1 - trail), water);
    }
}

// Drops the wind drives away from the middle: cells around it, longer the farther out
void Driven(float2 at, float seed, float share, inout float3 water) {
    static const float AROUND = 34;
    float2 out_from = at - float2(0, 0.12);
    float away = max(length(out_from), 1e-3);
    float turn = (atan2(out_from.y, out_from.x) / 6.2832 + 0.5) * AROUND, column = floor(turn);
    float3 r = Random(float3(column, seed, 5));
    float way = log(away) * 1.5 - blown * (0.7 + 0.6 * r.x) + r.y * 7, row = floor(way);
    r = Random(float3(column, seed + 3, row));
    if (r.z > share) return;
    float across = (turn - column - 0.5 - (r.x - 0.5) * 0.5) / AROUND * 6.2832 * away;
    float along = (frac(way) - 0.6) / 1.5 * away;
    float radius = lerp(0.0035, 0.0075, r.y) * (0.6 + 0.6 * away);
    float2 bent = float2(across, along * (along > 0 ? 0.8 : 0.22));
    float2 outward = out_from / away, side = float2(-outward.y, outward.x);
    if (dot(bent, bent) < radius * radius) {
        float2 lean = side * bent.x + outward * bent.y;
        Add(lean, radius, 0.85 * smoothstep(0.12, 0.45, away), water);
    }
}

float4 lens(float4 p : SV_Position) : SV_Target {
    float2 whole;
    picture.GetDimensions(whole.x, whole.y);
    float2 at = (p.xy - part.xy - part.zw * 0.5) / part.w;  // in heights of the picture, from its middle
    // fewer where the road is
    float clear = lerp(0.35, 1, smoothstep(0.12, 0.55, length(at * float2(0.75, 1))));
    float still = saturate(1 - wind * 1.1) * clear * amount;
    float3 water = 0;
    if (still > 0.01) {
        Standing(at, 0.050, 1, 0.20 * still, water);
        Standing(at + 0.013, 0.085, 2, 0.22 * still, water);
        Running(at, 1, 0.30 * still, water);
        Running(at + float2(0.043, 0.2), 2, 0.22 * still, water);
    }
    if (wind > 0.02) {
        Driven(at, 1, 0.24 * wind * clear * amount, water);
        Driven(at, 2, 0.16 * wind * clear * amount, water);
    }
    [branch] if (water.z <= 0.004) discard;
    // a drop shows, turned over and small, what is around it
    float2 from = p.xy - water.xy * 0.13 * part.w;
    from = clamp(from, part.xy + 1, part.xy + part.zw - 1);
    float4 here = picture.Load(int3(p.xy, 0));
    float3 seen = 0;
    static const float2 AT[4] = {{-1.5, -0.5}, {0.5, -1.5}, {1.5, 0.5}, {-0.5, 1.5}};
    for (int i = 0; i < 4; i++) seen += picture.SampleLevel(smooth, (from + AT[i] * part.w / 1080) / whole, 0).rgb / 4;
    float edge = dot(water.xy, water.xy);
    seen = seen * (1.08 - 0.5 * edge) + 0.05 * saturate(-water.y) * edge;
    return float4(lerp(here.rgb, seen, water.z * 0.9), here.a);
}
)";

struct Constants {
    float part[4];
    lens_drops::Water water;
};

float g_amount = 0, g_blown = 0, g_wind = 0, g_seconds = 0;
Vec3 g_place{};

}  // namespace

namespace lens_drops {

bool Wanted() { return effects::g_rain && effects::g_lens_drops; }

Water Of(const Camera& camera) {
    const float now = weather::Seconds(), passed = now - std::exchange(g_seconds, now);
    const float falls = Wanted() ? rain::Fell() : 0;
    const Vec3 way = camera.place - std::exchange(g_place, camera.place);
    const float went = std::sqrt(Dot(way, way));
    if (passed < 0 || passed > 1) g_amount = 0;
    if (passed > 0 && passed <= 1) {
        const float most = falls > g_amount ? passed / kWets : passed / kDries;
        g_amount += std::clamp(falls - g_amount, -most, most);
        if (went < kCut) g_wind += (std::min(went / passed / kFast, 1.0f) - g_wind) * (1 - std::exp(-passed / 0.5f));
        g_blown += g_wind * passed * 0.9f;
    }
    return {
        .amount = g_amount, .seconds = std::fmod(now, 3600.0f), .wind = g_wind, .blown = std::fmod(g_blown, 900.0f)};
}

void Draw(gpu::RenderContext& context, gpu::TargetBase& picture, const int32_t place[4], const Water& water) {
    if (water.amount < 0.02f) return;
    gpu::Picture* seen = context.CopyTarget(picture);
    if (!seen) return;
    Constants c{.part = {float(place[0]), float(place[1]), float(place[2] - place[0]), float(place[3] - place[1])},
                .water = water};
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "lens", .in = {seen}, .constants = &c, .bytes = sizeof(c)};
    std::copy_n(place, 4, pass.rect);
    context.RunPass(pass, picture);
}

}  // namespace lens_drops
