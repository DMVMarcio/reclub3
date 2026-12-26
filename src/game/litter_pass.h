#pragma once
#include <vector>

#include "game/light_sources.h"
#include "gpu/render_hooks.h"

// Draws the litter of the streets (litter.h) and the manholes that steam (steam.h), under the light of the lamps around.
namespace litter_pass {

// game thread
bool Wanted();
void Send(const scene::Camera& camera, const std::vector<light_sources::Light>& lights);

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace litter_pass
