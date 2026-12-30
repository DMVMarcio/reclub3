#pragma once
#include "gpu/render_hooks.h"

// Bounced light by ray tracing: from all around a surface, also from what the picture does not show.
namespace ray_bounce {

// into `out`, half the target's size; false when it could not. scene: a copy of the target, faces: see BOUNCE_HLSL;
// frame: of steady_light.h
bool Find(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth, gpu::Picture* scene,
          gpu::Picture* faces, float frame, gpu::Picture& out);

}  // namespace ray_bounce
