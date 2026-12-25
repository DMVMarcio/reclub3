#pragma once
#include "gpu/render_hooks.h"

// How open the place each pixel shows is, by rays sent around it: also under and behind what the picture shows.
namespace ray_occlusion {

// 0 to 1 in red, in sixteen ways for each 4 x 4 pixels as ambient_occlusion averages them; null when it could not
gpu::Picture* Find(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth);
void Reset();  // the renderer dropped its pictures

}  // namespace ray_occlusion
