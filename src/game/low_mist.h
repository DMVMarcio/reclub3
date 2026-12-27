#pragma once
#include <vector>

#include "game/light_sources.h"
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Banks of mist that lie on the ground by the water and in the city's low streets, lit by the lamps around them.
namespace low_mist {

bool Wanted();
void Send(const scene::Camera& camera, const std::vector<light_sources::Light>& lights);               // game thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);  // render thread
void Reset();

}  // namespace low_mist
