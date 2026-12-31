#pragma once
#include "game/view.h"

// The picture halfway between two frames: the scene as scene_pass.cpp closes it, moved along its movement, and the
// display over it as it is.
namespace frame_between {

bool Wanted();  // any thread: the next scenes are to be told to it

// render thread
struct Scene {
    gpu::Picture *depth, *motion;  // of one size; the movement in pixels to the last frame
    gpu::TargetBase& picture;      // the finished scene, before the display
    view::View view;               // of the depth
    const float* jitter;
    bool cut;  // nothing of the last frame is in this one
};
void Take(gpu::RenderContext& context, const Scene& scene);
gpu::Picture* Make(gpu::RenderContext& context, gpu::Picture& shown);  // null when there is none
void Settings();                                                       // each present
void Reset(gpu::RenderContext& context);

}  // namespace frame_between
