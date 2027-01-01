#include "game/frame_ways.h"

#include <algorithm>
#include <cstring>

#include "game/motion_hlsl.h"

namespace {

constexpr float kBesideSeen = 60;  // metres

const char* const kHlsl = MOTION_HLSL R"(
Texture2D<float2> ways : register(t1);      // what Draw made

// FSR 3 tells two surfaces apart from about 4 % of their distance on
static const float NEARER = 0.92, OWN = 0.5;  // pixels off the city's movement: this moves by itself
float apart(float4 p : SV_Position) : SV_Target {
    float d = depth.Load(int3(p.xy, 0)).r;
    float2 at = p.xy - jitter;
    float4 here = float4(float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy), 1);
    float4 mine = float4(dot(own[0], here), dot(own[1], here), dot(own[2], here), 1);
    float3 was = float3(dot(before[0], mine), dot(before[1], mine), dot(before[2], mine));
    if (was.z > -0.05) return d;
    float2 city = middle + was.xy / -was.z / slopes * scale - at;
    if (length(ways.Load(int3(p.xy, 0)) - city) < OWN) return d;
    return saturate((d + depth_scale - 1) / NEARER - (depth_scale - 1));
}

// Vehicles in a picture of a quarter of the size: their movement, how high the camera is over the road they are on, and
// how much of each pixel they fill, the first three times the last
float4 vehicle(float4 p : SV_Position) : SV_Target {
    float4 sum = 0;
    float base = BY(city_own, float4(-own[0].w * own[0].xyz - own[1].w * own[1].xyz - own[2].w * own[2].xyz, 1)).y;
    for (int i = 0; i < 4; i++) {
        float2 to = floor(p.xy) * 4 + 1.5 + 2 * float2(i & 1, i >> 1);
        if (any(to > last)) continue;
        float2 its = to - jitter;
        float4 mine = float4(BY(own, float4(float3((its - middle) / scale * float2(wide, high), -1) * Ahead(to), 1)), 1);
        float3 was = BY(before, mine);
        if (any(mine.xyz < low.xyz) || any(mine.xyz > high_.xyz) || was.z > -0.05) continue;
        sum += float4(middle + was.xy / -was.z / slopes * scale - its, base, 1);
    }
    if (sum.w <= 0) discard;
    return sum / 4;
}
float4 nobody(float4 p : SV_Position) : SV_Target { return 0; }

// The road around a vehicle, as the picture shows it: how much of a disc vehicles fill is the share of their movement
Texture2D<float4> vehicles : register(t1);
SamplerState smooth : register(s0);
static const int LOOK = 24, DISC = 48;
static const float OVER = 0.3, SLOPE = 0.05;  // metres, and for each of distance: no more of what stands on the road
static const float NARROW = 0.15;
static const float FULL = 4;                  // a corner of a vehicle fills a quarter
static const float WIDE = 4;                  // of the way between the two; much less would fold the picture
float2 Spiral(int i) { return float2(cos(i * 2.399963), sin(i * 2.399963)); }
float4 beside(float4 p : SV_Position) : SV_Target {
    float2 size;
    vehicles.GetDimensions(size.x, size.y);
    size *= 4;
    const float most = (last.y - first.y) / 3;
    float4 near_ = 0;
    int i;
    for (i = 0; i < LOOK; i++)
        near_ += vehicles.SampleLevel(smooth, (p.xy + (i + 0.5) / LOOK * most * Spiral(i)) / size, 0);
    if (near_.w <= 0) discard;
    float2 at = p.xy - jitter;
    float3 seen = float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy);
    float4 there = float4(BY(city_own, float4(seen, 1)), 1);
    if (there.y > near_.z / near_.w + OVER + SLOPE * -seen.z) discard;
    float3 was = BY(city_before, there);
    if (was.z > -0.05) discard;
    float2 road = middle + was.xy / -was.z / slopes * scale - at;
    float2 off = near_.xy / near_.w - road;
    float apart = length(off);
    if (apart < OWN) discard;
    float reach = clamp(apart * WIDE, 8, most);
    // long the way the road comes out from behind the vehicle, and narrow across: a line beside it goes on as it is
    float2 along = off / apart * reach, across = float2(-along.y, along.x) * NARROW;
    float4 sum = 0;
    for (i = 0; i < DISC; i++) {
        float2 to = sqrt((i + 0.5) / DISC) * Spiral(i);
        sum += vehicles.SampleLevel(smooth, (p.xy + to.x * along + to.y * across) / size, 0);
    }
    if (sum.w <= 0) discard;
    return float4(sum.xy / sum.w, 0, saturate(FULL * sum.w / DISC));
}
// what leaves by the lower edge is in one of two frames only: there the movement comes to rest
static const float REST = 0.7;
float4 edge(float4 p : SV_Position) : SV_Target {
    float2 at = p.xy - jitter;
    float4 here = float4(float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy), 1);
    float4 mine = float4(dot(own[0], here), dot(own[1], here), dot(own[2], here), 1);
    float3 was = float3(dot(before[0], mine), dot(before[1], mine), dot(before[2], mine));
    if (was.z > -0.05) discard;
    float down = abs(middle.y + was.y / -was.z / slopes.y * scale.y - at.y), room = (last.y + 0.5 - p.y) * REST;
    if (down <= room) discard;
    return float4(0, 0, 0, 1 - room / down);
}
)";

}  // namespace

