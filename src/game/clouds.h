#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Clouds with volume over the city, in place of those painted on the console's sky.
namespace clouds {

bool Wanted();
// the game's thread, after the city and before its fog
void Send(const scene::Camera& camera);
// renderer thread, for scene::kClouds
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
// how the clouds of this view were found, half the size of its picture: their light, and in alpha how much of what is
// behind them shows, less than 0 where there is no sky; null before any were
gpu::Picture* Found();
void Reset();

}  // namespace clouds
