#pragma once
#include <cstdint>
#include <vector>

#include "game/scene.h"
#include "game/view.h"

// Where what each pixel shows was in the last frame, for the ways of enlarging that gather several: the city moves with
// the camera alone, and vehicles by themselves.
namespace motion {

// what moves as one: from places seen by the camera now to its own axes, and to places the camera saw before
struct Body {
    float own[3][4], before[3][4];
    float low[4], high[4];  // its box in its own axes, the fourth unused
};

struct Movement {
    float wide, high;  // the last frame's, as in scene::Camera
    float cut;         // not 0 when the last frame showed something else
    float bodies;      // how many follow, the city first
};

// game thread: the movement since the last call, and its bodies after it
std::vector<float> Of(const scene::Camera& camera);

// render thread: into a picture of pixels to the right and down, from `depth`, whose colour was moved by `jitter`
bool Draw(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
          const Movement& movement, const Body* bodies, gpu::Picture& out);

}  // namespace motion
