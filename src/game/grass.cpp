// Tufts stand on a grid of the world, each moved a little from its place, so that they are the same wherever one looks
// from. Their vertex shader finds the ground in the map of grass_land.cpp and takes the colour that the picture has
// there: with it come the light of lamps and headlights, the shadows and the hour. They are drawn from the farthest to
// the nearest, over a picture whose ground is lit and has no fog yet.
#include "game/grass.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "game/grass_land.h"
#include "game/menus.h"
#include "game/race_cars.h"
#include "game/street_air.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr size_t kCars = 8;     // that press the grass down and pull at it
constexpr float kCarsFar = 50;  // metres from the camera

struct Car {
    float place[3], speed;
    float way[2], along, across;
};
struct Constants {
    view::View view;
    float axis_x[3], seconds;  // the world's axes, as the camera sees them
    float axis_y[3], cars;
    float axis_z[3], cell;           // metres between the tufts of this ring
    float place[3], from;            // of the camera; metres in which the ring begins
    float corner[2], ahead_z, side;  // of the map; whether the ring's rows lie along x, and the side they come from
    float wind[2], to, rows;
    float size[2], wide_tuft, unused;
    Car car[kCars];
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

struct Ring {
    float cell, from, to, wide;
};
constexpr Ring kRings[] = {
    {0.34f, 23, 46, 0.66f}, {0.19f, 9, 24.5f, 0.46f}, {0.115f, 0, 10.5f, 0.34f}};  // the farthest first
constexpr float kBehind = 2;  // metres behind the camera that a ring still has rows

const char* const kHlsl = VIEW_HLSL(
    "float3 axis_x; float seconds; float3 axis_y; float cars; float3 axis_z; "
    "float cell; float3 place; float from; float2 corner; float ahead_z; float side; "
    "float2 wind; float to; float rows; float2 size; float wide_tuft; float unused_; "
    "float4 car[16];") R"(
Texture2D<float> ground : register(t1);
Texture2D<float4> picture : register(t2);

static const float TALL = 0.27;  // metres
static const int BLADES = 6;

struct Out {
    float4 at : SV_Position;
    float2 part : PART;                       // -1 to 1 across, 0 to 1 up
    float ahead : AHEAD;
    nointerpolation float3 colour : COLOUR;
    nointerpolation float3 own : OWN;         // its number, a pixel's width in `part`, and how much of it shows
};

float3 Hash(float2 at) {
    uint2 u = uint2(int2(at) + 65536);
    uint n = u.x * 1597334677u ^ u.y * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    n ^= n >> 13;
    return float3(n & 0x3FF, (n >> 10) & 0x3FF, (n >> 20) & 0x3FF) / 1023;
}
float Smooth(float2 at) {
    float2 c = floor(at), f = at - c;
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Hash(c).x, Hash(c + float2(1, 0)).x, f.x), lerp(Hash(c + float2(0, 1)).x, Hash(c + 1).x, f.x), f.y);
}
float3 Seen(float3 way) { return axis_x * way.x + axis_y * way.y + axis_z * way.z; }

