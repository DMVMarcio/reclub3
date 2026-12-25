// Ported from ffx_fsr1.h of the FidelityFX SDK, Copyright (C) 2024 Advanced Micro Devices, Inc., MIT licence (see
// THIRD_PARTY.md). EASU enlarges: twelve texels weighed by a kernel turned and stretched along the edge there. RCAS
// sharpens: a cross of five, as much as goes without ringing.
#include "upscale/fsr1.h"

namespace {

struct Constants {
    float from[2], ratio[2];    // the part's corner, and its texels for each pixel of the place
    float place[2], unused[2];  // the place's corner
    int32_t first[2], last[2];  // corner texels of what is read
};

const char* const kHlsl = R"(
cbuffer B : register(b1) { float2 from; float2 ratio; float2 place; float2 unused; int2 first; int2 last; };
Texture2D<float4> picture : register(t0);
SamplerState smooth : register(s0);

static const float SHARPNESS = 0.87;  // 0.2 stops off the most

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 At(int2 p) { return picture.Load(int3(clamp(p, first, last), 0)); }
float Light(float3 c) { return c.b * 0.5 + (c.r * 0.5 + c.g); }

void Tap(inout float3 colour, inout float weights, float2 off, float2 dir, float2 len, float lob, float clip, float3 c) {
    float2 v = float2(dot(off, dir), dot(off, float2(-dir.y, dir.x))) * len;
    float d2 = min(dot(v, v), clip);
    float b = 2.0 / 5.0 * d2 - 1, a = lob * d2 - 1;
    b *= b;
    a *= a;
    b = 25.0 / 16.0 * b - (25.0 / 16.0 - 1);
    colour += c * (b * a);
    weights += b * a;
}

// the slope around c: a above, b left, d right, e below
void Edge(inout float2 dir, inout float len, float weight, float a, float b, float c, float d, float e) {
    float across = d - b, down = e - a;
    dir += float2(across, down) * weight;
    float x = saturate(abs(across) / max(max(abs(d - c), abs(c - b)), 1e-5));
    float y = saturate(abs(down) / max(max(abs(e - c), abs(c - a)), 1e-5));
    len += (x * x + y * y) * weight;
}

float4 easu(float4 p : SV_Position) : SV_Target {
    float2 pp = (p.xy - place) * ratio + from - 0.5;
    int2 fp = int2(floor(pp));
    pp -= fp;
    //    b c
    //  e f g h
    //  i j k l
    //    n o
    float4 f4 = At(fp), g4 = At(fp + int2(1, 0)), j4 = At(fp + int2(0, 1)), k4 = At(fp + int2(1, 1));
    float3 b = At(fp + int2(0, -1)).rgb, c = At(fp + int2(1, -1)).rgb;
    float3 e = At(fp + int2(-1, 0)).rgb, f = f4.rgb, g = g4.rgb, h = At(fp + int2(2, 0)).rgb;
    float3 i = At(fp + int2(-1, 1)).rgb, j = j4.rgb, k = k4.rgb, l = At(fp + int2(2, 1)).rgb;
    float3 n = At(fp + int2(0, 2)).rgb, o = At(fp + int2(1, 2)).rgb;
    float bL = Light(b), cL = Light(c), eL = Light(e), fL = Light(f), gL = Light(g), hL = Light(h);
    float iL = Light(i), jL = Light(j), kL = Light(k), lL = Light(l), nL = Light(n), oL = Light(o);

    float2 dir = 0;
    float len = 0;
    Edge(dir, len, (1 - pp.x) * (1 - pp.y), bL, eL, fL, gL, jL);
    Edge(dir, len, pp.x * (1 - pp.y), cL, fL, gL, hL, kL);
    Edge(dir, len, (1 - pp.x) * pp.y, fL, iL, jL, kL, nL);
    Edge(dir, len, pp.x * pp.y, gL, jL, kL, lL, oL);
    float square = dot(dir, dir);
    dir = square < 1.0 / 32768.0 ? float2(1, 0) : dir / sqrt(square);
    len *= 0.5;
    len *= len;
    float stretch = 1 / max(abs(dir.x), abs(dir.y));
    float2 len2 = float2(1 + (stretch - 1) * len, 1 - 0.5 * len);
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len, clip = 1 / lob;

    float3 colour = 0;
    float weights = 0;
    Tap(colour, weights, float2(0, -1) - pp, dir, len2, lob, clip, b);
    Tap(colour, weights, float2(1, -1) - pp, dir, len2, lob, clip, c);
    Tap(colour, weights, float2(-1, 1) - pp, dir, len2, lob, clip, i);
    Tap(colour, weights, float2(0, 1) - pp, dir, len2, lob, clip, j);
    Tap(colour, weights, float2(0, 0) - pp, dir, len2, lob, clip, f);
    Tap(colour, weights, float2(-1, 0) - pp, dir, len2, lob, clip, e);
    Tap(colour, weights, float2(1, 1) - pp, dir, len2, lob, clip, k);
    Tap(colour, weights, float2(2, 1) - pp, dir, len2, lob, clip, l);
    Tap(colour, weights, float2(2, 0) - pp, dir, len2, lob, clip, h);
    Tap(colour, weights, float2(1, 0) - pp, dir, len2, lob, clip, g);
    Tap(colour, weights, float2(1, 2) - pp, dir, len2, lob, clip, o);
    Tap(colour, weights, float2(0, 2) - pp, dir, len2, lob, clip, n);
    float3 least = min(min(f, g), min(j, k)), most = max(max(f, g), max(j, k));
    // the game keeps how wet the road is, and how much glows, in alpha
    float alpha = lerp(lerp(f4.a, g4.a, pp.x), lerp(j4.a, k4.a, pp.x), pp.y);
    return float4(clamp(colour / weights, least, most), alpha);
}

float4 rcas(float4 p : SV_Position) : SV_Target {
    int2 at = int2(p.xy);
    float3 b = At(at + int2(0, -1)).rgb, d = At(at + int2(-1, 0)).rgb;
    float3 f = At(at + int2(1, 0)).rgb, h = At(at + int2(0, 1)).rgb;
    float4 e = At(at);
    float darkest = min(min(Light(b), Light(d)), min(Light(f), Light(h)));
    float3 least = min(min(b, d), min(f, h)), most = max(max(b, d), max(f, h));
    float3 low = least / max(4 * most, 1e-5) * saturate(Light(e.rgb) / max(darkest, 1e-5));
    float3 high = (1 - most) / min(4 * least - 4, -1e-5);
    float3 lobes = max(-low, high);
    float lobe = max(-(0.25 - 1.0 / 16.0), min(max(lobes.r, max(lobes.g, lobes.b)), 0)) * SHARPNESS;
    // what stands out from all of its sides is grain, as asphalt's: half as much
    float brightest = max(max(Light(b), Light(d)), max(Light(f), Light(h)));
    float range = max(brightest, Light(e.rgb)) - min(darkest, Light(e.rgb));
    float grain = abs((Light(b) + Light(d) + Light(f) + Light(h)) / 4 - Light(e.rgb));
    lobe *= 1 - 0.5 * saturate(grain / max(range, 1e-5));
    return float4(((b + d + f + h) * lobe + e.rgb) / (4 * lobe + 1), e.a);
}
)";

