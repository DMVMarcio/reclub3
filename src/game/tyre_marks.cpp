// A mark is a ribbon of short pieces, one for each stretch a wheel went while it slid. Each is laid on the ground that
// the picture has at its place, before cars are drawn over it and lamps light it, and it goes after a minute or two. The
// console's own (0x21E840), pale and gone within seconds, stay: they are all there is on a wet street.
#include "game/tyre_marks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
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

constexpr size_t kMost = 2400;             // pieces, of all cars: the oldest go first
constexpr float kApart = 0.35f;            // metres of one
constexpr float kLasts = 110, kGoes = 25;  // seconds, and those at the end in which it fades
constexpr float kSeen = 90;                // metres from the camera
constexpr float kJump = 4;                 // metres a wheel cannot go between two frames
// metres a second of its rubber over the ground, where it begins to mark and where it does so in full: sideways, and by
// turning faster or slower than it goes
constexpr float kSlides = 1.8f, kSlidesAll = 6, kSpins = 3.5f, kSpinsAll = 12;
constexpr float kLeast = 0.04f;    // of the strength, for a piece to be worth it
constexpr float kTread = 0.42f;    // of a tyre's width to each side: its shoulders do not touch
constexpr float kWetRoad = 0.45f;  // of weather::Ground, from where water keeps the rubber off

struct Piece {
    Vec3 from, to, side_from, side_to;  // the sides are half the width of the tread
    float strong_from, strong_to, born;
};
struct Wheel {
    Vec3 was{}, last{}, side{};
    float strong = 0;
    bool known = false, marks = false;
};
struct Driven {
    std::array<Wheel, 4> wheels;
    bool seen = false;
};
std::deque<Piece> g_pieces;
std::unordered_map<uint32_t, Driven> g_cars;  // by drawing
float g_seconds = 0;

struct Sent {
    float from[3], strong_from;  // as the camera sees them
    float to[3], strong_to;
    float side[3], turns;  // at `from`; the other's as a share of it is near enough
};
struct Constants {
    view::View view;
    float up[3], unused;
    float size[2], unused1[2];  // of the target, in pixels: the renderer's to set
};
constexpr size_t kHead = sizeof(Constants) / sizeof(float), kFloats = sizeof(Sent) / sizeof(float);
constexpr size_t kAtOnce = 320;  // in one pass
static_assert(sizeof(Constants) + kAtOnce * sizeof(Sent) <= gpu::kPassBytes);

const char* const kHlsl = VIEW_HLSL("float3 up; float unused; float2 size; float2 unused1; float4 pieces[960];") R"(
static const float BAND = 0.14;   // metres above and below it in which there is its ground
static const float DARK = 0.6;   // of the light that the thickest of it takes

