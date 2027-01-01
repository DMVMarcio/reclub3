// The console's water is a flat sheet with two pictures: a small one of ripples, in seventeen steps, bends another of
// green water. Nothing is reflected in it. The sheet stays, and tells its colour and how much light falls there; the
// rest is painted over the picture twice in each view, after the ground and after glass, as the game draws water with
// both. Reflections come with those of the wet road.
//
// Fences and glass go over water before that. So the sheet is drawn in one hue and one alpha, and where the picture no
// longer has both, something covers it.
#include "game/water.h"

#include <array>
#include <cstring>
#include <string_view>
#include <utility>

#include "common/effects.h"
#include "game/net_session.h"
#include "game/materials.h"
#include "game/ray_look_hlsl.h"
#include "game/sun_moon.h"
#include "game/view.h"
#include "game/waves_hlsl.h"
#include "game/weather.h"
#include "game/wet_road.h"
#include "gpu/simple_dirty.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr float kMarked = -4100;  // in the first register of the vertex programs, which the city does without
// In the picture's alpha, where the console has how wet the road is: hardly at all, for it adds its reflections by that
constexpr const char* kMark = "1.0 / 255";
// Water the console leaves in the dark is still to be told by its hue, so this much is added to all of it
constexpr const char* kLeast = "0.03";
constexpr uint32_t kAllColours = 0x01010101;  // D3DCOLORWRITEENABLE, as the chip has it

