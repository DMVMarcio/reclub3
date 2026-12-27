// Rounded sprays of leaves fill out the canopy around its original cards. The cards supply the colour of each spray,
// including the light and shadow of its place, while tilted leaves give it depth and catch the light from different angles.
#include "game/foliage.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

#include "common/effects.h"
#include "game/foliage_surface.h"
#include "game/menus.h"
#include "game/ray_scene.h"
#include "game/sun_moon.h"
#include "game/view.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr size_t kLeavesPerAnchor = 9, kBatch = 480, kMost = 2 * kBatch, kCandidates = kMost * 6;
constexpr float kNear = 0.55f, kFar = 28;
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
    float size[2], unused[2];
    Anchor anchors[kBatch];
};
static_assert(sizeof(Anchor) == 32 && sizeof(Constants) <= gpu::kPassBytes);

uint32_t g_target = 0;
ViewLight g_view{};
std::vector<Anchor> g_anchors;

const char* const kHlsl = VIEW_HLSL(
    "float3 light; float far_; float3 eye_up; float strength; "
    "float2 size; float2 unused2; float4 anchors[960];") R"(
Texture2D<float4> scene : register(t1);

struct Leaf {
    float4 pos : SV_Position;
    float2 uv : LEAF_UV;
    float ahead : AHEAD;
    nointerpolation float4 tint : TINT;
};

Leaf leaf(uint id : SV_VertexID) {
    Leaf o = (Leaf)0;
    o.pos = float4(2, 2, 0, 1);
    uint anchor = id / 54 * 2;
    float4 seed = anchors[anchor], plane = anchors[anchor + 1];
    float3 root = seed.xyz;
    float2 pixel = Pixel(root);
    if (any(pixel < first) || any(pixel > last)) return o;
    // A rear card or a leaf behind a solid object must not borrow the colour of what covers it.
    if (abs(Ahead(pixel) + root.z) > 0.08 + 0.004 * -root.z) return o;
    float3 colour = scene.Load(int3(pixel, 0)).rgb;
    uint material = uint(plane.w);
    float breadth = ((material >> 16) & 31) / 31.0;
    float fullness = (material >> 21) * 0.25;
    float3 pigment = float3((material >> 11) & 31, (material >> 5) & 63, material & 31) / float3(31, 63, 31);
    // Filtered edges of an alpha card already contain some of the sky. Use the leaf's hue there.
    float violet = (min(colour.r, colour.b) - colour.g) / max(0.06, min(colour.r, colour.b));
    float background = smoothstep(0.04, 0.26, violet) * lerp(1, 0.82, fullness);
    colour = lerp(colour, pigment * clamp(colour.g / max(pigment.g, 0.05), 0.4, 1.8), background);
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
    float thickness = lerp(0.58, 1, fullness) * lerp(1, 0.58, background);
    float3 centre = root + thickness * (shell * lerp(0.16, 0.37, breadth) + normal * (height * lerp(0.23, 0.59, breadth)));
    float3 stem = normalize(away + (own.y - 0.5) * normal - 0.28 * eye_up);
    float3 blade = normalize(cross(stem, normal) + normal * (2 * own.x - 1));
    float3 face = normalize(cross(stem, blade));
    uint corner = id % 6;
    float2 p = float2(corner == 1 || corner == 2 || corner == 4 ? 1 : -1,
                      corner == 2 || corner == 4 || corner == 5 ? 1 : -1);
    float length_ = lerp(0.095, 0.18, own.y);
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
    o.tint = float4(colour * light_, 1 - smoothstep(far_ - 10, far_, length(root)));
    return o;
}

float4 surface(Leaf i) : SV_Target {
    if (i.ahead > Ahead(i.pos.xy) + 0.025) return 0;
    float2 p = i.uv;
    float edge = 1 - abs(p.y) - p.x * p.x + 0.035 * cos(24 * p.y) * abs(p.x);
    float cover = saturate(edge / max(fwidth(edge), 0.025) + 0.5) * i.tint.a;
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

}  // namespace

namespace foliage {

bool Wanted() { return effects::g_foliage && !menus::InGarage() && !menus::InFrontEnd(); }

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
    if (!g_target || state.rt.data != g_target || g_anchors.size() >= kCandidates || ray_scene::Learning()) return;
    const Camera& camera = g_view.camera;
    for (const Anchor& anchor : foliage_surface::Of(state, geometry)) {
        const Vec3 at = Seen(state, anchor.place, 1);
        if (!(at[2] < -kNear && Dot(at, at) < kFar * kFar) || std::abs(at[0]) >= -at[2] * camera.wide ||
            std::abs(at[1]) >= -at[2] * camera.high)
            continue;
        g_anchors.push_back({at, anchor.variation, Seen(state, anchor.normal, 0), anchor.material});
        if (g_anchors.size() == kCandidates) break;
    }
}

void Draw(gpu::RenderContext& context, const gpu::State& state) {
    g_target = 0;
    if (g_anchors.empty()) return;
    auto nearer = [](const Anchor& a, const Anchor& b) { return a.place[2] > b.place[2]; };
    if (g_anchors.size() > kMost) {
        std::ranges::nth_element(g_anchors, g_anchors.begin() + kMost, nearer);
        g_anchors.resize(kMost);
    }
    std::ranges::sort(g_anchors, [&](const Anchor& a, const Anchor& b) { return nearer(b, a); });
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (!picture || !depth || picture->w != depth->w || picture->h != depth->h) return;

    const Camera& camera = g_view.camera;
    Constants c{.view = view::Of(camera),
                .light = g_view.light,
                .max_distance = kFar,
                .up = {camera.right[1], camera.up[1], camera.back[1]},
                .strength = std::clamp(g_view.strength, 0.0f, 1.0f),
                .size = {float(picture->w), float(picture->h)}};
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
    for (size_t at = 0; at < g_anchors.size(); at += kBatch) {
        const size_t count = std::min(kBatch, g_anchors.size() - at);
        std::copy_n(g_anchors.data() + at, count, c.anchors);
        pass.bytes = offsetof(Constants, anchors) + count * sizeof(Anchor);
        pass.vertices = uint32_t(count * kLeavesPerAnchor * 6);
        if (!context.RunPass(pass, *picture)) break;
    }
}

void EndView() {
    g_target = 0;
    g_anchors.clear();
}

void Reset() {
    EndView();
    foliage_surface::Reset();
}

}  // namespace foliage