struct Out {
    float4 at : SV_Position;
    nointerpolation uint which : WHICH;
};
Out place_piece(uint id : SV_VertexID) {
    Out o = (Out)0;
    o.which = id / 6;
    uint n = id % 6;
    float2 corner = float2(n == 1 || n == 2 || n == 4 ? 1 : -1, n == 2 || n == 4 || n == 5 ? 1 : 0);
    float4 a = pieces[o.which * 3], b = pieces[o.which * 3 + 1], s = pieces[o.which * 3 + 2];
    float3 along = normalize(b.xyz - a.xyz);
    // a little larger, for ground that is not quite as high as the wheel told
    float3 at = lerp(a.xyz - along * 0.06, b.xyz + along * 0.06, corner.y) + s.xyz * corner.x * 1.5;
    if (a.z > -0.4 || b.z > -0.4) {
        o.at = float4(2, 2, 0, 1);
        return o;
    }
    o.at = float4(Pixel(at) / size * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float Hash(float2 at) { return frac(sin(dot(at, float2(12.9898, 78.233))) * 43758.5453); }

float4 piece(Out i) : SV_Target {
    float4 a = pieces[i.which * 3], b = pieces[i.which * 3 + 1], s = pieces[i.which * 3 + 2];
    float3 here = Place(i.at.xy), to = here - a.xyz, along = b.xyz - a.xyz;
    if (abs(dot(to, up)) > BAND) return 1;
    float long_ = dot(along, along), t = dot(to, along) / long_;
    if (t < 0 || t >= 1) return 1;
    float half_ = length(s.xyz), across = dot(to, s.xyz) / (half_ * half_);
    float soft = -here.z * wide / scale.x / half_;  // of a pixel
    float inside = saturate((1 - abs(across)) / max(soft, 0.12) + 0.5) * saturate(1 / max(soft, 1));
    if (inside <= 0) return 1;
    // the edges of the tread press harder, and its grooves leave thin lines
    float lines = 0.72 + 0.28 * smoothstep(0.35, 0.95, abs(across));
    lines *= 1 - 0.30 * saturate(1.2 - 4 * soft) * step(0.72, frac(across * 2.5 + 0.5));
    // the asphalt's stones take more of it than what lies between them
    float grain = lerp(1, 0.72 + 0.5 * Hash(floor(float2(t * sqrt(long_) / 0.014, across * half_ / 0.014)) + i.which % 7), saturate(1.3 - 10 * soft * half_));
    float dark = DARK * saturate(lerp(a.w, b.w, t) * lines * grain) * inside * saturate((90 + here.z) / 20);
    return float4(float3(1, 1.01, 1.03) * (1 - dark), 1);
}
)";

float Between(float from, float to, float x) { return std::clamp((x - from) / (to - from), 0.0f, 1.0f); }

// what the wheel does to the street, 0 to 1
float Strength(const race_cars::Wheel& wheel, const Vec3& speed) {
    const float side = std::abs(Dot(speed, wheel.axes[0]));
    // along points to the rear, and forward it turns at less than 0
    const float slips = std::abs(Dot(speed, wheel.axes[2]) - wheel.spin * wheel.radius);
    return std::max(Between(kSlides, kSlidesAll, side), 0.8f * Between(kSpins, kSpinsAll, slips));
}

void Roll(Wheel& w, const race_cars::Wheel& wheel, const Vec3& up, float passed) {
    const Vec3 at = wheel.place - up * wheel.radius, way = at - w.was;
    w.was = at;
    if (!w.known || Dot(way, way) > kJump * kJump) {
        w = {.was = at, .known = true};
        return;
    }
    const Vec3 speed = way * (1 / passed);
    const bool stands = up[1] > 0.85f && std::abs(speed[1]) < 2 && weather::Ground() < kWetRoad;
    const float strong = stands ? Strength(wheel, speed) : 0;
    const Vec3 gone = at - w.last;
    const float far = std::sqrt(Dot(gone, gone));
    if (strong < kLeast && !w.marks) return;
    if (!w.marks) {
        w.marks = true;
        w.last = at;
        w.strong = 0;
        w.side = {};
        return;
    }
    if (far < kApart) {
        if (strong < kLeast) w.marks = false;
        return;
    }
    // across the way it goes, as wide as the tread is seen from there
    const Vec3 along = gone * (1 / far), across{along[2], 0, -along[0]};
    const float turned = std::abs(Dot(along, wheel.axes[0]));
    const float half = std::lerp(wheel.width * kTread, wheel.radius * 0.35f, turned * turned);
    const Vec3 side = across * half;
    g_pieces.push_back({w.last, at, Dot(w.side, w.side) > 0 ? w.side : side, side, w.strong, strong, g_seconds});
    if (g_pieces.size() > kMost) g_pieces.pop_front();
    w.last = at;
    w.side = side;
    w.strong = strong;
    w.marks = strong >= kLeast;
}

void Step() {
    const float now = weather::Seconds(), passed = now - std::exchange(g_seconds, now);
    if (passed < 0 || passed > 1) {
        g_pieces.clear();
        g_cars.clear();
        return;
    }
    if (!(passed > 0)) return;
    while (!g_pieces.empty() && now - g_pieces.front().born > kLasts) g_pieces.pop_front();
    for (const race_cars::Car& car : race_cars::List()) {
        Driven& d = g_cars[car.drawing];
        d.seen = true;
        const std::vector<race_cars::Wheel> wheels = race_cars::Wheels(car);
        for (size_t i = 0; i < std::min(wheels.size(), d.wheels.size()); i++)
            Roll(d.wheels[i], wheels[i], car.axes[1], passed);
    }
    std::erase_if(g_cars, [](auto& it) { return !std::exchange(it.second.seen, false); });
}

}  // namespace

namespace tyre_marks {

bool Wanted() { return effects::g_tyre_marks && !menus::InFrontEnd() && !menus::InGarage(); }

void Send(const Camera& camera) {
    Step();
    if (g_pieces.empty()) return;
    const Constants head{.view = view::Of(camera), .up = {camera.right[1], camera.up[1], camera.back[1]}};
    std::vector<float> values(kHead);
    std::memcpy(values.data(), &head, sizeof(head));
    auto turned = [&](const Vec3& v, float (&out)[3]) {
        out[0] = Dot(v, camera.right);
        out[1] = Dot(v, camera.up);
        out[2] = Dot(v, camera.back);
    };
    for (const Piece& p : g_pieces) {
        const Vec3 to = p.from - camera.place;
        if (Dot(to, to) > kSeen * kSeen || Dot(to, camera.back) > 1) continue;
        const float left = std::clamp((kLasts - (g_seconds - p.born)) / kGoes, 0.0f, 1.0f);
        Sent s{.strong_from = p.strong_from * left, .strong_to = p.strong_to * left};
        turned(to, s.from);
        turned(p.to - camera.place, s.to);
        turned((p.side_from + p.side_to) * 0.5f, s.side);
        const float* floats = reinterpret_cast<const float*>(&s);
        values.insert(values.end(), floats, floats + kFloats);
    }
    if (values.size() > kHead) d3d::Post(scene::kTyreMarks, values.data(), uint32_t(values.size()));
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count <= kHead || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    Constants head;
    std::memcpy(&head, values, sizeof(head));
    head.size[0] = float(picture->w);
    head.size[1] = float(picture->h);
    gpu::PassInfo pass{.hlsl = kHlsl, .vs = "place_piece", .ps = "piece", .blend = gpu::PassBlend::Multiply};
    pass.in[0] = context.ReadTarget(*depth);
    if (!pass.in[0] || !view::Fit(head.view, *picture, pass.rect)) return;
    std::vector<uint8_t> bytes(gpu::kPassBytes);
    std::memcpy(bytes.data(), &head, sizeof(head));
    pass.constants = bytes.data();
    const size_t all = (count - kHead) / kFloats;
    for (size_t i = 0; i < all; i += kAtOnce) {
        const size_t some = std::min(all - i, kAtOnce);
        std::memcpy(bytes.data() + sizeof(head), values + kHead + i * kFloats, some * sizeof(Sent));
        pass.bytes = sizeof(head) + some * sizeof(Sent);
        pass.vertices = uint32_t(some * 6);
        context.RunPass(pass, *picture);
    }
}

}  // namespace tyre_marks
