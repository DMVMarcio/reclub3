// Rounded sprays of leaves fill out the canopy around its original cards. The card's texture gives each its hue and the
// picture around it the light and shadow of its place, while tilted leaves give it depth and catch the light from
// different angles. Farther trees have fewer and larger ones: each spray has its own distance and shrinks away before it.
#include "game/foliage.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

#include "common/effects.h"
#include "game/crowns.h"
#include "game/foliage_surface.h"
#include "game/menus.h"
#include "game/ray_scene.h"
#include "game/sun_moon.h"
#include "game/view.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr size_t kLeavesPerAnchor = 9, kBatch = 480, kMost = 4 * kBatch, kCandidates = 1 << 16;
constexpr float kNear = 0.55f, kFar = 60;  // metres from the camera
constexpr float kWhole = 9;                // metres up to which a crown has all of its sprays
constexpr float kGrowing = 0.25f;          // of its share of them: over which a spray grows to its size
// The foliage program transforms position with c4 to c7. x, y and w of the result give its place in view space.
constexpr size_t kProjectionRows = 96 + 4;

using foliage_surface::Anchor;

struct ViewLight {
    Camera camera;
    Vec3 light;
    float strength;
};
constexpr uint32_t kViewFloats = sizeof(ViewLight) / sizeof(float);

struct Constants {
    view::View view;
    Vec3 light;
    float max_distance;
    Vec3 up;
    float strength;
    float size[2], shown, growing;
    Anchor anchors[kBatch];
};
static_assert(sizeof(Anchor) == 32 && sizeof(Constants) <= gpu::kPassBytes);

uint32_t g_target = 0;
ViewLight g_view{};
struct Spray {
    Anchor anchor;
    float order;  // the share of them that must be shown for this one to be, at its distance
};
std::vector<Spray> g_sprays;

const char* const kHlsl = VIEW_HLSL(
    "float3 light; float far_; float3 eye_up; float strength; "
    "float2 size; float shown; float growing; float4 anchors[960];") R"(
Texture2D<float4> scene : register(t1);

static const float WHOLE = 9;  // kWhole

struct Leaf {
    float4 pos : SV_Position;
    float2 uv : LEAF_UV;
    float ahead : AHEAD;
    nointerpolation float4 tint : TINT;
};

float Kept(float distance) {
    float share = min(1, WHOLE / distance);
    return share * sqrt(share);
}

