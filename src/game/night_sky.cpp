// The stars and the towns are worked out from the way each pixel of the sky looks at, so that they stand still in the
// world. A lamp of the city is a point no smaller than a pixel, which shows when nothing the picture has is before it.
#include "game/night_sky.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "common/effects.h"
#include "game/clouds.h"
#include "game/far_lamps.h"
#include "game/menus.h"
#include "game/sun_moon.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr float kNear = 110, kFar = 1500;  // metres in which lamps show here
constexpr float kStars[] = {1, 0.4f, 0};   // clear, cloudy, rain
constexpr float kTowns[] = {1, 0.6f, 0};
constexpr float kReaches[] = {620, 420, 260};  // metres in which the air takes two thirds of a lamp's light
constexpr float kDayLamps = 0.55f;             // of their light at dawn and dusk
constexpr size_t kMost = 2700;                 // lamps in a view
constexpr size_t kInPass = 900;

struct Constants {
    view::View view;
    float right[3], stars;  // the world's axes, as the camera sees them
    float up[3], towns;
    float back[3], clouds;
    float moon[3], reach;
    float seconds, lamps, unused[2];
};
struct Lamp {
    float place[3];  // as the camera sees it
    float colour;    // three bytes in one number
};
constexpr size_t kFloats = sizeof(Constants) / sizeof(float);
static_assert(sizeof(Constants) + kInPass * sizeof(Lamp) <= gpu::kPassBytes);

const char* const kHlsl = VIEW_HLSL(
    "float3 right; float stars; float3 up; float towns; float3 back; float clouds; "
    "float3 moon; float reach; float seconds; float lamps; float2 unused_; "
    "float4 lamp[900];") R"(
Texture2D<float4> found : register(t1);  // of clouds.cpp, half the size: in alpha what they let through
SamplerState smooth_ : register(s0);

static const float CELLS = 64;       // across each of the six sides the sky is parted into
static const float DISC = 0.021;     // half of the moon's width, in radians

float3 Random(float3 at) {
    uint3 u = uint3(int3(at) + 4096);
    uint n = u.x * 1597334677u ^ u.y * 3812015801u ^ u.z * 2654435761u;
    n = (n ^ (n >> 15)) * 2246822519u;
    n ^= n >> 13;
    return float3(n & 0x3FF, (n >> 10) & 0x3FF, (n >> 20) & 0x3FF) / 1023;
}

// way: in the world; wide_: radians of a pixel
float3 Stars(float3 way, float wide_) {
    float3 size = abs(way);
    float side;
    float2 at;
    if (size.y >= size.x && size.y >= size.z) side = way.y > 0 ? 0 : 1, at = way.xz / size.y;
    else if (size.x >= size.z) side = way.x > 0 ? 2 : 3, at = way.yz / size.x;
    else side = way.z > 0 ? 4 : 5, at = way.xy / size.z;
    float3 sum = 0;
    // many faint ones and few bright: the cells of the second are larger
    for (int layer = 0; layer < 2; layer++) {
        float cells = layer ? CELLS * 0.36 : CELLS;
        float2 place = (at * 0.5 + 0.5) * cells, cell = floor(place);
        float3 own = Random(float3(cell, side + layer * 8)), more = Random(float3(cell, side + 100 + layer * 8));
        if (own.z > (layer ? 0.55 : 0.6)) continue;
        // the way to the star itself, as angles on a cube's side are not those of the sky
        float2 there = ((cell + 0.2 + 0.6 * own.xy) / cells - 0.5) * 2;
        float3 star = side < 2 ? float3(there.x, side < 1 ? 1 : -1, there.y)
                    : side < 4 ? float3(side < 3 ? 1 : -1, there.x, there.y) : float3(there.x, there.y, side < 5 ? 1 : -1);
        float away = length(normalize(star) - way) / wide_;
        float bright = layer ? 0.5 + 1.4 * pow(more.x, 4) : 0.08 + 0.36 * more.x * more.x;
        // they flicker, more the lower they stand
        bright *= 1 + (0.12 + 0.35 * exp(-way.y * 5)) * sin(seconds * (2.3 + 5 * more.z) + own.x * 60);
        float body = exp(-away * away / (layer ? 1.5 : 0.9)) + (layer ? 0.05 * bright * exp(-away * 0.6) : 0);
        float3 colour = lerp(float3(1, 0.80, 0.60), float3(0.72, 0.84, 1), smoothstep(0.1, 0.6, more.y));
        sum += colour * bright * body;
    }
    return sum;
}

