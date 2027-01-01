// What the city is made of. The console's streets and walls are flat, with a texture of a few hundred pixels over many
// metres. Three things are added to the picture of the city alone, before cars and lights go over it:
//
// Relief: what is dark in a texture is mostly a joint, a crack or a hole, so the brightness of the picture is taken for
// height, and gives each pixel a direction of its own. Lamps, headlights and the wet road's reflections go by it.
// Grain: stones and stains worked out from the place in the world, finer than the texture, gone where they would be
// smaller than a pixel.
// Puddles: where the road is wet, water stands in the low places of a wide noise. wet_road.cpp reflects in them.
// Damp: as rain comes and goes (weather.cpp), drops leave spots that grow together, and it dries in patches.
#include "game/materials.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "game/city_shape.h"
#include "game/potholes_hlsl.h"
#include "game/rain.h"
#include "game/real_depth.h"
#include "game/view.h"
#include "game/water.h"
#include "game/waves_hlsl.h"
#include "game/weather.h"
#include "game/wet_road.h"
#include "xdk/d3d8.h"

namespace {

struct Constants {
    view::View view;
    // the camera's axes and place in the world
    float right[3], relief;
    float over[3], grain;
    float back[3], puddles;  // the height of the noise they begin at, 0 for none
    float place[3];
    float rings;  // seconds of play, where drops make rings in the puddles, 0 when none fall
    city_shape::Cover cover;
    float soaked, spots;  // how wet the ground is, 0 to 1, and whether drops make it so
    float falls;          // how hard it rains
    float bare, wet;      // how bright the ground is dry and wet, next to the game's; both 1 when rain does not change
    float holes;          // how deep the street is broken, 0 when it is not
    float waves, sea;     // of water.cpp: seconds, 0 for none, and 1 for the open sea
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL(
    "float3 right_; float relief; float3 over; float grain; float3 back; float puddles; float3 place; "
    "float rings;" COVER_CONSTANTS
    "float soaked; float spots; float falls; float bare; float wet; float holes; float waves; float sea;") FACES_HLSL
    R"(
Texture2D<float4> tops : register(t3);  // of `find`
)" COVER_HLSL R"(
Texture2D<float4> scene : register(t1);
Texture2D<float4> road : register(t2);   // of wet_road.cpp: how wet, and metres ahead
Texture2D<float4> faces : register(t3);  // what `find` made

static const float FADE = 60, FAR = 140;  // metres ahead, where it begins to go and is gone
static const float3 LUMA = float3(0.2126, 0.7152, 0.0722);

float3 World(float3 seen) { return right_ * seen.x + over * seen.y + back * seen.z; }
float3 Up() { return float3(right_.y, over.y, back.y); }

float Random(int2 cell) {
    uint n = uint(cell.x) * 1597334677u ^ uint(cell.y) * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xFFFFFF) / 16777215;
}
float Noise(float2 p) {
    float2 cell = floor(p), f = p - cell;
    f = f * f * (3 - 2 * f);
    int2 c = int2(cell);
    return lerp(lerp(Random(c), Random(c + int2(1, 0)), f.x), lerp(Random(c + int2(0, 1)), Random(c + 1), f.x), f.y);
}
// how much of a noise with cells of `size` metres is left where a pixel covers `pixel`
float Left(float size, float pixel) { return saturate(1.5 - 1.6 * pixel / size); }

)" RINGS_HLSL POTHOLES_HLSL WAVES_HLSL R"(
struct Surface {
    float3 at, normal;      // as the camera sees them
    float3 across, along;   // to the next pixel
    float pixel;            // metres it covers, the longer way
    float2 flat;            // the place on the surface, in metres of the world
    float level;            // 1 for ground, 0 for walls
};
Surface Find(float2 p) {
    Surface s;
    s.at = Place(p);
    s.across = Step(p, s.at, float2(1, 0));
    s.along = Step(p, s.at, float2(0, 1));
    s.normal = normalize(cross(s.along, s.across));
    s.pixel = max(length(s.across), length(s.along));
    float3 world = place + World(s.at), faces_to = World(s.normal);
    s.level = smoothstep(0.6, 0.9, faces_to.y);
    s.flat = s.level > 0 ? world.xz : float2(abs(faces_to.x) > abs(faces_to.z) ? world.z : world.x, world.y);
    return s;
}

float Bright(float2 p) { return log(dot(scene.Load(int3(clamp(p, first, last), 0)).rgb, LUMA) + 0.03); }

// metres; of the grain
float Height(float2 at, float pixel) {
    return Noise(at / 0.018) * 0.0016 * Left(0.018, pixel) + Noise(at / 0.05 + 7) * 0.0030 * Left(0.05, pixel) +
           Noise(at / 0.16 + 31) * 0.0045 * Left(0.16, pixel);
}

// round marks of drops, each cell's when so much of the ground is wet
float Drops(float2 at, float size, float much, float pixel) {
    float2 cell = floor(at / size), t = (frac(at / size) - 0.5) * size;
    float own = Random(int2(cell) + int(size * 1000));
    float2 off = (float2(Random(int2(cell) + 57), Random(int2(cell) + 91)) - 0.5) * size * 0.5;
    float wide = size * 0.75 * saturate((much * 1.7 - own) * 1.4);
    return wide <= 0 ? 0 : saturate((wide - length(t - off)) / max(pixel, 0.002) + 0.5);
}
// how wet the place is, of ground that is so in part
float Damp(Surface s, float away) {
    if (soaked <= 0 || soaked >= 1) return soaked;
    float wide = Noise(s.flat / 8.3 + 40) * 0.5 + Noise(s.flat / 2.7 + 13) * 0.3 +
                 lerp(0.5, Noise(s.flat / 0.7 + 3), Left(0.7, s.pixel)) * 0.2;
    float edge = lerp(0.86, 0.10, soaked), soft = 0.05 + 0.1 * saturate(s.pixel);
    float dries = smoothstep(edge - soft, edge + soft, wide);
    float much = saturate(soaked * (0.7 + 0.6 * wide) + 0.3 * soaked * soaked), left = Left(0.12, s.pixel);
    float gets = much;
    [branch] if (spots > 0 && left > 0) {
        float marks = max(Drops(s.flat, 0.11, much, s.pixel), Drops(s.flat.yx + 5.3, 0.067, much, s.pixel));
        gets = lerp(much, marks, left);
    }
    return lerp(soaked, lerp(dries, gets, spots), saturate((FAR - away) / (FAR - FADE)));
}

float Puddle(Surface s, float2 p) {
    if (puddles <= 0) return 0;
    // The road's texture has dry spots of a texel, which would show as squares in the water: what is around counts
    float wet = 0;
    for (int i = 0; i < 12; i++) {
        float2 turned;
        sincos(i * 2.4, turned.y, turned.x);
        float wide = sqrt((i + 0.5) / 12) * 0.35 / -s.at.z / high * scale.y;
        float2 kept = road.Load(int3(clamp(p + turned * float2(wide, wide * 0.4), first, last), 0)).rg;
        wet += kept.r > 0 && abs(kept.g + s.at.z) < 0.4 + 0.02 * -s.at.z ? 1.0 / 12 : 0;
    }
    if (abs(road.Load(int3(p, 0)).g + s.at.z) > 0.02 + 0.01 * -s.at.z) return 0;
    wet = smoothstep(0.3, 0.7, wet);
    if (wet <= 0) return 0;
    float height = Noise(s.flat / 6.1) * 0.5 + Noise(s.flat / 2.3 + 17) * 0.32 +
                   lerp(0.5, Noise(s.flat / 0.6 + 5), Left(0.6, s.pixel)) * 0.18;
    // water runs off a slope
    float steep = saturate((0.9985 - World(s.normal).y) / 0.006);
    float stands = smoothstep(0, 0.035 + 0.1 * s.pixel, height - puddles - 0.3 * steep);
    [branch] if (holes > 0 && soaked > 0 && s.pixel < 0.12) {
        Hole hole = FindHole(s.flat);
        if (hole.size > 0) stands = max(stands, smoothstep(0, 0.012, HoleDepth(hole, s.flat) - HoleWater(hole, soaked)));
    }
    return wet * stands * saturate((FAR + s.at.z) / (FAR - FADE));
}

// the waves of the sea and canals: a mirror twice over
float4 Water(float2 p, float away) {
    float3 at = Place(p), world = place + World(at);
    float covers;
    float2 flat_ = OnSea(place, world, wide / scale.x, sea, covers);
    float2 slope = WavesAt(flat_, waves, covers, sea).slope;
    [branch] if (rings > 0 && covers < 0.03 && !Covered(world)) slope -= Rings(world.xz, rings) * sqrt(falls) * 0.11;
    float3 leans = normalize(float3(-slope.x, 1, -slope.y));
    return float4(Packed(float3(dot(leans, right_), dot(leans, over), dot(leans, back))), 1, 2);
}
// that drawn after `find`, which `road` has here with metres ahead in its last number
float4 water(float4 p : SV_Position) : SV_Target {
    float4 open = road.Load(int3(p.xy, 0));
    float away = open.a;
    if (away <= 0 || open.r < 0) discard;
    return Water(p.xy, away);
}

float4 find(float4 p : SV_Position) : SV_Target {
    float away = Ahead(p.xy);
    float2 marked = road.Load(int3(p.xy, 0)).rg;
    [branch] if (waves > 0 && marked.r > 1.5 && abs(marked.g - away) < 0.02 + 0.01 * away) return Water(p.xy, away);
    if (away > FAR) return 0;
    Surface s = Find(p.xy);
    float left = saturate((FAR - away) / (FAR - FADE));
    float puddle = Puddle(s, p.xy), damp = Damp(s, away);
    // under a roof it stays as dry as it was
    [branch] if (bare != wet && damp > 0 && Covered(place + right_ * s.at.x + over * s.at.y + back * s.at.z)) damp = 0;

    // The slope of a height known at neighbouring pixels (Mikkelsen, "Bump Mapping Unparametrized Surfaces on the
    // GPU", 2010)
    float2 slope = 0;
    if (relief > 0) {
        float deep = 0.010 + 0.25 * min(s.pixel, 0.06);
        slope = float2(Bright(p.xy + float2(1, 0)) - Bright(p.xy - float2(1, 0)),
                       Bright(p.xy + float2(0, 1)) - Bright(p.xy - float2(0, 1))) * 0.5 * deep;
    }
    float3 one = cross(s.along, s.normal), two = cross(s.normal, s.across);
    float area = dot(s.across, one);
    float3 leans = (slope.x * one + slope.y * two) / (abs(area) < 1e-9 ? 1e-9 : area);
    leans /= 1 + length(leans) / 0.6;
    if (grain > 0) {
        // walls have less of it than the road
        float by = max(s.pixel, 0.008), here = Height(s.flat, s.pixel);
        float2 g = float2(Height(s.flat + float2(by, 0), s.pixel) - here, Height(s.flat + float2(0, by), s.pixel) - here);
        g *= lerp(0.35, 1, s.level) / by;
        float3 to = World(s.normal);
        float3 lean = s.level > 0 ? float3(g.x, 0, g.y)
                                  : (abs(to.x) > abs(to.z) ? float3(0, g.y, g.x) : float3(g.x, g.y, 0));
        leans += float3(dot(lean, right_), dot(lean, over), dot(lean, back));
    }
    leans -= s.normal * dot(leans, s.normal);
    leans *= left * (1 - puddle);
    [branch] if (puddle > 0 && rings > 0 && !Covered(place + right_ * s.at.x + over * s.at.y + back * s.at.z)) {
        float2 ring = Rings(s.flat, rings) * puddle * sqrt(falls) * 0.11 * Left(0.03, s.pixel);
        leans += float3(dot(float3(ring.x, 0, ring.y), right_), dot(float3(ring.x, 0, ring.y), over),
                        dot(float3(ring.x, 0, ring.y), back));
    }
    float3 normal = normalize(s.normal - leans);
    return float4(Packed(normal), 1 + damp, puddle);
}

// brighter or darker than it was
float4 paint(float4 p : SV_Position) : SV_Target {
    float away = Ahead(p.xy);
    if (away > FAR) return 0;
    Surface s = Find(p.xy);
    float4 kept = faces.Load(int3(p.xy, 0));
    if (kept.w > 1.5) return 0;  // painted by water.cpp
    float3 seen = scene.Load(int3(p.xy, 0)).rgb;
    float left = saturate((FAR - away) / (FAR - FADE)), much = 1;
    // the city's light comes from above: edges that face up catch it
    if (relief > 0) much += 1.1 * clamp(dot(Unpacked(kept.xy) - s.normal, Up()), -0.4, 0.4) * (1 - s.level);
    if (grain > 0) {
        float2 at = s.flat;
        float stones = (Noise(at / 0.014 + 3) - 0.5) * 0.45 * Left(0.014, s.pixel) +
                       (Noise(at / 0.045 + 11) - 0.5) * 0.40 * Left(0.045, s.pixel);
        float stains = (Noise(at / 0.9 + 2) - 0.5) * 0.16 * Left(0.9, s.pixel) + (Noise(at / 3.7) - 0.5) * 0.24 +
                       (Noise(at / 13 + 9) - 0.5) * 0.20;
        // rain leaves its marks down a wall
        float runs = (Noise(at / float2(0.35, 5) + 4) - 0.5) * 0.22 * Left(0.35, s.pixel);
        // no stains on windows with light in them, nor on lamps
        float dull = 1 - smoothstep(0.35, 0.7, max(seen.r, max(seen.g, seen.b)));
        much += lerp((stones * 0.35 + runs + stains * 0.4) * dull, stones + stains, s.level);
    }
    much *= lerp(1, lerp(bare, wet, saturate(kept.z - 1)), s.level);
    much = lerp(1, clamp(much, 0.4, 1.7), left);
    much *= 1 - 0.5 * kept.w;  // asphalt under water is darker
    return float4(seen * max(much - 1, 0), max(1 - much, 0));
}
)";

