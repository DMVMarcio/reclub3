#pragma once
#include <cstdint>

#include "gpu/render_hooks.h"

// The shadow under the cars of the race, which the console's game leaves out.
namespace car_shadow {

constexpr uint32_t kCommand = 1;  // of the render hooks: the shadows of a frame

// draws them over the ground, on the render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace car_shadow