float Slow(float at) {
    float cell = floor(at), f = at - cell;
    f = f * f * (3 - 2 * f);
    return lerp(Random(float3(cell, 7, 200)).x, Random(float3(cell + 1, 7, 200)).x, f);
}
// lights of towns that would lie some kilometres away, low over the edge of the land
float3 Towns(float3 way, float wide_) {
    if (way.y > 0.04 || way.y < -0.012) return 0;
    float turn = atan2(way.z, way.x);
    float town = smoothstep(0.42, 0.8, Slow(turn * 5.1 + 40) * 0.65 + Slow(turn * 17 + 90) * 0.35);
    if (town <= 0) return 0;
    float3 sum = float3(1, 0.72, 0.48) * 0.05 * town * exp(-abs(way.y) / 0.008);  // the air over them
    const float2 cell_size = float2(0.0034, 0.0011);
    float2 place = float2(turn, way.y) / cell_size, cell = floor(place);
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        float2 c = cell + float2(x, y);
        float3 own = Random(float3(c, 210)), more = Random(float3(c, 211));
        float high_ = (c.y + 0.5) * cell_size.y;
        if (own.z > town * exp(-max(high_, 0) / (0.0012 + 0.0022 * town * Slow(turn * 60))) * 0.6) continue;
        float2 to = (c + 0.15 + 0.7 * own.xy - place) * cell_size / wide_;
        float3 colour = more.y < 0.6 ? float3(1, 0.70, 0.40) : more.y < 0.9 ? float3(0.85, 0.92, 1) : float3(1, 0.25, 0.18);
        sum += colour * (0.05 + 0.32 * more.x * more.x * more.x) * exp(-dot(to, to) / 0.9) *
               (1 + 0.2 * sin(seconds * (3 + 4 * more.z) + own.x * 50));
    }
    return sum;
}

float4 sky(float4 p : SV_Position) : SV_Target {
    if (depth.Load(int3(p.xy, 0)).r > 0) return 0;
    float3 seen = normalize(float3((p.xy - middle) / scale * float2(wide, high), -1));
    float3 way = float3(dot(seen, right), dot(seen, up), dot(seen, back));
    float wide_ = high / abs(scale.y);
    float left = 1;
    [branch] if (clouds > 0) {
        float2 size;
        found.GetDimensions(size.x, size.y);
        float4 cloud = found.SampleLevel(smooth_, p.xy / 2 / size, 0);
        left = cloud.a < 0 ? 1 : saturate(cloud.a);
    }
    float3 light = 0;
    [branch] if (stars > 0 && way.y > 0.02) {
        float from_moon = acos(clamp(dot(seen, moon), -1, 1));
        light = Stars(way, wide_) * stars * left * left * smoothstep(0.02, 0.30, way.y) *
                smoothstep(DISC, DISC + 0.22, from_moon);
    }
    light += Towns(way, wide_) * towns;
    return float4(max(light, 0), 0);
}

struct Out {
    float4 at : SV_Position;
    nointerpolation float3 colour : COLOUR;
    nointerpolation float4 where : WHERE;  // its pixel, its distance ahead and half its size, in pixels
};
Out place_lamp(uint id : SV_VertexID) {
    Out o = (Out)0;
    uint n = id % 6;
    float2 corner = float2(n == 1 || n == 2 || n == 4 ? 1 : -1, n == 2 || n == 4 || n == 5 ? 1 : -1);
    float4 a = lamp[id / 6];
    uint packed = uint(a.w);
    o.colour = float3(packed >> 16, (packed >> 8) & 0xFF, packed & 0xFF) / 255;
    float away = length(a.xyz);
    float2 pixel = Pixel(a.xyz);
    float size = max(0.55 / away / high * abs(scale.y), 0.75);
    o.where = float4(pixel, -a.z, size);
    float2 at = pixel + corner * (size * 5 + 1);
    o.at = float4((at - (first + last) / 2) / ((last - first + 1) / 2) * float2(1, -1), 0, 1);
    // from where the game's own glows have ended, and less for each metre of air
    o.colour *= smoothstep(110, 210, away) * exp(-away / reach) * lamps;
    return o;
}
float4 shine(Out i) : SV_Target {
    // it shows by what stands at its middle, not at each pixel of its glow: the edge of a roof would cut it
    if (any(i.where.xy < first) || any(i.where.xy > last)) return 0;
    if (Ahead(i.where.xy) < i.where.z - 6) return 0;
    float away = length(i.at.xy - i.where.xy) / i.where.w;
    float body = exp(-away * away * 0.8) + 0.10 * exp(-away * 0.9) * saturate(5 - away);
    return float4(i.colour * body, 0);
}
)";

