// Each pixel gathers what passes over it while the film is open. How far to look is told by the fastest thing near it, so
// that a car's blur goes past its outline; what it finds there counts only when it really comes this far, or when it is
// behind and this pixel's own way leads there. So the player's car, which stays where it is in the picture, stays sharp.
//
// Wheels turn too fast for that: between two frames a spoke may have gone a quarter of the way around. Each is blurred
// first, along arcs around its axle, and never past its rim.
#include "game/motion_blur.h"

#include <algorithm>
#include <cmath>

#include "common/effects.h"

namespace {

constexpr float kSeconds = 1 / 70.0f;  // at 100%
constexpr float kLongest = 0.022f;     // of the picture's height, to each side

const char* const kHlsl = VIEW_HLSL(R"(
    float4 part;      // of the whole picture: left, top, width and height
    float frames; float longest; float tile; float unused;
)") R"(
Texture2D<float2> motion : register(t1);
Texture2D<float2> around : register(t2);
Texture2D<float4> picture : register(t3);
SamplerState smooth : register(s0);

// half the way a pixel goes, in pixels of the scene
float2 Way(float2 at) {
    float2 way = motion.Load(int3(clamp(at, first, last), 0)) * frames * 0.5;
    float far = length(way);
    return far > longest ? way * (longest / far) : way;
}
float2 Longer(float2 a, float2 b) { return dot(a, a) > dot(b, b) ? a : b; }

// the longest way in each square: along its rows, then along what is left, then with the squares around
float2 across(float4 p : SV_Position) : SV_Target {
    float2 most = 0;
    [loop] for (int i = 0; i < int(tile); i++) most = Longer(most, Way(float2(floor(p.x) * tile + i + 0.5, p.y)));
    return most;
}
float2 down(float4 p : SV_Position) : SV_Target {
    float2 most = 0;
    [loop] for (int i = 0; i < int(tile); i++) most = Longer(most, motion.Load(int3(p.x, floor(p.y) * tile + i, 0)));
    return most;
}
float2 near(float4 p : SV_Position) : SV_Target {
    float2 most = 0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) most = Longer(most, motion.Load(int3(int2(p.xy) + int2(x, y), 0)));
    return most;
}

// light, not the numbers of the screen, adds up on film; and what is white here was brighter still
float3 Light(float3 c) {
    c = pow(saturate(c), 2.2);
    return c / (1.06 - max(c.r, max(c.g, c.b)));
}
float3 Shown(float3 c) {
    c *= 1.06 / (1 + max(c.r, max(c.g, c.b)));
    return pow(saturate(c), 1 / 2.2);
}

float Cone(float far, float way) { return saturate(1 - far / max(way, 0.5)); }
float Whole(float far, float way) { return 1 - smoothstep(0.95 * way, 1.05 * way + 0.01, far); }

float4 blur(float4 p : SV_Position) : SV_Target {
    float2 size = last - first + 1, whole;
    picture.GetDimensions(whole.x, whole.y);
    float2 at = first - 0.5 + (p.xy - part.xy) / part.zw * size;
    float noise = frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715))));
    // which square is read moves a little from pixel to pixel, or their edges would show
    float2 shift = (float2(noise, frac(noise * 7.13)) - 0.5) * tile * 0.5;
    float2 most = around.Load(int3(clamp(at + shift, first, last) / tile, 0));
    float4 here = picture.Load(int3(p.xy, 0));
    [branch] if (dot(most, most) < 0.36) return here;

    float2 mine = Way(at);
    float my_way = length(mine), my_far = Ahead(at);
    static const int TAPS = 14;
    float weights = 1 / max(my_way, 0.5) + 0.02;
    float3 sum = Light(here.rgb) * weights;
    float2 other = my_way > 0.5 ? mine : most;
    [loop] for (int i = 0; i < TAPS; i++) {
        float t = lerp(-1, 1, (i + noise) / TAPS);
        float2 by = (i & 1 ? other : most) * t, there = at + by;
        if (any(there < first - 0.5) || any(there > last + 0.5)) continue;
        float away = length(by), its_way = length(Way(there)), its_far = Ahead(there);
        float step = 0.3 + 0.08 * min(my_far, its_far);  // metres within which one is not in front of the other
        float before = saturate(1 - (its_far - my_far) / step), behind = saturate(1 - (my_far - its_far) / step);
        float weight = before * Cone(away, its_way) + behind * Cone(away, my_way) +
                       2 * Whole(away, its_way) * Whole(away, my_way);
        float2 from = (part.xy + (there - first + 0.5) / size * part.zw) / whole;
        sum += Light(picture.SampleLevel(smooth, from, 0).rgb) * weight;
        weights += weight;
    }
    return float4(Shown(sum / weights), here.a);
}
)";

