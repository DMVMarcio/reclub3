#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// The shadow under the cars of the race, in place of the console's faint one.
namespace car_shadow {

bool Wanted();
void Send(const scene::Camera& camera);
void EndFrame();  // the game's own shadows are past

// draws them over the ground, on the render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace car_shadow