struct Constants {
    view::View view;
    float right[3], seconds;  // the camera's axes and place in the world
    float over[3], sea;
    float back[3], shines;  // how bright the sun or the moon is
    float place[3], own;    // 1 where no reflections of wet_road.cpp follow; the renderer's to set
    float way[3], unused1;  // towards the sun or the moon, in the world
    float colour[3], unused2;
    float sky[3], unused3;  // over the roofs; the renderer's to set
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL(
    "float3 right_; float seconds; float3 over; float sea; float3 back; float shines; float3 place; float own;"
    "float3 way; float un1; float3 colour; float un2; float3 sky; float un3;") SKY_OVER_HLSL WAVES_HLSL R"(
Texture2D<float4> scene : register(t1);
Texture2D<float4> kept : register(t2);  // what `keep` made: the game's own colour there, and metres ahead

static const float LEAST = 0.03;  // kLeast

bool IsWater(float2 at) { return kept.Load(int3(at, 0)).a > 0; }
)" OPEN_WATER_HLSL R"(

float3 World(float3 seen) { return right_ * seen.x + over * seen.y + back * seen.z; }
float3 Eyes(float3 world) { return float3(dot(world, right_), dot(world, over), dot(world, back)); }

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

float4 keep(float4 p : SV_Position) : SV_Target {
    float4 seen = scene.Load(int3(p.xy, 0));
    if (abs(seen.a * 255 - 1) > 0.4 || seen.g < LEAST - 1.5 / 255) return 0;
    float away = Ahead(p.xy);
    if (any(abs(seen.rb - seen.g * float2(0.5, 1)) > 2.6 / 255)) return 0;
    // far away the depth is too coarse for a direction, and the hue tells enough: the sea goes on to the horizon
    if (away < 200 && World(Normal(p.xy, Place(p.xy))).y < 0.9) return 0;
    return float4(max(seen.rgb - LEAST * float3(0.5, 1, 1), 0), away);
}

// how near a shore or a wall is, 0 to 1 beside it
float Shore(float3 at, float3 world, float pixel) {
    float near = 0;
    [loop] for (int i = 0; i < 16; i++) {
        float2 turned;
        sincos(i * 2.4, turned.y, turned.x);
        float far = 0.15 + 2.4 * (i + 0.5) / 16;
        float3 to = at + Eyes(float3(turned.x, 0, turned.y) * far);
        if (to.z > -0.5) continue;
        float2 pixel_there = Pixel(to);
        if (any(pixel_there < first) || any(pixel_there > last) || kept.Load(int3(pixel_there, 0)).a > 0) continue;
        float3 there = place + World(Place(pixel_there)) - world;
        if (abs(there.y) < 0.02 || abs(there.y) > 0.9 || length(there.xz) > 3) continue;
        near = max(near, 1 - length(there.xz) / 2.8);
    }
    return near * saturate(2 - 4 * pixel);
}

float4 paint(float4 p : SV_Position) : SV_Target {
    float4 water = kept.Load(int3(p.xy, 0));
    if (water.a <= 0) discard;
    float3 at = Place(p.xy), world = place + World(at), eye = normalize(World(at));
    float pixel;
    float2 flat_ = OnSea(place, world, wide / scale.x, sea, pixel);
    Waves w = WavesAt(flat_, seconds, pixel, sea);
    float3 normal = normalize(float3(-w.slope.x, 1, -w.slope.y));
    float faces = saturate(dot(-eye, normal));

    // light goes into it and comes back coloured, more through the thin crests
    float level = 0.75 * pow(water.g, 0.75);  // the console's light goes by the corners of a coarse mesh
    float3 body = level * lerp(float3(0.80, 1.00, 0.97), float3(0.42, 0.98, 1.24), sea);
    body = max(body, 0) * (0.30 + lerp(0.30, 0.45, sea) * saturate(w.height * 2.6 - 0.2) + 1.6 * saturate(dot(w.slope, eye.xz) + 0.04));

    float shore = Shore(at, world, pixel);
    [branch] if (shore > 0) {
        // it laps: lines of foam that come in and leave
        float2 drift = world.xz + 0.12 * seconds * float2(0.7, 0.4);
        float bits = 0.55 * Noise(drift / 0.33) + 0.3 * Noise(drift / 0.12 + 9) + 0.15 * Noise(drift / 0.05);
        float comes = 0.5 + 0.5 * sin(seconds * 0.8 + 3 * Noise(world.xz / 5));
        float line_ = exp(-pow((shore - 0.62 - 0.28 * comes) / 0.12, 2)) + 0.8 * smoothstep(0.75, 1, shore);
        float foam = smoothstep(0.42, 0.75, bits + 0.32 * line_ - 0.12) * saturate(line_ + 0.3 * shore);
        body = lerp(body, (level + 0.05) * 2.1, foam * lerp(0.24, 0.85, sea));
    }

    [branch] if (own > 0) {
        float mirror = OpenMirror(max(faces, 0.04 + 0.5 * sqrt(w.lost))), metres;
        float3 ray = reflect(eye, normalize(lerp(float3(0, 1, 0), normal, 0.5)));
        ray.y = max(ray.y, 0.03);
        body = lerp(body, FarLook(p.xy, at, normalize(Eyes(ray)), Eyes(float3(0, 1, 0)), sky, metres), mirror * 0.9);
    }

    // the path of the sun or the moon
    float3 half_way = normalize(way - eye);
    float rough = 0.0012 + 0.9 * w.lost, along = saturate(dot(normal, half_way));
    float spread = along * along * (rough - 1) + 1;
    float glint = rough / (3.1416 * spread * spread);
    body += colour * shines * min(glint * 0.05, 1.6) * smoothstep(-0.02, 0.05, way.y);
    return float4(body, 0);  // for the console, no wet road
}
)";

bool g_drawing = false;  // the game's water, on the game's thread
bool g_changed = false;
std::array<float, 4> g_kept_register;
uint32_t g_kept_writes, g_kept_blend;
bool g_any = false;  // some was drawn since the last Send

gpu::Picture* g_water = nullptr;  // `keep`

// what it was before
uint32_t SetSimple(gpu::State& state, uint32_t method, uint32_t value) {
    gpu::MarkSimple(method / 4);
    return std::exchange(state.simple[method / 4], value);
}

