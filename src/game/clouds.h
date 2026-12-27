#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Clouds with volume over the city, in place of those painted on the console's sky.
namespace clouds {

bool Wanted();
// game thread: how they are now, for passes with CLOUD_SHAPE_HLSL
struct Layer {
    float seconds, cover, base;
};
Layer Now();
// the game's thread, after the city and before its fog
void Send(const scene::Camera& camera);
// renderer thread, for scene::kClouds
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
// how the clouds of this view were found, half the size of its picture: their light, and in alpha how much of what is
// behind them shows, less than 0 where there is no sky; null before any were
gpu::Picture* Found();
gpu::Picture* Map();  // the noise they are made of; null before any were
void Reset();

}  // namespace clouds

// Where the clouds are over the land. The pass declares `map`, a Texture2D<float4> with Map(), `smooth_`, a linear
// sampler, and the constants `seconds` and `cover` of a Layer
#define CLOUD_SHAPE_HLSL \
    R"(
static const float SIZE = 512, EDGE = 2;        // of the map, in texels
static const float THICK = 520;                 // metres of air that holds clouds
static const float TILE = 5200, DETAIL = 1150;  // metres the map covers, and as its fine part
static const float2 WIND = float2(17, 7);       // metres a second

float4 Map(float2 at) { return map.SampleLevel(smooth_, (frac(at) * SIZE + EDGE) / (SIZE + 2 * EDGE), 0); }
// how much of a cloud stands over a place of the land, moved by the wind
float Body(float2 land) {
    float shape = Map(land / TILE).r * 0.62 + Map(land / (TILE * 2.7) + 0.37).r * 0.38;
    // the more sky is covered, the less it takes to be a cloud
    return saturate((shape - lerp(0.72, 0.22, cover)) / 0.24);
}
)"
