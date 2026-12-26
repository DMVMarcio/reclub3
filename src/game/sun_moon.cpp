// The sun at dawn and dusk and the moon at midnight. The console paints a glow on its sky where the sun is low, puts a
// glare over it, and has no moon, though it keeps a direction for one. Both stand here where the game has them, the moon
// higher up, as a disc behind the clouds and the light that the air around it sends on.
#include "game/sun_moon.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "game/clouds.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace kernel;
using namespace scene;

namespace {

// what the game shines the glare of its sun or moon with
constexpr uint32_t kGlare = 0x50710C, kGlareYaw = 0x90, kGlarePitch = 0x94;
constexpr uint32_t kConditions = 0x53F2E0, kHour = 0x4;
enum Hour { kDawn, kMidnight, kDusk };

constexpr float kMoonPitch = 0.56f;   // the game's 0.31 is behind the buildings from almost everywhere
constexpr float kSunPitch = 0.075f;   // the least, for its light to come over the city's edge
constexpr float kLightPitch = 0.17f;  // lower, and nothing but the highest roofs would be lit
constexpr Vec3 kDawnLight = {1, 0.66f, 0.40f}, kDuskLight = {1, 0.54f, 0.32f}, kMoonLight = {0.60f, 0.76f, 1};
constexpr float kThrough[] = {1, 0.45f, 0.04f};  // of its light, clear, cloudy and in rain
constexpr float kShown[] = {1, 0.8f, 0};         // of the disc, which the clouds cover besides

struct Constants {
    view::View view;
    float way[3];  // to it, as the camera sees it
    float shown;
    float colour[3];
    float moon;
    float up[3];  // the world's, as the camera sees it
    float clouds;
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float3 way; float shown; float3 colour; float moon; float3 up; float clouds;") R"(
Texture2D<float4> found : register(t1);  // of clouds.cpp, half the size: in alpha what they let through
SamplerState smooth_ : register(s0);

static const float SUN = 0.0105, MOON = 0.019;  // half of their widths, in radians: twice the real ones

float Random(float2 at) {
    uint2 u = uint2(int2(at) + 4096);
    uint n = u.x * 1597334677u ^ u.y * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xFFFF) / 65535;
}
float Smooth(float2 at) {
    float2 cell = floor(at), f = at - cell;
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Random(cell), Random(cell + float2(1, 0)), f.x),
                lerp(Random(cell + float2(0, 1)), Random(cell + 1), f.x), f.y);
}
float Rough(float2 at) {
    return Smooth(at) * 0.5 + Smooth(at * 2.1 + 7) * 0.27 + Smooth(at * 4.3 + 19) * 0.15 + Smooth(at * 8.9 + 31) * 0.08;
}
// one of the moon's seas: how much of it is at a place of the disc
float Sea(float2 at, float2 middle_, float2 half_) {
    return 1 - smoothstep(0.62, 1.12, length((at - middle_) / half_));
}
// a young crater, and the bright rays around it
float Crater(float2 at, float2 middle_, float size) {
    float2 to = at - middle_;
    float away = length(to) / size, turn = atan2(to.y, to.x);
    float rays = pow(saturate(Smooth(float2(turn * 5 + 40, size * 100)) * 1.5 - 0.35), 2);
    return exp(-away * away * 6) * 0.6 + rays * exp(-away * 0.55) * 0.45 * smoothstep(0.6, 1.2, away);
}

// the near side of the moon, x to the right and y up, 1 at its edge
float3 Moon(float2 at) {
    float z = sqrt(saturate(1 - dot(at, at)));
    float3 normal = float3(at, z);
    float2 bent = at + (float2(Rough(at * 4 + 3), Rough(at * 4 + 11)) - 0.5) * 0.16;
    float seas = 0;
    seas = max(seas, Sea(bent, float2(-0.28, 0.52), float2(0.32, 0.29)));          // Imbrium
    seas = max(seas, Sea(bent, float2(0.24, 0.46), float2(0.20, 0.18)));           // Serenitatis
    seas = max(seas, Sea(bent, float2(0.44, 0.14), float2(0.27, 0.20)));           // Tranquillitatis
    seas = max(seas, Sea(bent, float2(0.79, 0.28), float2(0.10, 0.14)));           // Crisium
    seas = max(seas, Sea(bent, float2(0.72, -0.10), float2(0.15, 0.22)));          // Fecunditatis
    seas = max(seas, Sea(bent, float2(0.52, -0.25), float2(0.12, 0.12)) * 0.9);    // Nectaris
    seas = max(seas, Sea(bent, float2(-0.66, 0.20), float2(0.26, 0.55)) * 0.9);    // Procellarum
    seas = max(seas, Sea(bent, float2(-0.60, -0.40), float2(0.13, 0.13)));         // Humorum
    seas = max(seas, Sea(bent, float2(-0.26, -0.36), float2(0.27, 0.17)) * 0.9);   // Nubium
    seas = max(seas, Sea(bent, float2(0.02, 0.83), float2(0.50, 0.06)) * 0.7);     // Frigoris
    float land = 0.86 + (Rough(at * 13) - 0.5) * 0.30 + (Rough(at * 34) - 0.5) * 0.22;
    float bright = lerp(land, 0.50 + (Rough(at * 9 + 5) - 0.5) * 0.16, seas * 0.92);
    bright += Crater(at, float2(-0.14, -0.68), 0.13) + Crater(at, float2(-0.34, 0.16), 0.07) * 0.8 +
              Crater(at, float2(-0.61, 0.13), 0.05) * 0.8;
    // some days short of full: the light comes from the left, a little from behind the camera
    float lit = dot(normal, normalize(float3(-0.52, 0.16, 0.84)));
    lit = pow(smoothstep(-0.03, 0.55, lit), 0.8);
    return bright * (lit * float3(1, 0.97, 0.91) + 0.010 * float3(0.5, 0.7, 1));
}

