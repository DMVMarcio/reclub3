// The console has smoke behind an exhaust and no heat. Each pipe's end gets a plume that faces the camera, and what is
// behind it is drawn again a little aside, by waves that run away from the pipe.
#include "game/hot_air.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/effects.h"
#include "game/menus.h"
#include "game/race_cars.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr float kFarthest = 28;                   // metres from the camera
constexpr float kJump = 6;                        // metres a car cannot go between two frames
constexpr float kIdle = 0.65f, kHardest = 9;      // of the strength; and metres a second gained in one for all of it
constexpr float kBlown = 11;                      // metres a second at which the wind leaves half of it
constexpr float kFollows = 0.35f;                 // seconds
constexpr float kBehind = 0.85f, kRises = 0.40f;  // metres from the pipe to the plume's end
constexpr size_t kMost = 32;

struct Engine {
    Vec3 place{};
    float speed = 0, works = kIdle;
    bool known = false, seen = false;
};
std::unordered_map<uint32_t, Engine> g_cars;  // by drawing
float g_seconds = 0;

struct Sent {
    float from[3], strong;  // as the camera sees them
    float to[3], own;
};
struct Constants {
    view::View view;
    float size[2], seconds, unused;
    Sent plumes[kMost];
};
constexpr size_t kHead = (sizeof(Constants) - sizeof(Constants::plumes)) / sizeof(float);
constexpr size_t kFloats = sizeof(Sent) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float2 size; float seconds; float unused; float4 plumes[64];") R"(
Texture2D<float4> picture : register(t1);
SamplerState smooth : register(s0);

static const float WIDE = 0.26;    // metres to each side at its end
static const float SHAKES = 0.07;  // metres, at most

struct Out {
    float4 at : SV_Position;
    float2 part : PART;  // across, -1 to 1, and along
    nointerpolation float3 like : LIKE;  // how strong, its own number and how far
};
Out place_plume(uint id : SV_VertexID) {
    Out o = (Out)0;
    uint which = id / 6, n = id % 6;
    float2 corner = float2(n == 1 || n == 2 || n == 4 ? 1 : -1, n == 2 || n == 4 || n == 5 ? 1 : 0);
    float4 a = plumes[which * 2], b = plumes[which * 2 + 1];
    if (a.z > -0.5 || b.z > -0.5) {
        o.at = float4(2, 2, 0, 1);
        return o;
    }
    // seen from behind it is a disc, not a ribbon
    float3 along = b.xyz - a.xyz, eye = normalize(a.xyz);
    float3 across = cross(along, eye);
    across = length(across) > 0.05 ? normalize(across) : float3(1, 0, 0);
    float3 upward = normalize(cross(eye, across)), start = a.xyz - upward * WIDE * 0.6;
    float3 end = b.xyz + upward * WIDE * 0.6;
    o.part = corner;
    o.like = float3(a.w, b.w, -a.z);
    float2 pixel = Pixel(lerp(start, end, corner.y) + across * WIDE * corner.x);
    o.at = float4(pixel / size * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float Hash(float2 at) { return frac(sin(dot(at, float2(12.9898, 78.233))) * 43758.5453); }
float Smooth(float2 at) {
    float2 cell = floor(at), t = at - cell;
    t = t * t * (3 - 2 * t);
    return lerp(lerp(Hash(cell), Hash(cell + float2(1, 0)), t.x),
                lerp(Hash(cell + float2(0, 1)), Hash(cell + 1), t.x), t.y);
}
float4 plume(Out i) : SV_Target {
    float2 p = i.part;
    float away = i.like.z;
    float behind = saturate((Ahead(i.at.xy) - away) * 6);  // what is before it does not shake
    if (behind <= 0) return 0;
    // it widens from the pipe and thins out
    float across = 1 - smoothstep(0.35, 1, abs(p.x) / lerp(0.55, 1, p.y));
    float much = i.like.x * behind * across * smoothstep(0, 0.22, p.y) * smoothstep(1, 0.35, p.y);
    float2 cell = float2(p.x * 2.6 + i.like.y, p.y * 4.5 - seconds * 5.5);
    float2 waves = float2(Smooth(cell) + 0.5 * Smooth(cell * 2.3 + 11), Smooth(cell + 37) + 0.5 * Smooth(cell * 2.3 + 53)) - 0.75;
    float2 aside = waves * much * SHAKES / away * abs(scale.x) / wide;
    float2 there = clamp(i.at.xy + aside, first, last);
    if (Ahead(there) < away) return 0;
    return float4(picture.SampleLevel(smooth, there / size, 0).rgb, 1) * saturate(much * 12);
}
)";

float Works(Engine& e, const Vec3& place, float passed) {
    const Vec3 way = place - e.place;
    const float went = std::sqrt(Dot(way, way));
    e.place = place;
    if (!e.known || went > kJump) {
        e = {.place = place, .known = true};
    } else if (passed > 0) {
        const float before = e.speed;
        e.speed += (went / passed - e.speed) * (1 - std::exp(-passed / 0.12f));
        const float gains = std::max(e.speed - before, 0.0f) / passed;
        const float now = std::min(kIdle + (1 - kIdle) * gains / kHardest, 1.0f);
        e.works += (now - e.works) * (1 - std::exp(-passed / kFollows));
    }
    return e.works / (1 + e.speed / kBlown);
}

}  // namespace

namespace hot_air {

bool Wanted() { return effects::g_exhaust_heat && !menus::InFrontEnd() && !menus::InGarage(); }

void Send(const Camera& camera) {
    const float now = weather::Seconds();
    float passed = now - std::exchange(g_seconds, now);
    if (passed < 0 || passed > 0.5f) passed = 0;
    std::vector<std::pair<float, Sent>> all;
    auto seen = [&](const Vec3& v, float (&out)[3]) {
        const Vec3 to = v - camera.place;
        out[0] = Dot(to, camera.right);
        out[1] = Dot(to, camera.up);
        out[2] = Dot(to, camera.back);
    };
    for (const race_cars::Car& car : race_cars::List()) {
        Engine& e = g_cars[car.drawing];
        const float works = Works(e, car.place, passed);
        e.seen = true;
        const Vec3 to = car.place - camera.place;
        const float far = std::sqrt(Dot(to, to));
        if (far > kFarthest) continue;
        for (const Vec3& pipe : race_cars::Pipes(car)) {
            Sent s{.strong = works * std::min((kFarthest - far) / 8, 1.0f), .own = float(all.size()) * 7.3f};
            seen(pipe, s.from);
            seen(pipe + car.axes[2] * kBehind + Vec3{0, kRises, 0}, s.to);
            all.push_back({far, s});
        }
    }
    std::erase_if(g_cars, [](auto& it) { return !std::exchange(it.second.seen, false); });
    if (all.empty()) return;
    std::ranges::sort(all, {}, [](const auto& it) { return it.first; });
    if (all.size() > kMost) all.resize(kMost);
    Constants c{.view = view::Of(camera), .seconds = std::fmod(now, 600.0f)};
    for (size_t i = 0; i < all.size(); i++) c.plumes[i] = all[i].second;
    d3d::Post(scene::kHotAir, reinterpret_cast<const float*>(&c), uint32_t(kHead + all.size() * kFloats));
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count <= kHead || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    Constants c{};
    std::memcpy(&c, values, std::min(count * sizeof(float), sizeof(c)));
    c.size[0] = float(picture->w);
    c.size[1] = float(picture->h);
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .vs = "place_plume",
                       .ps = "plume",
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Over,
                       .vertices = uint32_t((count - kHead) / kFloats * 6)};
    if (!view::Fit(c.view, *picture, pass.rect)) return;
    pass.in[0] = context.ReadTarget(*depth);
    pass.in[1] = context.CopyTarget(*picture);
    if (pass.in[0] && pass.in[1]) context.RunPass(pass, *picture);
}

}  // namespace hot_air
