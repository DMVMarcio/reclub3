#include "game/steady_light.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "game/bounce_hlsl.h"
#include "game/materials.h"
#include "game/motion.h"
#include "kernel/kernel.h"

using scene::Camera;
using scene::Dot;
using scene::Vec3;
using scene::operator-;

namespace {

constexpr uint32_t kFrameSeconds = 0x4B2D58;  // that this frame lasts, as src/game/frame_rate.cpp has it
constexpr float kSeconds = 0.4f;              // gathered: longer, and light would trail behind what sends it
constexpr float kFewest = 8, kMost = 64;      // frames
constexpr uint32_t kPlayers = 4, kFrames = 64;

struct Shown {
    Camera camera;
    uint32_t when = 0;
};
std::unordered_map<int, Shown> g_views;  // by where they are in the picture
uint32_t g_shown = 0;                    // views so far

struct Constants {
    view::View view;
    steady_light::Past past;
};

const char* const kHlsl =
    VIEW_HLSL("float4 was[3]; float was_wide; float was_high; float frame; float frames;") FACES_HLSL BOUNCE_HLSL R"(
Texture2D<float4> faces : register(t1);
Texture2D<float4> found : register(t2);
Texture2D<float4> light : register(t3);

float4 same(float4 p : SV_Position) : SV_Target { return depth.Load(int3(p.xy, 0)); }

float3 Slope(int2 half_) { return float3((Whole(half_ + 0.5) - middle) / scale, -1); }

// `depth` is the last frame's faces here
float4 gather(float4 p : SV_Position) : SV_Target {
    float3 now = found.Load(int3(p.xy, 0)).rgb;
    float4 mine = faces.Load(int3(p.xy, 0));
    if (frames <= 1 || mine.z >= 60000) return float4(now, 1);
    float4 at = float4(Slope(int2(p.xy)) * float3(wide, high, 1) * mine.z, 1);
    float3 before = float3(dot(was[0], at), dot(was[1], at), dot(was[2], at));
    float3 way = Unpacked(mine.xy);
    way = float3(dot(was[0].xyz, way), dot(was[1].xyz, way), dot(was[2].xyz, way));

    int2 low = int2(first / 2), high_ = int2(last / 2);
    float4 sum = 0;
    float weights = 0;
    if (before.z < -0.1) {
        float2 there = (middle + before.xy / -before.z / float2(was_wide, was_high) * scale - 0.5) / 2;
        int2 corner = int2(floor(there));
        float2 part = there - corner;
        for (int i = 0; i < 4; i++) {
            int2 by = int2(i & 1, i >> 1), tap = corner + by;
            if (any(tap < low) || any(tap > high_)) continue;
            float4 other = depth.Load(int3(tap, 0));
            float3 place = Slope(tap) * float3(was_wide, was_high, 1) * other.z;
            // the same surface, as near as half a picture tells
            if (abs(dot(way, place - before)) > 0.05 + 0.01 * mine.z || dot(Unpacked(other.xy), way) < 0.7) continue;
            float weight = (by.x ? part.x : 1 - part.x) * (by.y ? part.y : 1 - part.y);
            sum += light.Load(int3(tap, 0)) * weight;
            weights += weight;
        }
    }
    float4 kept = weights > 0.05 ? sum / weights : 0;
    if (weights <= 0.05) {
        // the player's car goes with the camera: what the pixel showed is what it shows
        float4 other = depth.Load(int3(p.xy, 0));
        if (abs(other.z - mine.z) < 0.03 * mine.z && dot(Unpacked(other.xy), Unpacked(mine.xy)) > 0.9)
            kept = light.Load(int3(p.xy, 0));
    }
    if (any(isnan(kept)) || any(isinf(kept))) kept = 0;
    float count = min(kept.a + 1, frames);
    return float4(lerp(kept.rgb, now, 1 / count), count);
}
)";

}  // namespace

namespace steady_light {

Past Of(const Camera& now) {
    const int where = int(now.middle[0]) * 4096 + int(now.middle[1]);
    auto it = g_views.find(where);
    const bool known = it != g_views.end() && g_shown - it->second.when < kPlayers;
    const Camera before = known ? it->second.camera : now;
    g_views[where] = {now, g_shown++};

    Past out{.was_wide = before.wide, .was_high = before.high, .frame = float(g_shown % kFrames), .frames = 1};
    const Vec3 axes[] = {now.right, now.up, now.back}, old[] = {before.right, before.up, before.back};
    const Vec3 moved = now.place - before.place;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) out.was[i][j] = Dot(old[i], axes[j]);
        out.was[i][3] = Dot(old[i], moved);
    }
    const float step = kernel::G<float>(kFrameSeconds);
    if (known && step > 0 && !motion::Cut(now, before)) out.frames = std::clamp(kSeconds / step, kFewest, kMost);
    return out;
}

gpu::Picture* Gather(gpu::RenderContext& context, Kept& kept, const view::View& fitted, const Past& past,
                     gpu::Picture& faces, gpu::Picture& found) {
    constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    const bool fits = kept.light && kept.light->w == found.w && kept.light->h == found.h;
    for (gpu::Picture** p : {&kept.light, &kept.faces, &kept.fresh})
        if (!view::Ensure(context, *p, found.w, found.h, kFormat)) return nullptr;
    Constants c{fitted, past};
    if (!fits) c.past.frames = 1;
    // of its view alone: the other player's is in the same pictures
    auto run = [&](const char* ps, gpu::Picture& out, std::initializer_list<gpu::Picture*> in) {
        gpu::PassInfo pass{.hlsl = kHlsl, .ps = ps, .constants = &c, .bytes = sizeof(c)};
        std::copy(in.begin(), in.end(), pass.in);
        for (int i = 0; i < 2; i++) {
            pass.rect[i] = int32_t(fitted.first[i]) / 2;
            pass.rect[i + 2] = int32_t(fitted.last[i]) / 2 + 1;
        }
        return context.RunPass(pass, out);
    };
    if (!run("gather", *kept.fresh, {kept.faces, &faces, &found, kept.light})) return nullptr;
    run("same", *kept.light, {kept.fresh});
    run("same", *kept.faces, {&faces});
    return kept.fresh;
}

}  // namespace steady_light