float4 disc(float4 p : SV_Position) : SV_Target {
    if (depth.Load(int3(p.xy, 0)).r > 0) return 0;
    float3 seen = normalize(float3((p.xy - middle) / scale * float2(wide, high), -1));
    float3 right = normalize(cross(up, way)), over = cross(way, right);
    float ahead = dot(seen, way);
    float angle = acos(clamp(ahead, -1, 1));
    if (ahead < 0) return 0;
    float left = 1;
    [branch] if (clouds > 0) {
        float2 size;
        found.GetDimensions(size.x, size.y);
        float4 cloud = found.SampleLevel(smooth_, p.xy / 2 / size, 0);
        left = cloud.a < 0 ? 1 : saturate(cloud.a);
    }
    float edge = 1.2 * high / abs(scale.y);  // radians of a pixel
    float3 light = 0;
    [branch] if (moon > 0) {
        float2 at = float2(dot(seen, right), dot(seen, over)) / MOON;
        float body = smoothstep(MOON + edge, MOON - edge, angle);
        if (body > 0) light = Moon(at) * body * 1.5 * left * left;
        // a ring of light in the air, wider where thin clouds pass
        float around = 0.24 * exp(-angle / 0.020) + 0.10 * exp(-angle / 0.10) + 0.03 * exp(-angle / 0.4);
        light += colour * around * (0.4 + 0.6 * left);
    } else {
        float body = smoothstep(SUN + edge, SUN - edge * 0.5, angle);
        light = (0.35 + 0.65 * colour) * body * 2.4 * left * left;
        // low over the land the air sends most of its light on, along the horizon farther than up
        float flat_ = angle * (1 + 0.5 * saturate(abs(dot(seen, over)) / max(angle, 1e-3)));
        float around = 0.55 * exp(-angle / 0.020) + 0.24 * exp(-flat_ / 0.085) + 0.10 * exp(-flat_ / 0.33);
        light += colour * around * (0.3 + 0.7 * left);
    }
    light *= shown;
    light += (frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715)))) - 0.5) / 255 * (light.g > 0.002);
    return float4(max(light, 0), 0);
}
)";

}  // namespace

namespace sun_moon {

Body Now() {
    uint32_t conditions = R32(kConditions), glare = R32(kGlare);
    uint32_t hour = conditions ? R32(conditions + kHour) : kMidnight;
    float yaw = glare ? GF(glare + kGlareYaw) : 0, pitch = glare ? GF(glare + kGlarePitch) : 0;
    bool moon = hour == kMidnight;
    pitch = moon ? std::max(pitch, kMoonPitch) : std::clamp(pitch, kSunPitch, 1.2f);
    auto way = [&](float up) {
        return Vec3{std::cos(up) * std::cos(yaw), std::sin(up), -std::cos(up) * std::sin(yaw)};
    };
    return {.way = way(pitch),
            .lights = way(std::max(pitch, kLightPitch)),
            .colour = moon            ? kMoonLight
                      : hour == kDawn ? kDawnLight
                                      : kDuskLight,
            .light = weather::Of(kThrough),
            .moon = moon};
}

bool Wanted() { return effects::g_sun_moon; }

void Send(const Camera& c) {
    Body body = Now();
    float shown = weather::Of(kShown);
    if (shown <= 0) return;
    Constants values{.view = view::Of(c),
                     .way = {Dot(body.way, c.right), Dot(body.way, c.up), Dot(body.way, c.back)},
                     .shown = shown,
                     .colour = {body.colour[0], body.colour[1], body.colour[2]},
                     .moon = float(body.moon),
                     .up = {c.right[1], c.up[1], c.back[1]},
                     .clouds = float(clouds::Wanted())};
    d3d::Post(scene::kSunMoon, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    if (!read) return;
    Constants c;
    std::memcpy(&c, values, sizeof(c));
    gpu::Picture* found = c.clouds > 0 ? clouds::Found() : nullptr;
    if (!found || found->w != (picture->w + 1) / 2) c.clouds = 0;
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "disc",
                       .in = {read, c.clouds > 0 ? found : nullptr},
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Add};
    if (view::Fit(c.view, *picture, pass.rect)) context.RunPass(pass, *picture);
}

}  // namespace sun_moon
