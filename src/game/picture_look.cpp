// The console adds the light of lamps, headlights and glows to a picture that ends at white: where several meet, the
// paint or the wall under them is gone. scene_pass.cpp has the city drawn in a picture without that end, and here it is
// brought back to the screen.
//
// The console's own glow is drawn before the lamps' stars and halos, so it is made of the city alone. Ours takes the
// finished picture, smaller and smaller, and adds the sizes together: a narrow bright halo and a wide faint one.
#include "game/picture_look.h"

#include <algorithm>
#include <cmath>

#include "common/effects.h"
#include "common/picture_look.h"
#include "game/view.h"

namespace {

constexpr int kLevels = 6;  // of the glow, each half as large as the one before

struct Constants {
    float first[2], last[2];  // the view's corner pixels
    float glow, exposure, contrast, saturation;
    float shadows[3], hdr;
    float lights[3], unused;
};

const char* const kHlsl = R"(
cbuffer B : register(b1) {
    float2 first; float2 last;
    float glow; float exposure; float contrast; float saturation;
    float3 shadows; float hdr;
    float3 lights; float unused;
};
Texture2D<float4> picture : register(t0);
Texture2D<float4> halo : register(t1);
SamplerState smooth : register(s0);

static const float3 LUMA = float3(0.2126, 0.7152, 0.0722);
static const float WIDEST = 0.35;  // the most light a halo adds

float4 vs(uint id : SV_VertexID, out float2 at : TEXCOORD0) : SV_Position {
    at = float2((id << 1) & 2, id & 2);
    return float4(at * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 Linear(float3 c) { return pow(clamp(c, 0, 8), 2.2); }

// The light of the picture that glows, at half its size. What is close to white is a lamp or a sign that the console
// could not draw any brighter, so it counts for more; the city's dim walls give next to nothing.
float3 Bright(float2 at) {
    float2 size;
    picture.GetDimensions(size.x, size.y);
    float3 c = min(Linear(picture.SampleLevel(smooth, clamp(at, first, last) / size, 0).rgb), 12);
    float top = max(c.r, max(c.g, c.b));
    return c * (0.02 + smoothstep(0.25, 1, top) * (1 + 0.5 * min(top, 4)));
}
float4 bright(float4 p : SV_Position, float2 at : TEXCOORD0) : SV_Target {
    float2 middle = lerp(first - 0.5, last + 0.5, at);
    float3 sum = 0;
    float weights = 0;
    // single pixels that are very bright weigh less, or they would flicker as they move
    [unroll] for (int i = 0; i < 4; i++) {
        float3 c = Bright(middle + float2(i & 1, i >> 1) * 2 - 1);
        float weight = 1 / (1 + dot(c, LUMA));
        sum += c * weight;
        weights += weight;
    }
    return float4(sum / weights, 1);
}

float3 Tap(float2 at, float2 step, float x, float y) {
    return picture.SampleLevel(smooth, at + step * float2(x, y), 0).rgb;
}
// thirteen readings, so that nothing jumps from one pixel to the next as it moves
float4 shrink(float4 p : SV_Position, float2 at : TEXCOORD0) : SV_Target {
    float2 size;
    picture.GetDimensions(size.x, size.y);
    float2 s = 1 / size;
    float3 c = Tap(at, s, 0, 0) * 0.125;
    c += (Tap(at, s, -1, -1) + Tap(at, s, 1, -1) + Tap(at, s, -1, 1) + Tap(at, s, 1, 1)) * 0.125;
    c += (Tap(at, s, -2, 0) + Tap(at, s, 2, 0) + Tap(at, s, 0, -2) + Tap(at, s, 0, 2)) * 0.0625;
    c += (Tap(at, s, -2, -2) + Tap(at, s, 2, -2) + Tap(at, s, -2, 2) + Tap(at, s, 2, 2)) * 0.03125;
    return float4(c, 1);
}
// the smaller size over the larger, smoothed
float4 grow(float4 p : SV_Position, float2 at : TEXCOORD0) : SV_Target {
    float2 size;
    picture.GetDimensions(size.x, size.y);
    float2 s = 1 / size;
    float3 c = Tap(at, s, 0, 0) * 4;
    c += (Tap(at, s, -1, 0) + Tap(at, s, 1, 0) + Tap(at, s, 0, -1) + Tap(at, s, 0, 1)) * 2;
    c += Tap(at, s, -1, -1) + Tap(at, s, 1, -1) + Tap(at, s, -1, 1) + Tap(at, s, 1, 1);
    return float4(c / 16 * glow, 1);
}

// half of the screen's light is kept as it is; from there on up to MOST, ever slower, to white
static const float KNEE = 0.5, MOST = 8;
float Curve(float x) {
    if (x <= KNEE) return x;
    float t = (x - KNEE) / (1 - KNEE), white = (MOST - KNEE) / (1 - KNEE);
    return KNEE + (1 - KNEE) * min(t * (1 + t / (white * white)) / (1 + t), 1);
}

float4 finish(float4 p : SV_Position) : SV_Target {
    float4 drawn = picture.Load(int3(p.xy, 0));
    float2 at = (clamp(p.xy, first, last) - first + 0.5) / (last - first + 1);
    float3 c = Linear(hdr > 0 ? drawn.rgb : saturate(drawn.rgb));
    if (glow > 0) {
        // The halo of a lamp is small and faint, that of a white car close by would cover it all: it has a limit, and
        // what is bright itself takes less of it.
        float3 over = halo.SampleLevel(smooth, at, 0).rgb * glow;
        over /= 1 + max(over.r, max(over.g, over.b)) / WIDEST;
        c += over / (1 + 3 * max(c.r, max(c.g, c.b)));
    }
    c *= exposure;

    // contrast turns around the grey of a lit street at night, the same in all three colours, so that hues stay
    float light = max(dot(c, LUMA), 1e-5);
    c *= pow(light / 0.04, contrast - 1);
    light = dot(c, LUMA);
    c *= lerp(shadows, lights, smoothstep(0.02, 0.5, light));
    light = dot(c, LUMA);
    // what has little colour takes more of it than what is full of it already
    float most = max(c.r, max(c.g, c.b)), least = min(c.r, min(c.g, c.b));
    float has = (most - least) / max(most, 1e-5);
    c = max(lerp(light, c, 1 + (saturation - 1) * (1 - 0.5 * has)), 0);

    if (hdr > 0) {
        // the strongest colour goes through the curve and the others with it; far past white all light looks white
        float top = max(max(c.r, max(c.g, c.b)), 1e-5), shown = Curve(top);
        c = lerp(c * (shown / top), shown, smoothstep(1, MOST, top) * 0.3);
    }
    c = pow(saturate(c), 1 / 2.2);
    // dark skies show their steps in 8 bits: noise of one step hides them
    c += (frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715)))) - 0.5) / 255;
    return float4(c, saturate(drawn.a));
}
)";

