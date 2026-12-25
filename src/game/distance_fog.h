#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// Fog over the city that thickens with the distance and thins with the height (src/game/scene.cpp sends it).
namespace distance_fog {

bool Wanted();
void Send(const scene::Camera& camera);                                                                // game thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);  // render thread

}  // namespace distance_fog
