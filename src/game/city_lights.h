#pragma once
#include <cstdint>

#include "game/light_sources.h"
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Headlights and lamps that light walls, cars and the road.
namespace city_lights {

bool Wanted();
void SendCity(const scene::Camera& camera);  // the city is drawn, and no car is
void SendLights(const scene::Camera& camera, const std::vector<light_sources::Light>& lights);  // the cars are too

// on the render thread, for each of the two
void Mark(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Reset();

}  // namespace city_lights
