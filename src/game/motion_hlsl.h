#pragma once
#include "game/motion.h"

// What the passes over each pixel's movement share: their constants, and how a place goes from one camera to the last.
namespace motion {

struct Constants {
    view::View view;
    float jitter[2], slopes[2];
    Body body;
    float city[2][3][4];
};
static_assert(sizeof(Constants) <= gpu::kPassBytes);

}  // namespace motion

#define MOTION_HLSL \
    VIEW_HLSL(R"(
    float2 jitter; float2 slopes;
    float4 own[3]; float4 before[3];
    float4 low; float4 high_;
    float4 city_own[3]; float4 city_before[3];
)") R"(
// Three rows by themselves and never one call within another: given arrays, Microsoft's compiler makes the inner call of
// By(b, By(a, v)) wrong by metres
#define BY(rows, v) By(rows[0], rows[1], rows[2], v)
float3 By(float4 x, float4 y, float4 z, float4 v) { return float3(dot(x, v), dot(y, v), dot(z, v)); }
)"
