#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Relief, grain and puddles of the city's surfaces, before its cars are drawn.
namespace materials {

// game thread
bool Wanted();
void Send(const scene::Camera& camera);

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
// tells it where the sea and canals are, for their waves: metres ahead in the last number, 0 elsewhere
void AddWater(gpu::RenderContext& context, gpu::Picture& depth, gpu::Picture& water);
// what later passes go by, until the view is done, or null: which way each pixel of the city faces with its relief, as
// the camera sees it (FACES_HLSL), metres ahead, and how much of a puddle it is
gpu::Picture* Faces();
void Forget();
void Reset();

}  // namespace materials

// the first two numbers of that picture to a direction and back
#define FACES_HLSL \
    R"(
float2 Packed(float3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    return n.z >= 0 ? n.xy : (1 - abs(n.yx)) * float2(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
}
float3 Unpacked(float2 p) {
    float3 n = float3(p, 1 - abs(p.x) - abs(p.y));
    float under = saturate(-n.z);
    n.xy += float2(n.x >= 0 ? -under : under, n.y >= 0 ? -under : under);
    return normalize(n);
}
)"