Out tuft(uint id : SV_VertexID) {
    Out o = (Out)0;
    o.at = float4(2, 2, 0, 1);
    uint which = id / 6, n = id % 6, across_ = uint(2 * to / cell);
    float2 part = float2(n == 1 || n == 2 || n == 4 ? 1 : -1, n == 2 || n == 4 || n == 5 ? 1 : 0);
    // rows from the farthest to those behind the camera
    float row = side * (floor(to / cell) - float(which / across_)), column = float(which % across_) - floor(to / cell);
    float2 cell_ = floor(place.xz / cell) + (ahead_z > 0 ? float2(column, row) : float2(row, column));
    float3 own = Hash(cell_), more = Hash(cell_ + 7919);
    float2 at = (cell_ + 0.1 + 0.8 * own.xy) * cell;
    float2 off = at - place.xz;
    float far = length(off);
    // the rings meet in a mixture
    float edge = more.z * 1.5;
    if (far < from + edge * (from > 0) || far > to - (from > 0 ? 0 : 1.5 - edge)) return o;
    // half a place away from what is no lawn, so that none stands on the kerb
    int2 spot = int2((at - corner) / 0.2 - 0.5);
    if (any(spot < 0) || any(spot >= 511)) return o;
    float4 heights = float4(ground.Load(int3(spot, 0)), ground.Load(int3(spot + int2(1, 0), 0)),
                            ground.Load(int3(spot + int2(0, 1), 0)), ground.Load(int3(spot + 1, 0)));
    if (any(heights < -400)) return o;
    float2 part_ = frac((at - corner) / 0.2 - 0.5);
    float height = lerp(lerp(heights.x, heights.y, part_.x), lerp(heights.z, heights.w, part_.x), part_.y);
    float3 root = Seen(float3(off.x, height - place.y, off.y));
    if (root.z > -0.4) return o;
    // the ground it stands on is in the picture, and gives it its colour
    float2 pixel = Pixel(root);
    float2 out_of = max(first - pixel, pixel - last);
    if (any(out_of > (last - first) * 0.2)) return o;
    pixel = clamp(pixel, first, last);
    // that of a tuft standing just out of the picture can't be looked at
    if (all(out_of <= 0) && abs(Ahead(pixel) + root.z) > 0.25 - root.z * 0.03) return o;
    // single pixels of the lawn's picture are of any colour
    float3 colour = picture.Load(int3(pixel, 0)).rgb * 0.4;
    for (int k = 0; k < 4; k++) {
        float2 near_ = clamp(pixel + float2(k < 2 ? -5 : 5, k % 2 ? -2 : 2), first, last);
        colour += picture.Load(int3(near_, 0)).rgb * 0.15;
    }

    float tall = TALL * (0.55 + 0.45 * own.z) * (0.55 + 0.9 * Smooth(at / 2.3)) * (from > 0 ? 1.12 : 1);
    tall *= 1 - smoothstep(28, 45, far);
    // gusts run over a lawn as waves, and each tuft trembles by itself
    float strong = length(wind);
    float2 blows = wind / max(strong, 1e-3);
    float wave = sin(dot(at, blows) * 0.9 - seconds * (1.2 + strong * 0.5) + Smooth(at / 5) * 4);
    float2 bend = wind * (0.040 + 0.035 * wave) +
                  float2(-blows.y, blows.x) * sin(seconds * (3.1 + 2 * own.x) + own.y * 40) * 0.012 * strong;
    for (uint i = 0; i < uint(cars); i++) {
        float4 a = car[i * 2], b = car[i * 2 + 1];
        float2 there = at - a.xz, sideways = float2(-b.y, b.x);
        if (abs(a.y - height) > 2.5) continue;
        float l = dot(there, b.xy), s = dot(there, sideways);
        float2 out_ = max(abs(float2(l, s)) - b.zw, 0);
        float away = length(out_);
        tall *= lerp(0.3, 1, saturate(away / 0.25));  // under it
        bend += (b.xy * sign(l) * (out_.x > 0) + sideways * sign(s) * (out_.y > 0)) * 0.35 * exp(-away / 0.3);
        // the air it drags along
        float behind = -l - b.z;
        float pull = a.w * exp(-s * s / (b.w * b.w * 2 + max(behind, 0) * 0.3)) *
                     (behind > 0 ? exp(-behind / 6) : saturate(1 + behind / (2 * b.z)));
        bend += (b.xy * 0.030 + sideways * sign(s) * 0.012) * pull * (0.75 + 0.5 * sin(seconds * 23 + own.z * 30));
    }
    float bent = length(bend);
    bend *= min(1, 1.1 / max(bent, 1e-3));
    bent = min(bent, 1.1);

    float3 to_camera = -normalize(root);
    float3 right_ = normalize(cross(axis_y, to_camera));
    float half_ = wide_tuft / 2;
    // a bent tuft is as long, and so less high
    float3 tip = Seen(float3(bend.x, 1, bend.y)) * tall / sqrt(1 + bent * bent);
    float3 where = root + right_ * part.x * half_ + tip * part.y;
    if (where.z > -0.3) return o;
    o.at = float4(Pixel(where) / size * float2(2, -2) + float2(-1, 1), 0, 1);
    o.part = part;
    o.ahead = -where.z;
    o.colour = colour * (0.85 + 0.3 * more.x) * lerp(float3(1, 1, 1), float3(1.10, 1.04, 0.80), more.y * 0.7);
    o.own = float3(own.x * 100, -where.z * wide / scale.x / half_, saturate(tall / 0.05));
    return o;
}

