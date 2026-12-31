#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"
#include "gpu/vertex.h"

// The shadow that cars, people, trees, lamp posts and other things of the street throw in the light of the sun or the moon, on
// any graphics card. That of buildings is city_shade.cpp's.
namespace sun_casters {

// metres from the camera to where the farthest thing that may throw one stands
constexpr float kNear = 115;

// what a pass needs to read it, as CASTERS_HLSL declares it
struct Map {
    float side[3], half;  // the picture's axes in the world, and half of its size in metres, 0 when there is none
    float over[3], unused0;
    float middle[3], unused1;
};

// game thread
bool Wanted();
void SendBegin(const scene::Camera& camera);  // a view's picture is cleared and nothing is drawn in it

// render thread
void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Draw(const gpu::State& state, const gpu::Assembled& geometry);  // before each draw
// what comes between is a thing of the street to be kept while it is near: of scene::kRayBlock. `answers` when nobody
// else tells ray_blocks what became of it
void Learn(const float* values, uint32_t count, bool answers);
bool Learning();
// all that was drawn by now and all that is kept, from the way the light comes; null when there is nothing
gpu::Picture* Find(gpu::RenderContext& context, const scene::Vec3& way, Map& map);
void Reset();

}  // namespace sun_casters

// `casters` is a Texture2D<float> with that picture, `clamped` a linear sampler. Places are the world's
#define CASTERS_MAP                                                                                            \
    "float3 casters_side; float casters_half; float3 casters_over; float casters_un0; float3 casters_middle; " \
    "float casters_un1;"
#define CASTERS_HLSL \
    R"(
static const float CASTERS_SOFT = 0.02;  // metres a shadow's edge is wide for each from what throws it

// how much of the light that comes from `sun` passes them, at a place a little off its surface
float PastCasters(float3 at, float3 sun, float turn) {
    if (casters_half <= 0) return 1;
    float3 to = at - casters_middle;
    float2 uv = float2(dot(to, casters_side), -dot(to, casters_over)) / casters_half * 0.5 + 0.5;
    float2 rim = abs(uv * 2 - 1);
    float known = 1 - smoothstep(0.86, 0.98, max(rim.x, rim.y));
    if (known <= 0) return 1;
    uint size, tall;
    casters.GetDimensions(size, tall);
    float own = dot(to, sun) + 0.06, metre = 0.5 / casters_half, texel = 1.0 / size;
    // how far off is what is in the way
    float far = 0, many = 0;
    for (int i = 0; i < 8; i++) {
        float angle = (i + turn) * 2.4;
        float2 off = float2(cos(angle), sin(angle)) * sqrt((i + 0.5) / 8) * 0.28 * metre;
        float over = casters.SampleLevel(clamped, uv + off, 0).r - own;
        if (over > 0) far += over, many++;
    }
    if (many == 0) return 1;
    float wide = max(clamp(far / many * CASTERS_SOFT, 0.02, 0.45) * metre, texel);
    float passes = 0;
    for (int k = 0; k < 12; k++) {
        float angle = (k + turn) * 2.4;
        float2 there = (uv + float2(cos(angle), sin(angle)) * sqrt((k + 0.5) / 12) * wide) * size - 0.5;
        float2 cell = floor(there), part = there - cell;
        float4 open = casters.GatherRed(clamped, (cell + 1) / size) <= own;
        passes += lerp(lerp(open.w, open.z, part.x), lerp(open.x, open.y, part.x), part.y);
    }
    return lerp(1, passes / 12, known);
}
)"
