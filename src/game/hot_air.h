#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// The air behind the exhausts of cars, which shakes what is seen through it.
namespace hot_air {

// game thread
bool Wanted();
void Send(const scene::Camera& camera);  // all but sparks and glares is drawn

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace hot_air
