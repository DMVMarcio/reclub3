#pragma once
#include <span>

#include "gpu/render_hooks.h"

// The light of lamps and headlights with the shadow of everything in its way, in the picture or not.
namespace ray_shadows {

// adds up the lights (light_sources::Light as the camera sees them) on the surfaces of city_lights. False when it could
// not, with nothing drawn
bool Light(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth, gpu::Picture* surface,
           const float up[3], std::span<const float> lights, gpu::Picture& out);

}  // namespace ray_shadows