// Of the noise's range, 0 to 1 with most around its middle, what is above is under water: a few puddles on a clear
// night, a quarter of the road in rain.
constexpr float kPuddlesDry = 0.67f, kPuddlesRain = 0.57f;

// The game drew a rainy city's streets for rain, and those of a cloudy one for none: what is wet is darker
constexpr float kDryInRain = 1.25f, kWetInClouds = 0.78f;

gpu::Picture* g_faces = nullptr;
bool g_found = false;
Constants g_view;  // of the last view, fitted

// the roofs, when rain makes a difference under them
gpu::Picture* Tops(gpu::RenderContext& context) {
    return g_view.rings > 0 || g_view.bare != g_view.wet ? city_shape::Tops(context, g_view.cover) : nullptr;
}

}  // namespace

namespace materials {

bool Wanted() {
    return effects::g_surface_relief || effects::g_surface_grain || weather::Changes() ||
           ((effects::g_puddles || water::Wanted()) && wet_road::Wanted());
}

void Send(const scene::Camera& c) {
    Constants values{.view = view::Of(c),
                     .relief = effects::g_surface_relief ? 1.0f : 0.0f,
                     .grain = effects::g_surface_grain ? 1.0f : 0.0f,
                     .soaked = weather::Ground(),
                     .spots = weather::Spots(),
                     .falls = weather::Falls(),
                     .bare = 1,
                     .wet = 1,
                     .holes = effects::g_worn_road ? real_depth::Strength() : 0,
                     .waves = water::Seconds(),
                     .sea = water::Sea()};
    if (weather::Changes()) (weather::Now() == weather::kRainy ? values.bare = kDryInRain : values.wet = kWetInClouds);
    if (effects::g_puddles && wet_road::Wanted())
        values.puddles = std::lerp(kPuddlesDry, kPuddlesRain, std::sqrt(weather::Ground()));  // they dry last
    if (effects::g_rain && effects::g_rain_splashes && weather::Falls() > 0) values.rings = weather::Seconds();
    std::ranges::copy(c.right, values.right);
    std::ranges::copy(c.up, values.over);
    std::ranges::copy(c.back, values.back);
    std::ranges::copy(c.place, values.place);
    d3d::Post(scene::kMaterials, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    g_found = false;
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    Constants& c = g_view;
    std::memcpy(&c, values, sizeof(c));
    gpu::Picture* road = wet_road::Road();
    if (!road || road->w != picture->w || road->h != picture->h) {
        road = nullptr;
        c.puddles = 0;
    }
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    if (!ahead || !seen || !view::Ensure(context, g_faces, picture->w, picture->h, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;
    gpu::Picture* tops = Tops(context);
    gpu::PassInfo pass{
        .hlsl = kHlsl, .ps = "find", .in = {ahead, seen, road, tops}, .constants = &c, .bytes = sizeof(c)};
    if (!view::Fit(c.view, *picture, pass.rect) || !context.RunPass(pass, *g_faces)) return;
    g_found = true;
    pass.ps = "paint";
    pass.in[3] = g_faces;
    pass.blend = gpu::PassBlend::Over;
    context.RunPass(pass, *picture);
}

void AddWater(gpu::RenderContext& context, gpu::Picture& depth, gpu::Picture& water) {
    if (!g_found || g_faces->w != water.w || g_faces->h != water.h) return;
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "water",
                       .in = {&depth, nullptr, &water, Tops(context)},
                       .constants = &g_view,
                       .bytes = sizeof(g_view)};
    context.RunPass(pass, *g_faces);
}

gpu::Picture* Faces() { return g_found ? g_faces : nullptr; }
void Forget() { g_found = false; }

void Reset() {
    g_faces = nullptr;
    g_found = false;
}

}  // namespace materials
