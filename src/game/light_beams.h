#pragma once
#include <vector>

#include "game/light_sources.h"
#include "gpu/render_hooks.h"

// The light of lamps and headlights on the damp of the air they shine through.
namespace light_beams {

bool Wanted();
void Send(const scene::Camera& camera, const std::vector<light_sources::Light>& lights);

// on the render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Reset();  // the renderer dropped its pictures

}  // namespace light_beams
