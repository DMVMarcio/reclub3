#pragma once
#include <array>
#include <cstddef>

#include "game/scene.h"

// Tree crowns as lights should see them. The game makes one of a few flat cards, and light that falls on each card by
// the way it faces cuts the crown into hard wedges: in here it is round. Render thread.
namespace crowns {

constexpr size_t kMost = 32;
// middle, as the camera sees it, and radius in metres; none from the first with a radius of 0
using List = std::array<std::array<float, 4>, kMost>;

bool Wanted();
void Clear();
void Add(const scene::Vec3& middle, float radius);
List Shown();  // those that look largest

}  // namespace crowns

// HLSL: CROWNS goes last among a pass's constants
#define CROWNS "float4 crowns[32];"
#define CROWNS_HLSL \
    R"(
// where a place is in the crown it belongs to, 1 long at its rim, and in w how much it is of one
float4 Crown(float3 at, out float radius) {
    float4 best = float4(0, 0, 0, 2);
    radius = 1;
    for (int i = 0; i < 32 && crowns[i].w > 0; i++) {
        float3 off = (at - crowns[i].xyz) / crowns[i].w;
        float away = length(off);
        if (away < best.w) best = float4(off, away), radius = crowns[i].w;
    }
    best.w = 1 - smoothstep(0.96, 1.04, best.w);
    return best;
}
)"
