#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Rays of the sun or the moon in the air of the city, where clouds and buildings leave gaps before it.
namespace sun_rays {

// game thread
bool Wanted();
void Send(const scene::Camera& camera);

// render thread: what was sent, for the air of the same view, which light_beams.cpp adds up at half the picture's size
void Keep(const float* values, uint32_t count);
void AddAir(gpu::RenderContext& context, const gpu::TargetBase& picture, gpu::Picture* depth, gpu::Picture& air);

}  // namespace sun_rays
