// Ambient occlusion of the city, worked out from the depth of the picture: for each pixel, how much of the sky above
// its surface is hidden by what stands within a metre or two (the horizons of Jimenez et al., "Practical Realtime
// Strategies for Accurate Indirect Occlusion", 2016). The console's city has only the shading painted in its textures.
//
// It goes in before the cars, headlights and glows, so that light falls on it as it is.
#include "game/ambient_occlusion.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "xdk/d3d8.h"

namespace {

struct Constants {
    float wide, high, depth_scale, depth_offset;
    float middle[2], scale[2];  // of the view, in the target's pixels
    float first[2], last[2];    // its corner pixels
    float pixels_per_slope, unused[3];
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = R"(
cbuffer B : register(b1) {
    float wide; float high; float depth_scale; float depth_offset;
    float2 middle; float2 scale;
    float2 first; float2 last;
    float pixels_per_slope; float3 unused;
};
Texture2D<float4> depth : register(t0);  // reversed: 1 close by, 0 where nothing is
Texture2D<float4> occlusion : register(t1);

static const float PI = 3.14159265;
static const float RADIUS = 3;           // metres
static const float FADE = 70, FAR = 160;   // metres ahead, where it begins to go and is gone
static const int SLICES = 2, STEPS = 4;

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}

float Ahead(float2 at) { return depth_offset / (depth_scale - 1 + depth.Load(int3(clamp(at, first, last), 0)).r); }

// from the camera: right, up and back
float3 Place(float2 at) {
    at = clamp(floor(at) + 0.5, first, last);
    float away = Ahead(at);
    return float3((at - middle) / scale * float2(wide, high), -1) * away;
}

// the step along the surface from one pixel to the next: of the two sides, the one that stays on it. The picture's
// edges have one side only
float3 Step(float2 at, float3 here, float2 by) {
    float3 before = here - Place(at - by), after = Place(at + by) - here;
    if (any(at + by > last)) return before;
    if (any(at - by < first)) return after;
    return abs(before.z) < abs(after.z) ? before : after;
}

float4 find(float4 p : SV_Position) : SV_Target {
    float3 at = Place(p.xy);
    if (-at.z > FAR) return 1;
    float3 normal = normalize(cross(Step(p.xy, at, float2(0, 1)), Step(p.xy, at, float2(1, 0))));
    float3 eye = normalize(-at);

    // the same sixteen turns in each 4 x 4 pixels, which `apply` averages
    uint2 cell = uint2(p.xy);
    float turn = float((((cell.x + cell.y) & 3) << 2) + (cell.x & 3)) / 16;
    float begin = float((cell.y - cell.x) & 3) / 4 + 0.125;
    float reach = min(RADIUS * pixels_per_slope / -at.z, 0.12 * (last.y - first.y));
    if (reach < 1.5) return 1;

    float open = 0;
    for (int i = 0; i < SLICES; i++) {
        float angle = (i + turn) * PI / SLICES;
        float2 toward = float2(cos(angle), sin(angle));
        float3 direction = float3(toward, 0);
        float3 axis = normalize(cross(direction, eye));
        float3 flat = normal - axis * dot(normal, axis);
        float size = max(length(flat), 1e-4);
        float3 along = direction - eye * dot(direction, eye);
        float cosine = saturate(dot(flat, eye) / size);
        float lean = (dot(along, flat) < 0 ? -1 : 1) * acos(cosine);
        float2 lowest = float2(cos(lean + PI / 2), cos(lean - PI / 2));
        float2 horizon = lowest;
        for (int j = 0; j < STEPS; j++) {
            float s = (j + begin) / STEPS;
            float2 offset = toward * float2(1, -1) * max(s * s * reach, 1 + j);
            for (int side = 0; side < 2; side++) {
                float3 to = Place(p.xy + (side ? -offset : offset)) - at;
                float far = length(to);
                float weight = saturate(2 - 2 * far / RADIUS);
                horizon[side] = max(horizon[side], lerp(lowest[side], dot(to, eye) / max(far, 1e-4), weight));
            }
        }
        float2 h = lean + clamp(float2(-acos(horizon.y), acos(horizon.x)) - lean, -PI / 2, PI / 2);
        float2 arc = (cosine + 2 * h * sin(lean) - cos(2 * h - lean)) / 4;
        open += size * (arc.x + arc.y);
    }
    return saturate(open / SLICES);
}

float4 apply(float4 p : SV_Position) : SV_Target {
    float away = Ahead(p.xy);
    if (away > FAR) return 1;
    float sum = 0, weights = 0;
    for (int y = -2; y < 2; y++) {
        for (int x = -2; x < 2; x++) {
            float2 at = clamp(p.xy + float2(x, y), first, last);
            float weight = saturate(1 - abs(Ahead(at) - away) / (0.04 * away)) + 1e-3;
            sum += occlusion.Load(int3(at, 0)).r * weight;
            weights += weight;
        }
    }
    return lerp(sum / weights, 1, saturate((away - FADE) / (FAR - FADE)));
}
)";

gpu::Picture* g_occlusion = nullptr;

gpu::Picture* EnsurePicture(gpu::RenderContext& context, uint32_t w, uint32_t h) {
    if (g_occlusion && (g_occlusion->w != w || g_occlusion->h != h)) {
        context.ReleasePicture(g_occlusion);
        g_occlusion = nullptr;
    }
    if (!g_occlusion) g_occlusion = context.MakePicture(w, h, DXGI_FORMAT_R8_UNORM);
    return g_occlusion;
}

}  // namespace

namespace ambient_occlusion {

bool Wanted() { return effects::g_ambient_occlusion; }

void Send(const scene::Camera& c) {
    Constants values{.wide = c.wide,
                     .high = c.high,
                     .depth_scale = c.depth_scale,
                     .depth_offset = c.depth_offset,
                     .middle = {c.middle[0], c.middle[1]},
                     .scale = {c.scale[0], c.scale[1]}};
    d3d::Post(scene::kAmbientOcclusion, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    if (!read || !EnsurePicture(context, picture->w, picture->h)) return;

    Constants c;
    std::memcpy(&c, values, sizeof(c));
    float size[2] = {float(picture->w), float(picture->h)};
    float texels[2] = {size[0] / float(picture->gw), size[1] / float(picture->gh)};
    int32_t rect[4];
    for (int i = 0; i < 2; i++) {
        c.middle[i] *= texels[i];
        c.scale[i] *= texels[i];
        float half = std::abs(c.scale[i]);
        rect[i] = int32_t(std::clamp(c.middle[i] - half, 0.0f, size[i]));
        rect[i + 2] = int32_t(std::clamp(c.middle[i] + half, 0.0f, size[i]));
        if (rect[i] >= rect[i + 2]) return;
        c.first[i] = float(rect[i]) + 0.5f;
        c.last[i] = float(rect[i + 2]) - 0.5f;
    }
    c.pixels_per_slope = std::abs(c.scale[1]) / c.high;

    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "find", .in = {read}, .constants = &c, .bytes = sizeof(c)};
    std::copy(rect, rect + 4, pass.rect);
    if (!context.RunPass(pass, *g_occlusion)) return;
    pass.ps = "apply";
    pass.in[1] = g_occlusion;
    pass.blend = gpu::PassBlend::Multiply;
    context.RunPass(pass, *picture);
}

void Reset() { g_occlusion = nullptr; }

}  // namespace ambient_occlusion