struct Look {
    float exposure, contrast, saturation;
    float shadows[3], lights[3];  // the tint of the dark and of the bright parts
};
constexpr Look kLooks[picture_look::kStyles] = {
    {1.00f, 1.00f, 1.00f, {1, 1, 1}, {1, 1, 1}},
    {1.15f, 1.20f, 1.25f, {0.97f, 1.00f, 1.05f}, {1.03f, 1.00f, 0.97f}},
    {1.30f, 1.25f, 1.70f, {0.96f, 1.00f, 1.08f}, {1.03f, 1.00f, 0.97f}},
    {1.10f, 1.35f, 1.05f, {0.80f, 1.02f, 1.18f}, {1.12f, 1.00f, 0.82f}},
    {1.25f, 1.30f, 1.60f, {0.92f, 0.88f, 1.40f}, {1.10f, 0.94f, 1.12f}},
};

gpu::Picture* g_glow_level[kLevels] = {};
gpu::Picture* g_shown = nullptr;

float Percent(uint32_t value, uint32_t most) { return float(std::min(value, most)) / 100; }

Constants Values(const int32_t part[4]) {
    using namespace picture_look;
    const Look& look = kLooks[g_style < kStyles ? g_style : uint32_t(kNatural)];
    float much = Percent(g_strength, 200);
    auto weighed = [&](float value) { return 1 + (value - 1) * much; };
    Constants c{.first = {float(part[0]) + 0.5f, float(part[1]) + 0.5f},
                .last = {float(part[2]) - 0.5f, float(part[3]) - 0.5f},
                .exposure = weighed(look.exposure) * Percent(g_exposure, 300),
                .contrast = weighed(look.contrast),
                .saturation = weighed(look.saturation),
                .hdr = g_hdr ? 1.0f : 0.0f};
    for (int i = 0; i < 3; i++) {
        c.shadows[i] = weighed(look.shadows[i]);
        c.lights[i] = weighed(look.lights[i]);
    }
    return c;
}

bool DrawGlow(gpu::RenderContext& context, gpu::Picture& scene, Constants c, const int32_t part[4]) {
    uint32_t w = uint32_t(part[2] - part[0]), h = uint32_t(part[3] - part[1]);
    for (gpu::Picture*& level : g_glow_level) {
        w = std::max(w / 2, 1u);
        h = std::max(h / 2, 1u);
        if (!view::Ensure(context, level, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
    }
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "bright", .in = {&scene}, .constants = &c, .bytes = sizeof(c)};
    if (!context.RunPass(pass, *g_glow_level[0])) return false;
    pass.ps = "shrink";
    for (int i = 1; i < kLevels; i++) {
        pass.in[0] = g_glow_level[i - 1];
        if (!context.RunPass(pass, *g_glow_level[i])) return false;
    }
    pass.ps = "grow";
    pass.blend = gpu::PassBlend::Add;
    c.glow = 0.8f;  // of the next smaller size in each: the wider the halo, the fainter
    for (int i = kLevels - 1; i > 0; i--) {
        pass.in[0] = g_glow_level[i];
        if (!context.RunPass(pass, *g_glow_level[i - 1])) return false;
    }
    return true;
}

}  // namespace

namespace picture_look {

bool Glows() { return g_natural_glow && effects::g_glow; }
bool Wanted() { return g_hdr || Glows() || g_style != kOriginal || g_exposure != 100; }

gpu::Picture* Finish(gpu::RenderContext& context, gpu::Picture& scene, const int32_t part[4]) {
    if (!view::Ensure(context, g_shown, scene.w, scene.h, DXGI_FORMAT_R16G16B16A16_FLOAT)) return nullptr;
    Constants c = Values(part);
    if (Glows() && DrawGlow(context, scene, c, part)) c.glow = 0.30f * Percent(g_glow, 300);
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "finish",
                       .in = {&scene, c.glow > 0 ? g_glow_level[0] : nullptr},
                       .constants = &c,
                       .bytes = sizeof(c)};
    return context.RunPass(pass, *g_shown) ? g_shown : nullptr;
}

void Reset() {
    std::ranges::fill(g_glow_level, nullptr);
    g_shown = nullptr;
}

}  // namespace picture_look
