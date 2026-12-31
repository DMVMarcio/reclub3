#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "game/scene.h"
#include "game/view.h"

// How the people in the picture move, bone by bone, for motion.h.
namespace people_motion {

// of one: what the camera sees now to what it saw before, by each bone
struct Limbs {
    static constexpr size_t kMost = 22;
    float low[4], high[4];    // a box in the world's axes from the camera's place
    float ground[4];          // the way up as the camera sees it, and how high the road is
    float ends[kMost][2][4];  // of each part, seen by the camera, and with the first how thick it is
    float moves[kMost][3][4];
};
constexpr size_t kFloats = sizeof(Limbs) / sizeof(float);

// game thread: whose bones have been set for the picture, `matrices` of `count` in the world, rows and place
void Posed(uint32_t person, uint32_t matrices, uint32_t count, float ground);
// those since the last call for the view that is `where` in the picture
std::vector<Limbs> Of(const scene::Camera& now, const scene::Camera& before, int where);

// render thread, over what motion.h has drawn; `seen` are the ways of the world's axes as the camera sees them
bool Draw(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
          const float slopes[2], const float seen[3][4], const Limbs* people, size_t count, gpu::Picture& out);

}  // namespace people_motion
