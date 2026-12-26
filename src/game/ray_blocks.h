#pragma once
#include <cstdint>

#include "game/scene.h"
#include "kernel/kernel.h"

// The city around the camera, for rays to find what the picture does not show: buildings behind it throw shadows, and
// stand over a road it looks down at. The game draws only what is in sight, so each block, tree and lamp post near it
// is drawn once more, where nothing shows, for ray_scene.cpp to keep.
namespace ray_blocks {

// the values of scene::kRayBlock, as they lie in memory
struct Order {
    enum What : uint32_t { kLearn, kLearned, kForget } what;
    uint32_t block;
    float place[3];  // that its matrix has, which tells its own drawings
    float middle[3];
};

// game thread, while the city is drawn
void Teach(X86Context& ctx, const scene::Camera& camera);

// render thread: what became of a block, and that all of them are gone
void Answer(uint32_t block, bool known);
void ForgetAll();

}  // namespace ray_blocks
