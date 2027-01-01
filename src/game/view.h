#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// What passes over the scene need to go from a pixel and its depth to a place seen by the camera and back.
namespace view {

// the first constants of such a pass
struct View {
    float wide, high, depth_scale, depth_offset;
    float middle[2], scale[2];  // in the target's pixels, once fitted
    float first[2], last[2];    // its corner pixels
};

View Of(const scene::Camera& camera);
// render thread: what the scene's draws are moved by from now on, in its target's pixels to the right and down. Left out,
// the places read from the depth of a wall seen from the side lie inside of it
void Move(const float pixels[2]);
// to the pixels of a target the game's picture is in; rect: those the view covers. False when that is none
bool Fit(View& view, const gpu::TargetBase& target, int32_t rect[4]);
// `kept` as a picture of that size and format, made again when it is of another; null on failure
gpu::Picture* Ensure(gpu::RenderContext& context, gpu::Picture*& kept, uint32_t w, uint32_t h, DXGI_FORMAT format);

}  // namespace view

// The same in HLSL: `more` declares the pass's own constants, `depth` is always the first picture. Places are metres
// from the camera: right, up and back.
#define VIEW_HLSL(more) \
    R"(
cbuffer B : register(b1) {
    float wide; float high; float depth_scale; float depth_offset;
    float2 middle; float2 scale;
    float2 first; float2 last;
)" more R"(
};
Texture2D<float4> depth : register(t0);  // reversed: 1 close by, 0 where nothing is

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}

// metres ahead of the camera
float Ahead(float2 at) { return depth_offset / (depth_scale - 1 + depth.Load(int3(clamp(at, first, last), 0)).r); }

float3 Place(float2 at) {
    at = clamp(floor(at) + 0.5, first, last);
    return float3((at - middle) / scale * float2(wide, high), -1) * Ahead(at);
}

float2 Pixel(float3 place) { return middle + place.xy / -place.z / float2(wide, high) * scale; }

// the step along the surface from one pixel to the next: of the two sides, the one that stays on it. The picture's
// edges have one side only
float3 Step(float2 at, float3 here, float2 by) {
    float3 before = here - Place(at - by), after = Place(at + by) - here;
    if (any(at + by > last)) return before;
    if (any(at - by < first)) return after;
    return abs(before.z) < abs(after.z) ? before : after;
}

float3 Normal(float2 at, float3 here) {
    return normalize(cross(Step(at, here, float2(0, 1)), Step(at, here, float2(1, 0))));
}

// one of sixteen, 0 to 15/16, each once in any 4 x 4 pixels, and another of four that goes with it
float Turn(float2 at) {
    uint2 cell = uint2(at);
    return float((((cell.x + cell.y) & 3) << 2) + (cell.x & 3)) / 16;
}
float Begin(float2 at) { return float((uint(at.y) - uint(at.x)) & 3) / 4 + 0.125; }

// how much of a reflection was found, 0 to 1, and how many metres away, in a number of 32 bits
float Packed(float share, float metres) { return floor(min(metres, 255) * 16) + share * 0.999; }
float Share(float packed) { return frac(packed) / 0.999; }
float Metres(float packed) { return floor(packed) / 16; }
)"