const char* const kWheelHlsl = VIEW_HLSL(R"(
    float4 part;
    float4 own[3];
    float half_; float radius; float turn; float unused;
)") R"(
Texture2D<float4> picture : register(t1);
SamplerState smooth : register(s0);

float3 Mine(float3 seen) { return float3(dot(own[0], float4(seen, 1)), dot(own[1], float4(seen, 1)), dot(own[2], float4(seen, 1))); }

// within the tyre and its rim; the body over them starts where the tyre ends
bool Inside(float3 mine) { return abs(mine.x) < half_ + 0.03 && dot(mine.yz, mine.yz) < radius * radius; }

float4 roll(float4 p : SV_Position) : SV_Target {
    float2 size = last - first + 1, whole;
    picture.GetDimensions(whole.x, whole.y);
    float2 at = first - 0.5 + (p.xy - part.xy) / part.zw * size;
    float3 seen = float3((at - middle) / scale * float2(wide, high), -1) * Ahead(at), mine = Mine(seen);
    if (!Inside(mine)) discard;
    float noise = frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715))));
    static const int TAPS = 16;
    float4 here = picture.Load(int3(p.xy, 0));
    float3 sum = 0;
    float weights = 0;
    [loop] for (int i = 0; i < TAPS; i++) {
        float s, c;
        sincos(((i + noise) / TAPS - 0.5) * turn, s, c);
        float3 there = float3(mine.x, mine.y * c - mine.z * s, mine.y * s + mine.z * c);
        // its axes are rows of the camera's, so the way back is by the same numbers
        float3 from = there - float3(own[0].w, own[1].w, own[2].w);
        float3 place = own[0].xyz * from.x + own[1].xyz * from.y + own[2].xyz * from.z;
        float2 pixel = Pixel(place);
        if (any(pixel < first) || any(pixel > last)) continue;
        float3 found = float3((pixel - middle) / scale * float2(wide, high), -1) * Ahead(pixel);
        if (!Inside(Mine(found))) continue;
        float2 uv = (part.xy + (pixel - first + 0.5) / size * part.zw) / whole;
        sum += pow(picture.SampleLevel(smooth, uv, 0).rgb, 2.2);
        weights++;
    }
    return weights > 0 ? float4(pow(sum / weights, 1 / 2.2), here.a) : here;
}
)";

struct Constants {
    view::View view;
    float part[4];
    float frames, longest, tile, unused;
};

struct WheelConstants {
    view::View view;
    float part[4];
    motion::Wheel wheel;
};

// in the finished picture, whose place for the scene's pixels `part` is
void Roll(gpu::RenderContext& context, gpu::TargetBase& picture, const Constants& blur, gpu::Picture& depth,
          const motion::Wheel* wheels, size_t count) {
    if (!count) return;
    gpu::Picture* sharp = context.CopyTarget(picture);
    if (!sharp) return;
    WheelConstants c{.view = blur.view};
    std::copy_n(blur.part, 4, c.part);
    gpu::PassInfo pass{.hlsl = kWheelHlsl, .ps = "roll", .in = {&depth, sharp}, .constants = &c, .bytes = sizeof(c)};
    const view::View& v = c.view;
    for (size_t i = 0; i < count; i++) {
        c.wheel = wheels[i];
        const float r = c.wheel.radius, low[3] = {-c.wheel.half, -r, -r}, high[3] = {c.wheel.half, r, r};
        if (std::abs(c.wheel.turn) < 0.02f || !motion::Bounds(v, c.wheel.own, low, high, depth, pass.rect)) continue;
        for (int k = 0; k < 4; k++) {
            int axis = k & 1;
            float to = (float(pass.rect[k]) - v.first[axis] + 0.5f) / (v.last[axis] - v.first[axis] + 1);
            pass.rect[k] = int32_t(std::clamp(c.part[axis] + to * c.part[axis + 2] + (k < 2 ? -1.0f : 1.0f),
                                              c.part[axis], c.part[axis] + c.part[axis + 2]));
        }
        if (pass.rect[2] - pass.rect[0] > 3 && pass.rect[3] > pass.rect[1]) context.RunPass(pass, picture);
    }
}

gpu::Picture *g_across = nullptr, *g_down = nullptr, *g_near = nullptr;

}  // namespace

namespace motion_blur {

bool Wanted() { return effects::g_motion_blur; }
float Seconds() { return kSeconds * float(effects::g_motion_blur_percent) / 100; }

void Draw(gpu::RenderContext& context, gpu::TargetBase& picture, const int32_t place[4], gpu::Picture& depth,
          gpu::Picture& motion, const view::View& scene, const motion::Movement& movement,
          const motion::Wheel* wheels) {
    float longest = std::max((scene.last[1] - scene.first[1] + 1) * kLongest, 2.0f), tile = std::ceil(longest);
    uint32_t w = uint32_t(std::ceil(float(depth.w) / tile)), h = uint32_t(std::ceil(float(depth.h) / tile));
    if (!view::Ensure(context, g_across, w, depth.h, DXGI_FORMAT_R16G16_FLOAT) ||
        !view::Ensure(context, g_down, w, h, DXGI_FORMAT_R16G16_FLOAT) ||
        !view::Ensure(context, g_near, w, h, DXGI_FORMAT_R16G16_FLOAT))
        return;
    Constants c{.view = scene,
                .part = {float(place[0]), float(place[1]), float(place[2] - place[0]), float(place[3] - place[1])},
                .frames = movement.frames,
                .longest = longest,
                .tile = tile};
    Roll(context, picture, c, depth, wheels, size_t(movement.wheels));
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "across", .in = {&depth, &motion}, .constants = &c, .bytes = sizeof(c)};
    if (!context.RunPass(pass, *g_across)) return;
    pass.ps = "down";
    pass.in[1] = g_across;
    if (!context.RunPass(pass, *g_down)) return;
    pass.ps = "near";
    pass.in[1] = g_down;
    if (!context.RunPass(pass, *g_near)) return;
    gpu::Picture* sharp = context.CopyTarget(picture);
    if (!sharp) return;
    pass.ps = "blur";
    pass.in[1] = &motion;
    pass.in[2] = g_near;
    pass.in[3] = sharp;
    std::copy_n(place, 4, pass.rect);
    context.RunPass(pass, picture);
}

void Reset() { g_across = g_down = g_near = nullptr; }

}  // namespace motion_blur
