#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// The light of the sun and the moon on the city and in its air, with the shadows of its buildings.
namespace sky_light {

bool Wanted();       // on what the picture shows
bool WantedInAir();  // as beams between the buildings
bool Any();

void Send(const scene::Camera& camera);  // game thread

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
// adds what the air sends to `air`, half the size of the picture (light_beams.cpp), in the view last drawn
void AddAir(gpu::RenderContext& context, const gpu::TargetBase& picture, gpu::Picture* depth, gpu::Picture& air);
void Reset();

}  // namespace sky_light
