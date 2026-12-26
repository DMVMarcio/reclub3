#pragma once
#include <span>

#include "game/light_sources.h"
#include "gpu/render_hooks.h"

// The beams of light_beams.cpp with their shadows found by rays, off the picture too.
namespace ray_beams {

// out, half the picture's size, gets the light of all of them; false when it could not
bool Draw(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth, const float up[3],
          float thick, std::span<const float> lights, gpu::Picture& out);

}  // namespace ray_beams
