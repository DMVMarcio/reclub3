#pragma once
#include "game/view.h"

// In a replay the lens is on the car: what is far before or behind it is out of focus.
namespace depth_blur {

struct Focus {
    float ahead;     // metres from the camera
    float strength;  // 0 to 1; 0 leaves the picture alone
};

// game thread
bool Wanted();
Focus Of(const scene::Camera& camera);  // once a view and frame

// render thread: the picture out of focus, `scene` its view and that of `depth`; null when it could not
gpu::Picture* Draw(gpu::RenderContext& context, gpu::Picture& picture, gpu::Picture& depth, const view::View& scene,
                   const Focus& focus);
void Reset();

}  // namespace depth_blur
