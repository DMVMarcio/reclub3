#pragma once
#include <vector>

#include "game/light_sources.h"
#include "gpu/render_hooks.h"

// Smoke, dust and spray with a shape and the light of the lamps around, in place of the console's flat pictures.
namespace puffs {

// game thread
bool Wanted();
void Begin(const scene::Camera& camera, const std::vector<light_sources::Light>& lights);  // the city is drawn
// takes them out of a draw; true when nothing else is in it
bool Take(const gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride);
void Send();  // the game has drawn its particles

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace puffs
