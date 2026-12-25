// Ambient occlusion of the city, worked out from the depth of the picture: for each pixel, how much of the sky above
// its surface is hidden by what stands within a metre or two (the horizons of Jimenez et al., "Practical Realtime
// Strategies for Accurate Indirect Occlusion", 2016). The console's city has only the shading painted in its textures.
//
// It goes in before the cars, headlights and glows, so that light falls on it as it is.
#include "game/ambient_occlusion.h"

#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/ray_occlusion.h"
#include "game/view.h"
#include "xdk/d3d8.h"

namespace {

struct Constants {
    view::View view;
    float pixels_per_slope, unused[3];
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float pixels_per_slope; float3 unused;") R"(
Texture2D<float4> occlusion : register(t1);

static const float PI = 3.14159265;
static const float RADIUS = 3;           // metres
static const float FADE = 70, FAR = 160;   // metres ahead, where it begins to go and is gone
static const int SLICES = 2, STEPS = 4;

float4 find(float4 p : SV_Position) : SV_Target {
    float3 at = Place(p.xy);
    if (-at.z > FAR) return 1;
    float3 normal = Normal(p.xy, at);
    float3 eye = normalize(-at);

    // the same sixteen turns in each 4 x 4 pixels, which `apply` averages
    float turn = Turn(p.xy), begin = Begin(p.xy);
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

}  // namespace

namespace ambient_occlusion {

bool Wanted() { return effects::g_ambient_occlusion || ray_tracing::Occlusion(); }

void Send(const scene::Camera& camera) {
    Constants values{.view = view::Of(camera)};
    d3d::Post(scene::kAmbientOcclusion, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    if (!read || !view::Ensure(context, g_occlusion, picture->w, picture->h, DXGI_FORMAT_R8_UNORM)) return;

    Constants c;
    std::memcpy(&c, values, sizeof(c));
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "find", .in = {read}, .constants = &c, .bytes = sizeof(c)};
    if (!view::Fit(c.view, *picture, pass.rect)) return;
    c.pixels_per_slope = std::abs(c.view.scale[1]) / c.view.high;
    gpu::Picture* found = ray_tracing::Occlusion() ? ray_occlusion::Find(context, *picture, read) : nullptr;
    if (!found && !context.RunPass(pass, *g_occlusion)) return;
    pass.ps = "apply";
    pass.in[1] = found ? found : g_occlusion;
    pass.blend = gpu::PassBlend::Multiply;
    context.RunPass(pass, *picture);
}

void Reset() { g_occlusion = nullptr; }

}  // namespace ambient_occlusion