Leaf leaf(uint id : SV_VertexID) {
    Leaf o = (Leaf)0;
    o.pos = float4(2, 2, 0, 1);
    uint anchor = id / 54 * 2;
    float4 seed = anchors[anchor], plane = anchors[anchor + 1];
    float3 root = seed.xyz;
    float away_ = -root.z, distance = length(root);
    // what is left of the sprays at this distance, and this one's place among them
    float share = Kept(distance);
    float grown = saturate((shown - seed.w / share) / growing);
    uint material = uint(plane.w);
    float breadth = ((material >> 16) & 31) / 31.0;
    float fullness = (material >> 21) * 0.25;  // of its neighbours
    float3 pigment = float3((material >> 11) & 31, (material >> 5) & 63, material & 31) / float3(31, 63, 31);
    // The light of its place, off the cards around it. What stands well before or behind the spray is no part of its
    // crown. The mean is one that bright texels weigh little in: the cards' edges have some of the sky in them
    float2 pixel = Pixel(root), step_ = 0.16 * scale / float2(wide, high) / away_;
    static const float2 AROUND[7] = {float2(0, 0), float2(1, 0.2), float2(-0.8, 0.7), float2(-0.3, -1),
                                     float2(0.7, 1.1), float2(-1.3, -0.4), float2(1.1, -1)};
    float3 colour = 0;
    float weights = 0, near_ = 0;
    for (int i = 0; i < 7; i++) {
        float2 there = clamp(pixel + AROUND[i] * step_, first, last);
        float same = smoothstep(1.3, 0.2, abs(Ahead(there) - away_));
        float3 seen = scene.Load(int3(there, 0)).rgb;
        float bright = 0.03 + max(seen.g, 0), weight = same / (bright * bright);
        colour += seen * weight;
        weights += weight;
        near_ += same / 7;
    }
    grown *= smoothstep(0.3, 0.8, near_);
    if (grown <= 0) return o;
    colour /= weights;
    float3 LUMA = float3(0.3, 0.59, 0.11);
    colour = lerp(colour, pigment * dot(colour, LUMA) / max(dot(pigment, LUMA), 0.04), 0.85);
    float3 normal = normalize(plane.xyz);
    float3 side = normalize(cross(normal, abs(dot(normal, eye_up)) < 0.95 ? eye_up : float3(1, 0, 0)));
    float3 other = normalize(cross(normal, side));
    uint slot = id / 6 % 9;
    if (dot(normal, root) > 0) slot = 8 - slot;
    float3 own = frac((seed.w + float(slot) * 0.219) * float3(421.33, 137.91, 673.37));
    float angle = float(slot) * 2.3999632 + seed.w * 6.2831853;
    float height = (slot + 0.5) * (2.0 / 9) - 1;
    float3 away = side * cos(angle) + other * sin(angle);
    float3 shell = away * sqrt(1 - height * height);
    float thickness = lerp(0.58, 1, fullness);
    float3 centre = root + thickness * (shell * lerp(0.16, 0.37, breadth) + normal * (height * lerp(0.23, 0.59, breadth)));
    float3 stem = normalize(away + (own.y - 0.5) * normal - 0.28 * eye_up);
    float3 blade = normalize(cross(stem, normal) + normal * (2 * own.x - 1));
    float3 face = normalize(cross(stem, blade));
    uint corner = id % 6;
    float2 p = float2(corner == 1 || corner == 2 || corner == 4 ? 1 : -1,
                      corner == 2 || corner == 4 || corner == 5 ? 1 : -1);
    // fewer cover as much when they are larger
    float length_ = lerp(0.075, 0.14, own.y) * grown * min(1 / sqrt(share), 2.6);
    float width_ = length_ * lerp(0.25, 0.62, breadth);
    float3 at = centre + stem * p.y * length_ + blade * p.x * width_;
    if (at.z > -0.25) return o;
    float2 clip = Pixel(at) / size * float2(2, -2) + float2(-1, 1);
    o.pos = float4(clip * -at.z, 0, -at.z);
    o.uv = p;
    o.ahead = -at.z;
    float sunlit = abs(dot(face, light));
    float light_ = lerp(0.72, 1.24, own.z) * (0.82 + 0.24 * dot(face, eye_up));
    light_ += sunlit * strength * 0.55;
    o.tint = float4(colour * light_, 1 - smoothstep(far_ * 0.7, far_, distance));
    return o;
}

float4 surface(Leaf i) : SV_Target {
    float hidden = saturate((i.ahead - Ahead(i.pos.xy)) / 0.08);
    if (hidden >= 1) return 0;
    float2 p = i.uv;
    float edge = 1 - abs(p.y) - p.x * p.x + 0.035 * cos(24 * p.y) * abs(p.x);
    float cover = saturate(edge / max(fwidth(edge), 0.025) + 0.5) * i.tint.a * (1 - hidden);
    float vein = exp(-28 * abs(p.x + 0.12 * p.y * p.y));
    float fold = 0.88 + 0.17 * p.x + 0.17 * vein;
    return float4(i.tint.rgb * fold * cover, cover);
}
)";

Vec3 Seen(const gpu::State& s, const Vec3& local, float w) {
    const auto project = [&](size_t r) {
        const auto& row = s.vsc[kProjectionRows + r];
        return row[0] * local[0] + row[1] * local[1] + row[2] * local[2] + row[3] * w;
    };
    return {project(0) * g_view.camera.wide, project(1) * g_view.camera.high, -project(3)};
}

float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }

// how much of the sprays there are at a distance; the same in HLSL
float Share(float distance) { return std::pow(std::min(1.0f, kWhole / distance), 1.5f); }

// whether a ball is anywhere in the picture
bool InView(const Vec3& at, float radius) {
    const Camera& c = g_view.camera;
    const float beside = std::max(-at[2], 0.0f);
    return at[2] - radius < -kNear && std::abs(at[0]) < beside * c.wide + radius * std::hypot(1.0f, c.wide) &&
           std::abs(at[1]) < beside * c.high + radius * std::hypot(1.0f, c.high);
}

}  // namespace

