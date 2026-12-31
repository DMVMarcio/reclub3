#pragma once
#include <cstdint>

// How a tree's sprays of leaves look, in the game's own pixel shader: twigs with leaves that are drawn, not a picture,
// so that they are sharp from up close. tree_shape.cpp gives each spray's corners coordinates no texture has.
constexpr float kSprayUv = 1000;     // the middle of the first cell; they are 4 apart
constexpr uint32_t kSprayCells = 64;  // to a kind of leaf, plants::Leaf
constexpr float kSprayMean = 0.82f;  // brightness of its leaves

inline const char* const kLeafHlsl = R"(
float Hashed(float n) { return frac(sin(n * 12.9898) * 43758.5453); }

// brightness and cover at a spray's coordinates
float4 Spray(float2 at) {
    float cell = floor((at.y - 998) / 4), kind = floor(cell / 64), seed = cell - 64 * kind + 1;
    float2 p = at - 1000 - float2(0, 4 * cell);
    float pixel = max(length(float2(ddx(p.x), ddy(p.x))), length(float2(ddx(p.y), ddy(p.y))));
    pixel = clamp(pixel, 1e-4, 0.5);
    float bend = (Hashed(seed) - 0.5) * 0.35;
    float middle = bend * (1 - p.y * p.y);
    float2 twig = float2(p.x - middle, p.y);
    float cover = saturate((0.03 * (1 - p.y) - abs(twig.x)) / pixel + 0.5) * step(p.y, 0.6);
    float light = 0.45;
    if (kind > 1.5) {  // needles all along the twig and its shoots
        float wide = 0.62 * sqrt(saturate((1 - p.y) * 0.62)) * saturate((p.y + 1.05) * 3);
        float shoot = (p.y - 0.75 * abs(twig.x)) * 4.5 + step(0, twig.x) * 0.5 + seed * 0.37;
        float line_ = abs(frac(shoot) - 0.5) * 2, own = Hashed(floor(shoot) + 17 * seed);
        float tooth = abs(frac(shoot * 5 + abs(twig.x) * 9) - 0.5) * 2;
        float edge = min(wide * lerp(0.7, 1.05, own) - abs(twig.x), (0.78 - line_ - 0.3 * tooth) * 0.2) +
                     0.6 * max(pixel - 0.04, 0);
        float needles = saturate(edge / pixel + 0.5);
        light = lerp(light, lerp(1.08, 0.55, line_) * lerp(0.85, 1.1, own), needles);
        cover = max(cover, needles);
        return float4(light.xxx, cover);
    }
    int count = kind > 0.5 ? 15 : 9;
    float slim = kind > 0.5 ? 0.16 : 0.4;
    [loop] for (int i = 0; i < count; i++) {
        float t = float(i) / (count - 1), one = Hashed(seed * 7.31 + i * 3.77), two = Hashed(seed * 3.17 + i * 9.13);
        float y = -0.92 + 1.3 * t, side = i % 2 ? 1 : -1;
        float turn = i == count - 1 ? 0.3 * (one - 0.5) : side * lerp(1.25, 0.6, t) + 0.5 * (one - 0.5);
        float long_ = lerp(0.66, 0.56, t) * lerp(0.8, 1.1, two);
        float2 along = float2(sin(turn), cos(turn)), off = p - float2(bend * (1 - y * y), y);
        float a = dot(off, along) / long_, b = off.x * along.y - off.y * along.x;
        // far away, where leaves are of a pixel or two, a little wider: their soft edges would let all behind show through
        float half_ = slim * long_ * sin(3.14159 * pow(saturate(a), 0.72)) + 0.6 * max(pixel - 0.04, 0);
        float leaf = a > 0 && a < 1 ? saturate((half_ - abs(b)) / pixel + 0.5) : 0;
        if (leaf <= 0) continue;
        // a leaf is folded along its vein, and hides the ones before it
        float own = lerp(0.68, 1.06, one) * (b > 0 ? 1.1 : 0.86) * lerp(0.82, 1.08, a);
        own += 0.16 * saturate(1 - abs(b) / max(0.012, pixel)) * saturate(0.06 / pixel);
        light = lerp(light, own, leaf);
        cover = max(cover, leaf);
    }
    return float4(light.xxx, cover);
}
)";
