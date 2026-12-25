#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// Corners and the foot of walls a little darker, where less light of the surroundings gets to.
namespace ambient_occlusion {

bool Wanted();
void Send(const scene::Camera& camera);

// on the render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Reset();  // the renderer dropped its pictures

}  // namespace ambient_occlusion