gpu::Picture* g_large = nullptr;  // enlarged, not sharpened yet

}  // namespace

namespace fsr1 {

bool Draw(gpu::RenderContext& context, gpu::Picture& from, const Rect& part, gpu::TargetBase& to, const Rect& place) {
    if (g_large && (g_large->w != to.w || g_large->h != to.h)) {
        context.ReleasePicture(g_large);
        g_large = nullptr;
    }
    if (!g_large) g_large = context.MakePicture(to.w, to.h, DXGI_FORMAT_R8G8B8A8_UNORM);
    if (!g_large) return false;
    Constants c{.from = {float(part.left), float(part.top)},
                .ratio = {float(part.right - part.left) / float(place.right - place.left),
                          float(part.bottom - part.top) / float(place.bottom - place.top)},
                .place = {float(place.left), float(place.top)},
                .first = {part.left, part.top},
                .last = {part.right - 1, part.bottom - 1}};
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "easu",
                       .in = {&from},
                       .constants = &c,
                       .bytes = sizeof(c),
                       .rect = {place.left, place.top, place.right, place.bottom}};
    if (!context.RunPass(pass, *g_large)) return false;
    pass.ps = "rcas";
    pass.in[0] = g_large;
    c.first[0] = place.left;
    c.first[1] = place.top;
    c.last[0] = place.right - 1;
    c.last[1] = place.bottom - 1;
    return context.RunPass(pass, to);
}

void Reset() { g_large = nullptr; }

}  // namespace fsr1