namespace frame_ways {

using motion::Body;
using motion::Constants;
using motion::Movement;

bool Apart(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
           const Movement& movement, const Body& city, gpu::Picture& ways, gpu::Picture& out) {
    const Constants c{
        .view = fitted, .jitter = {jitter[0], jitter[1]}, .slopes = {movement.wide, movement.high}, .body = city};
    return context.RunPass({.hlsl = kHlsl, .ps = "apart", .in = {&depth, &ways}, .constants = &c, .bytes = sizeof(c)},
                           out);
}

bool Settle(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
            const Movement& movement, const Body* bodies, gpu::Picture& vehicles, gpu::Picture& ways) {
    Constants c{.view = fitted, .jitter = {jitter[0], jitter[1]}, .slopes = {movement.wide, movement.high}};
    std::memcpy(c.city[0], bodies[0].own, sizeof(c.city[0]));
    std::memcpy(c.city[1], bodies[0].before, sizeof(c.city[1]));
    if (!context.RunPass({.hlsl = kHlsl, .ps = "nobody"}, vehicles)) return false;
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "vehicle", .in = {&depth}, .constants = &c, .bytes = sizeof(c)};
    for (size_t i = 1; i < size_t(movement.bodies); i++) {
        c.body = bodies[i];
        const scene::Vec3 to{c.body.own[0][3], c.body.own[1][3], c.body.own[2][3]};
        if (c.body.high[3] > 0 || scene::Dot(to, to) > kBesideSeen * kBesideSeen) continue;  // the first is a tyre
        if (!motion::Bounds(fitted, c.body.own, c.body.low, c.body.high, ways, pass.rect)) continue;
        for (int j = 0; j < 4; j++) pass.rect[j] = (pass.rect[j] + (j < 2 ? 0 : 3)) / 4;
        if (!context.RunPass(pass, vehicles)) return false;
    }
    const int32_t whole[4] = {int32_t(fitted.first[0]), int32_t(fitted.first[1]), int32_t(fitted.last[0]) + 1,
                              int32_t(fitted.last[1]) + 1};
    c.body = bodies[0];
    pass.blend = gpu::PassBlend::Alpha;
    pass.ps = "beside";
    pass.in[1] = &vehicles;
    std::copy_n(whole, 4, pass.rect);
    if (!context.RunPass(pass, ways)) return false;
    pass.ps = "edge";
    pass.in[1] = nullptr;
    pass.rect[1] = whole[3] - (whole[3] - whole[1]) / 4;
    return context.RunPass(pass, ways);
}

}  // namespace frame_ways
