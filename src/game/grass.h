#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Tufts of grass near the camera on what the console shows as a flat picture of a lawn. The wind and cars move them.
namespace grass {

bool Wanted();
void Send(const scene::Camera& camera);                                                                // game thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);  // render thread
void Reset();

}  // namespace grass