float Packed(const Vec3& colour) {
    uint32_t all = 0;
    for (float f : colour) all = all << 8 | uint32_t(std::clamp(f, 0.0f, 1.0f) * 255);
    return float(all);
}

}  // namespace

namespace night_sky {

bool Wanted() { return effects::g_night_sky; }

void Send(X86Context& ctx, const Camera& c) {
    if (menus::InGarage()) return;
    const sun_moon::Body body = sun_moon::Now();
    Constants values{.view = view::Of(c), .clouds = float(clouds::Wanted()), .seconds = weather::Seconds()};
    // turned about, for the way from the camera's axes to the world's
    for (int i = 0; i < 3; i++) {
        const float row[3] = {c.right[i], c.up[i], c.back[i]};
        std::ranges::copy(row, i == 0 ? values.right : i == 1 ? values.up : values.back);
    }
    const float moon[3] = {Dot(body.way, c.right), Dot(body.way, c.up), Dot(body.way, c.back)};
    std::ranges::copy(moon, values.moon);
    values.stars = body.moon ? weather::Of(kStars) : 0;
    values.lamps = body.moon ? 1 : kDayLamps;
    values.reach = weather::Of(kReaches);
    values.towns = body.moon ? weather::Of(kTowns) : 0;  // the sky of the other hours is brighter than they are

    std::vector<std::pair<float, Lamp>> lamps;
    for (const auto& cell : far_lamps::Step(ctx)) {
        for (const far_lamps::Lamp& l : cell) {
            const Vec3 to = l.place - c.place;
            const float ahead = -Dot(to, c.back), away = Dot(to, to);
            if (ahead < kNear * 0.5f || away < kNear * kNear || away > kFar * kFar) continue;
            const float x = Dot(to, c.right), y = Dot(to, c.up);
            if (std::abs(x) > ahead * c.wide * 1.02f || std::abs(y) > ahead * c.high * 1.02f) continue;
            lamps.push_back({away, {{x, y, -ahead}, Packed(l.colour * std::min(0.4f + l.size * 0.25f, 1.0f))}});
        }
    }
    if (lamps.size() > kMost) {
        std::ranges::nth_element(lamps, lamps.begin() + kMost, {}, &std::pair<float, Lamp>::first);
        lamps.resize(kMost);
    }
    std::vector<float> out(kFloats + lamps.size() * 4);
    std::memcpy(out.data(), &values, sizeof(values));
    for (size_t i = 0; i < lamps.size(); i++) std::memcpy(out.data() + kFloats + i * 4, &lamps[i].second, sizeof(Lamp));
    d3d::Post(scene::kNightSky, out.data(), uint32_t(out.size()));
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count < kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    if (!read) return;
    std::vector<uint8_t> bytes(gpu::kPassBytes);
    Constants& c = *reinterpret_cast<Constants*>(bytes.data());
    std::memcpy(&c, values, sizeof(c));
    gpu::Picture* found = c.clouds > 0 ? clouds::Found() : nullptr;
    if (!found || found->w != (picture->w + 1) / 2) {
        c.clouds = 0;
        c.stars *= 0.5f;  // the console's sky has clouds painted on it, which hide none
    }
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "sky",
                       .in = {read, c.clouds > 0 ? found : nullptr},
                       .constants = bytes.data(),
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Add};
    if (!view::Fit(c.view, *picture, pass.rect)) return;
    if (c.stars > 0 || c.towns > 0) context.RunPass(pass, *picture);
    pass.vs = "place_lamp";
    pass.ps = "shine";
    const size_t all = (count - kFloats) / 4;
    for (size_t i = 0; i < all; i += kInPass) {
        const size_t some = std::min(all - i, kInPass);
        std::memcpy(bytes.data() + sizeof(c), values + kFloats + i * 4, some * sizeof(Lamp));
        pass.bytes = sizeof(c) + some * sizeof(Lamp);
        pass.vertices = uint32_t(some * 6);
        context.RunPass(pass, *picture);
    }
}

}  // namespace night_sky