bool Put(std::string& in, std::string_view what, std::string_view by) {
    const size_t at = in.rfind(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

}  // namespace

// draws a sheet of water, by the class of `water.shadert`: thiscall(mesh and how much of it)
X86_EXTERN_FUNC(__imp__sub_00359130);
X86_FUNC(sub_00359130) {
    g_drawing = water::Wanted();
    __imp__sub_00359130(ctx, base);
    g_drawing = false;
}

namespace water {

bool Wanted() { return effects::g_water; }
bool Any() { return g_any; }
float Seconds() { return Wanted() ? weather::Seconds() + 1 : 0; }
float Sea() {
    constexpr uint32_t kSanDiego = 0, kDetroit = 2;  // the sea and a river; Tokyo's are canals
    const uint32_t config = R32(net_session::kGameConfig);
    const uint32_t city = config ? R32(config + net_session::kCity) : kSanDiego;
    return city == kSanDiego ? 1.0f : city == kDetroit ? 0.6f : 0.0f;
}

void BeforeDraw(gpu::State& state) {
    g_changed = g_drawing && state.textures[0] && state.textures[1];
    if (!g_changed) return;
    g_any = true;
    g_kept_register = std::exchange(state.vsc[0], {kMarked, 0, 0, 0});
    // the picture's alpha, which the console keeps for wet roads, tells where it is until `keep` is done
    g_kept_blend = SetSimple(state, gpu::kMBlendEnable, 0);
    g_kept_writes = SetSimple(state, gpu::kMColorWriteEnable, kAllColours);
}

void AfterDraw(gpu::State& state) {
    if (!std::exchange(g_changed, false)) return;
    state.vsc[0] = g_kept_register;
    SetSimple(state, gpu::kMBlendEnable, g_kept_blend);
    SetSimple(state, gpu::kMColorWriteEnable, g_kept_writes);
}

void Send(const scene::Camera& c) {
    g_any = false;
    const sun_moon::Body body = sun_moon::Now();
    Constants values{
        .view = view::Of(c),
        .seconds = Seconds(),
        .sea = Sea(),
        .shines = body.light * (body.moon ? 0.6f : 1.0f),
    };
    std::ranges::copy(c.right, values.right);
    std::ranges::copy(c.up, values.over);
    std::ranges::copy(c.back, values.back);
    std::ranges::copy(c.place, values.place);
    std::ranges::copy(body.lights, values.way);
    std::ranges::copy(body.colour, values.colour);
    d3d::Post(scene::kWater, reinterpret_cast<const float*>(&values), kFloats);
}

uint32_t Variant(const gpu::State& state) { return state.vsc[0][0] == kMarked ? kVariant : 0; }

std::string Pixel(std::string hlsl) {
    Put(hlsl, "alphatest(outc.a);", "");
    // how bright the second picture is, all of it together, in the light that the game gives the place
    Put(hlsl, "return outc;",
        R"(outc = 0;
for (int one = 0; one < 9; one++) outc.rgb += tex1.SampleLevel(smp1, float2(one % 3, one / 3) / 3.0, 3).rgb / 9;
return float4(float3(0.5, 1, 1) * ()" +
            std::string(kLeast) + " + dot(outc.rgb * v0.rgb, float3(0.3, 0.59, 0.11))), " + kMark + ");");
    return hlsl;
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    Constants c{};
    std::memcpy(&c, values, sizeof(c));
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    if (!ahead || !seen || !view::Ensure(context, g_water, picture->w, picture->h, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;
    wet_road::ReadSky(state, c.sky);
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "keep", .in = {ahead, seen}, .constants = &c, .bytes = sizeof(c)};
    if (!view::Fit(c.view, *picture, pass.rect) || !context.RunPass(pass, *g_water)) return;
    c.own = wet_road::AddWater(context, *g_water) ? 0.0f : 1.0f;
    materials::AddWater(context, *ahead, *g_water);
    pass.ps = "paint";
    pass.in[2] = g_water;
    context.RunPass(pass, *picture);
}

void Reset() { g_water = nullptr; }

}  // namespace water
