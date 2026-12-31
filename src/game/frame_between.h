#pragma once
#include "game/motion.h"
#include "game/view.h"

// The picture halfway between two frames: the scene as scene_pass.cpp closes it, moved along its movement, and the
// display over it as it is.
namespace frame_between {

bool Wanted();  // any thread: the next scenes are to be told to it

void GameFrame();  // the game's thread, as a frame of it starts

// render thread
void Drawing(const float* number);  // what GameFrame sent
struct Scene {
    gpu::Picture *depth, *motion;  // of one size; the movement in pixels to the last frame
    gpu::TargetBase& picture;      // the finished scene, before the display
    view::View view;               // of the depth
    const float* jitter;
    const motion::Movement& movement;
    const motion::Body& city;  // how the camera moved
};
void Take(gpu::RenderContext& context, const Scene& scene);
gpu::Picture* Make(gpu::RenderContext& context, gpu::Picture& shown);  // null when there is none
void Settings();                                                       // each present
void Reset(gpu::RenderContext& context);

}  // namespace frame_between
