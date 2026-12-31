#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// The rubber that tyres leave on the street where they slide, spin or lock.
namespace tyre_marks {

// game thread
bool Wanted();
void Send(const scene::Camera& camera);  // the city is drawn, and no car is

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace tyre_marks
