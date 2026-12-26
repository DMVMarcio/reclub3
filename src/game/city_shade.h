#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// The shadow the whole city throws in the light of the sun or the moon: how high over each place it reaches.
namespace city_shade {

// what a pass needs to read it, as SHADE_HLSL declares it
struct Land {
    float middle[2];  // of the land it covers, x and z
    float along[2];   // to the light, on the ground
    float size;       // metres
    float steep;      // metres the light comes down in one across
    float known;      // 0 when there is no shadow to read, and up to 1 in the first moments of a city
    float unused;
};

// render thread: the picture for light from that way, made when it or the city is another; null until the city is known
gpu::Picture* Find(gpu::RenderContext& context, const scene::Vec3& way, Land& land);
void Reset();

}  // namespace city_shade

// `shade` is a Texture2D<float4> with that picture, `clamped` a linear sampler. Places are the world's
#define SHADE_LAND \
    "float2 land_middle; float2 land_along; float land_size; float land_steep; float land_known; float land_un;"
#define SHADE_HLSL \
    R"(
static const float SHADE_SOFT = 0.011;  // metres its edge is wide for each from what throws it, more than the sun's own

float2 ShadeAt(float3 at) {
    float2 to = at.xz - land_middle;
    return float2(dot(to, land_along), dot(to, float2(-land_along.y, land_along.x))) / land_size + 0.5;
}
// how much of the light comes to a place in the air: one look
float ShadeAir(float3 at) {
    float2 s = shade.SampleLevel(clamped, ShadeAt(at), 0).rg;
    float soft = 0.6 + s.g * SHADE_SOFT;
    return land_known > 0 ? smoothstep(-soft, soft, at.y - s.r) : 1;
}
// and to one on a surface, the edge smooth across the light too; `under` metres of doubt, for what is known better
float Shade(float3 at, float under) {
    if (land_known <= 0) return 1;
    float2 uv = ShadeAt(at);
    uint wide, tall;
    shade.GetDimensions(wide, tall);
    float sum = 0;
    static const float shares[5] = {0.12, 0.23, 0.30, 0.23, 0.12};
    for (int i = 0; i < 5; i++) {
        float2 s = shade.SampleLevel(clamped, uv + float2(0, (i - 2) * 0.8 / tall), 0).rg;
        float soft = 0.15 + s.g * SHADE_SOFT;
        sum += smoothstep(-soft, soft, at.y - s.r + under) * shares[i];
    }
    return sum;
}
)"