float4 blades(Out i) : SV_Target {
    if (i.ahead > Ahead(i.at.xy) + 0.03 + i.ahead * 0.002) return 0;
    float cover = 0, shade = 0;
    float2 p = i.part;
    for (int k = 0; k < BLADES; k++) {
        float3 own = Hash(float2(i.own.x * 17, k * 13 + 5));
        float high_ = 0.5 + 0.5 * own.x, up = p.y / high_;
        if (up > 1) continue;
        // they stand close together, and fall outwards
        float out_ = (k + 0.5) / BLADES * 2 - 1;
        float middle_ = out_ * 0.34 + (own.y - 0.5) * 0.2 + (out_ * 0.42 + (own.z - 0.5) * 0.34) * p.y * up;
        float half_ = 0.075 * (1 - up * up * 0.92), soft = max(i.own.y, 1e-3);
        // a blade thinner than a pixel covers a part of it
        float here = saturate((half_ - abs(p.x - middle_)) / soft + 0.5) * min(1, 2 * half_ / soft);
        float bright = (0.62 + 0.80 * p.y) * (0.80 + 0.40 * own.z);
        shade = cover > 0 ? lerp(shade, bright, here) : bright;
        cover = cover + here * (1 - cover);
    }
    cover *= i.own.z * smoothstep(0, 0.22, p.y + 0.1 * sin(p.x * 9 + i.own.x));  // no line where it meets the ground
    return float4(i.colour * shade * cover, cover);
}
)";

}  // namespace

namespace grass {

bool Wanted() { return effects::g_grass; }

void Send(const Camera& c) {
    if (menus::InGarage() || menus::InFrontEnd()) return;
    Constants values{.view = view::Of(c), .seconds = weather::Seconds()};
    for (size_t i = 0; i < 3; i++) {
        const float row[3] = {c.right[i], c.up[i], c.back[i]};
        std::ranges::copy(row, i == 0 ? values.axis_x : i == 1 ? values.axis_y : values.axis_z);
    }
    std::ranges::copy(c.place, values.place);
    values.ahead_z = std::abs(c.back[2]) > std::abs(c.back[0]);
    values.side = (values.ahead_z > 0 ? c.back[2] : c.back[0]) > 0 ? -1.0f : 1.0f;
    const Vec3 wind = street_air::Wind(c.place);
    values.wind[0] = wind[0];
    values.wind[1] = wind[2];

    size_t cars = 0;
    auto add = [&](const Vec3& place, const Vec3& way, float speed, float along, float across) {
        const Vec3 to = place - c.place;
        if (cars == kCars || Dot(to, to) > kCarsFar * kCarsFar) return;
        values.car[cars++] = {{place[0], place[1], place[2]}, speed, {way[0], way[2]}, along, across};
    };
    for (const street_air::Mover& m : street_air::Movers()) add(m.place, m.way, m.speed, m.along, m.across);
    for (const race_cars::Car& car : race_cars::List()) add(car.place, car.axes[2] * -1, 0, car.high[2], car.high[0]);
    values.cars = float(cars);
    d3d::Post(scene::kGrass, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    Constants c;
    std::memcpy(&c, values, sizeof(c));
    const float at[2] = {c.place[0], c.place[2]};
    grass_land::Area area{};
    gpu::Picture* ground = grass_land::Map(context, at, area);
    if (!ground) return;
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .vs = "tuft",
                       .ps = "blades",
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Over,
                       .vertex_reads = true};
    if (!view::Fit(c.view, *picture, pass.rect)) return;
    pass.in[0] = context.ReadTarget(*depth);
    pass.in[1] = ground;
    pass.in[2] = context.CopyTarget(*picture);
    if (!pass.in[0] || !pass.in[2]) return;
    std::ranges::copy(area.corner, c.corner);
    c.size[0] = float(picture->w);
    c.size[1] = float(picture->h);
    for (const Ring& ring : kRings) {
        c.cell = ring.cell;
        c.from = ring.from;
        c.to = ring.to;
        c.wide_tuft = ring.wide;
        const uint32_t across = uint32_t(2 * ring.to / ring.cell);
        pass.vertices = across * uint32_t((ring.to + kBehind) / ring.cell) * 6;
        context.RunPass(pass, *picture);
    }
}

void Reset() { grass_land::Reset(); }

}  // namespace grass
