#pragma once
#include <cstdint>

#include "game/scene.h"
#include "kernel/kernel.h"

// The city around the camera, for rays and shadows to find what the picture does not show: buildings behind it throw shadows, and
// stand over a road it looks down at. The game draws only what is in sight, so each block, tree and lamp post near it
// is drawn once more, where nothing shows, for ray_scene.cpp and sun_casters.cpp to keep.
namespace ray_blocks {

constexpr float kBlocksNear = 160, kPropsNear = 70;  // metres from the camera, for rays

// the values of scene::kRayBlock, as they lie in memory
struct Order {
    enum What : uint32_t { kLearn, kLearned, kForget } what;
    uint32_t block;
    float place[3];  // that its matrix has, which tells its own drawings
    float middle[3];
    uint32_t prop;  // 1 for one, 0 for a block
};

// game thread, while the city is drawn: props as far as is asked for, and blocks beside the metres around them
void Teach(X86Context& ctx, const scene::Camera& camera, float blocks, float props);

bool Teaching();  // what is drawn now is for the rays alone

// render thread: what became of a block, and that all of them are gone
void Answer(uint32_t block, bool known);
void ForgetAll();

}  // namespace ray_blocks
