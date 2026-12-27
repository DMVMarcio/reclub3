#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"
#include "xdk/hle.h"

// Stars on nights that are not covered, and lights in the distance: the city's own lamps beyond those the game draws,
// and towns along the horizon.
namespace night_sky {

bool Wanted();
void Send(X86Context& ctx, const scene::Camera& camera);                                               // game thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);  // render thread

}  // namespace night_sky
