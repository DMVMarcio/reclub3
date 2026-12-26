#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// The light that signs, windows and lit surfaces send on to what is around them.
namespace bounced_light {

bool Wanted();
void Send(const scene::Camera& camera);

// on the render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Reset();  // the renderer dropped its pictures

}  // namespace bounced_light
