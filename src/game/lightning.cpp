// Lightning. The game has a flash of its own, which brightens the sky and the fog, and settings for it with each sky,
// but nothing on the Xbox ever sets it off. Here it goes off in rain, at places around the player, and our own passes add
// the rest: the clouds lit from inside and the bolt (clouds.cpp), and the street, whose walls and cars are lit from where
// it strikes.
#include "game/lightning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <random>

#include "common/effects.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace kernel;
using namespace scene;

namespace {

// the city's sky: the flash's start on the game's clock, whether there is one, and how strong it is
constexpr uint32_t kCity = 0x50715C, kSky = 0x444;
constexpr uint32_t kStart = 0x9C, kFlashes = 0xA8, kStrength = 0xBC;

constexpr float kStorm = 0.4f;                     // of weather::Falls, from where it does so
constexpr float kSoonest = 7, kLatest = 22;        // seconds from one to the next
constexpr float kNearest = 700, kFarthest = 2600;  // metres away
constexpr float kHeight = 480;                     // of the clouds' base
constexpr float kInSight = 0.6f;                   // of them come down below the clouds
constexpr float kLasts = 1.1f, kFades = 0.13f;     // seconds in all, and for a stroke to lose most of its light

struct Stroke {
    float at, strength;
};

lightning::Strike g_strike;
std::array<Stroke, 3> g_strokes;
float g_began = 0, g_next = kSoonest;
bool g_going = false;
uint32_t g_lit = 0;  // the sky whose flash we set

float Between(float least, float most) {
    static std::minstd_rand random{std::random_device{}()};
    return std::uniform_real_distribution(least, most)(random);
}

void Begin(float now, const Vec3& from) {
    float turn = Between(0, 6.2832f), away = Between(kNearest, kFarthest);
    g_strike = {.place = {from[0] + std::cos(turn) * away, kHeight, from[2] + std::sin(turn) * away},
                .seed = Between(0, 100),
                .seen = Between(0, 1) < kInSight ? 1.0f : 0.0f};
    // few and apart: a quick flicker is hard on the eyes
    g_strokes = {
        {{0, Between(0.3f, 0.5f)}, {Between(0.16f, 0.26f), 0.65f}, {Between(0.45f, 0.7f), Between(0.15f, 0.4f)}}};
    g_began = now;
    g_going = true;
}

float Flash(float since) {
    float flash = 0;
    for (const Stroke& s : g_strokes)
        if (since >= s.at) flash = std::max(flash, s.strength * std::exp(-(since - s.at) / kFades));
    return since < kLasts ? flash : 0;
}

struct Constants {
    view::View view;
    float way[3];  // to the strike, as the camera sees it
    float flash;
    float colour[3], unused;
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float3 way; float flash; float3 colour; float unused;") R"(
Texture2D<float4> picture : register(t1);

static const float AROUND = 0.45, STRAIGHT = 1.4;  // times what is there already: from all of the sky, and from the bolt
static const float LEAST = 0.035;                 // of the light, for what the console drew almost black

float4 flashed(float4 p : SV_Position) : SV_Target {
    if (depth.Load(int3(p.xy, 0)).r <= 0) return 0;
    float3 place = Place(p.xy);
    float faces = saturate(dot(Normal(p.xy, place), way) + 0.1);
    float3 own = picture.Load(int3(p.xy, 0)).rgb;
    // lamps and signs are bright by themselves: a flash adds little to them
    float grey = dot(own, float3(0.3, 0.6, 0.1));
    own = (lerp(own, grey, 0.4) + LEAST) * saturate(1 - grey) / (1 + 2 * grey);
    return float4(own * colour * flash * (AROUND + STRAIGHT * faces), 0);
}
)";

}  // namespace

namespace lightning {

const Strike& Now() { return g_strike; }

bool Wanted() { return effects::g_lightning; }

void Step(const scene::Camera& c) {
    uint32_t city = R32(kCity), sky = city ? R32(city + kSky) : 0;
    if (!sky) return;
    float now = weather::Seconds();
    if (now < g_began || now + kLatest < g_next) g_going = false, g_next = now + Between(kSoonest, kLatest);
    if (!Wanted() || weather::Now() != weather::kRainy) {
        g_strike.flash = 0;
        g_going = false;
        if (g_lit == sky) G<uint8_t>(sky + kFlashes) = 0;
        g_lit = 0;
        return;
    }
    if (!g_going && now >= g_next && weather::Falls() > kStorm) Begin(now, c.place);
    float since = now - g_began;
    if (g_going && since >= kLasts) g_going = false, g_next = now + Between(kSoonest, kLatest);
    g_strike.flash = g_going ? Flash(since) : 0;
    // the game's own begins at its full strength, which here is ours
    G<uint8_t>(sky + kFlashes) = g_going;
    G<float>(sky + kStart) = now;
    G<float>(sky + kStrength) = g_strike.flash;
    g_lit = sky;
}

void Send(const scene::Camera& c) {
    if (g_strike.flash < 0.01f) return;
    Vec3 to = g_strike.place - c.place;
    to = to * (1 / std::sqrt(scene::Dot(to, to)));
    Constants values{.view = view::Of(c),
                     .way = {scene::Dot(to, c.right), scene::Dot(to, c.up), scene::Dot(to, c.back)},
                     .flash = g_strike.flash,
                     .colour = {kColour[0], kColour[1], kColour[2]}};
    d3d::Post(scene::kFlash, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    gpu::Picture* own = context.CopyTarget(*picture);
    if (!read || !own) return;
    Constants c;
    std::memcpy(&c, values, sizeof(c));
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "flashed", .in = {read, own}, .constants = &c, .bytes = sizeof(c)};
    pass.blend = gpu::PassBlend::Add;
    if (view::Fit(c.view, *picture, pass.rect)) context.RunPass(pass, *picture);
}

}  // namespace lightning