namespace foliage {

bool Wanted() { return effects::g_foliage && !menus::InGarage() && !menus::InFrontEnd(); }
bool Watched() { return Wanted() || crowns::Wanted(); }

void SendBegin(const Camera& camera) {
    const sun_moon::Body sun = sun_moon::Now();
    const ViewLight view{camera,
                         {Dot(sun.lights, camera.right), Dot(sun.lights, camera.up), Dot(sun.lights, camera.back)},
                         sun.moon ? sun.light * 0.35f : sun.light};
    d3d::Post(scene::kFoliageBegin, reinterpret_cast<const float*>(&view), kViewFloats);
}

void Send() { d3d::Post(scene::kFoliage); }

void Begin(const gpu::State& state, const float* values, uint32_t count) {
    EndView();
    if (count != kViewFloats) return;
    std::memcpy(&g_view, values, sizeof(g_view));
    g_target = state.rt.data;
}

void Collect(const gpu::State& state, const gpu::Assembled& geometry) {
    if (!g_target || state.rt.data != g_target || ray_scene::Learning()) return;
    const foliage_surface::Shape* shape = foliage_surface::Of(state, geometry);
    if (!shape) return;
    const Vec3 middle = Seen(state, shape->middle, 1);
    crowns::Add(middle, shape->radius);
    const float nearest = std::max(Length(middle) - shape->radius, kNear);
    if (!Wanted() || nearest > kFar || !InView(middle, shape->radius)) return;
    const float most = Share(nearest);
    for (const Anchor& anchor : shape->anchors) {
        if (anchor.variation > most || g_sprays.size() == kCandidates) break;  // they are in that order
        const Vec3 at = Seen(state, anchor.place, 1);
        const float distance = Length(at);
        if (distance > kFar || !InView(at, 0.8f)) continue;
        const float order = anchor.variation / Share(distance);
        if (order < 1)
            g_sprays.push_back({{at, anchor.variation, Seen(state, anchor.normal, 0), anchor.material}, order});
    }
}

void Draw(gpu::RenderContext& context, const gpu::State& state) {
    g_target = 0;
    if (g_sprays.empty()) return;
    // More than can be drawn: all crowns alike lose those that come last, which are still small then
    float shown = 1 + kGrowing;
    if (g_sprays.size() > kMost) {
        const auto last = g_sprays.begin() + kMost;
        std::ranges::nth_element(g_sprays, last, {}, &Spray::order);
        shown = last->order;
        g_sprays.erase(last, g_sprays.end());
    }
    std::ranges::sort(g_sprays, {}, [](const Spray& s) { return s.anchor.place[2]; });  // the farthest first
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (!picture || !depth || picture->w != depth->w || picture->h != depth->h) return;

    const Camera& camera = g_view.camera;
    Constants c{.view = view::Of(camera),
                .light = g_view.light,
                .max_distance = kFar,
                .up = {camera.right[1], camera.up[1], camera.back[1]},
                .strength = std::clamp(g_view.strength, 0.0f, 1.0f),
                .size = {float(picture->w), float(picture->h)},
                .shown = shown,
                .growing = kGrowing};
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .vs = "leaf",
                       .ps = "surface",
                       .constants = &c,
                       .blend = gpu::PassBlend::Over,
                       .vertex_reads = true};
    if (!view::Fit(c.view, *picture, pass.rect)) return;
    pass.in[0] = context.ReadTarget(*depth);
    pass.in[1] = context.CopyTarget(*picture);
    if (!pass.in[0] || !pass.in[1]) return;
    for (size_t at = 0; at < g_sprays.size(); at += kBatch) {
        const size_t count = std::min(kBatch, g_sprays.size() - at);
        for (size_t i = 0; i < count; i++) c.anchors[i] = g_sprays[at + i].anchor;
        pass.bytes = offsetof(Constants, anchors) + count * sizeof(Anchor);
        pass.vertices = uint32_t(count * kLeavesPerAnchor * 6);
        if (!context.RunPass(pass, *picture)) break;
    }
}

void EndView() {
    g_target = 0;
    g_sprays.clear();
    crowns::Clear();
    foliage_surface::EndView();
}

void Reset() {
    EndView();
    foliage_surface::Reset();
}

}  // namespace foliage
