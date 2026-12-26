#pragma once
#include "game/motion.h"
#include "game/view.h"

// What moves over the picture blurs along its own way, as film would show it: the city, each vehicle and each wheel.
namespace motion_blur {

// game thread
bool Wanted();
float Seconds();  // the film is open

// render thread: over the finished picture. `motion` is of motion::Draw, in pixels of `depth`, whose view `scene` is;
// `movement` tells how much of it goes into the film
void Draw(gpu::RenderContext& context, gpu::TargetBase& picture, const int32_t place[4], gpu::Picture& depth,
          gpu::Picture& motion, const view::View& scene, const motion::Movement& movement, const motion::Wheel* wheels);
void Reset();

}  // namespace motion_blur
