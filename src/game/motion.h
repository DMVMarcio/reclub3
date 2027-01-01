#pragma once
#include <cstdint>
#include <vector>

#include "game/people_motion.h"
#include "game/scene.h"
#include "game/view.h"

// Where what each pixel shows was in the last frame, for the ways of enlarging that gather several: the city moves with
// the camera alone, and vehicles by themselves.
namespace motion {

// what moves as one: from places seen by the camera now to its own axes, and to places the camera saw before
struct Body {
    float own[3][4], before[3][4];
    float low[4], high[4];  // its box in its own axes; the last is the radius of a tyre, its axle at the top of the box
};

// a wheel of the race's cars, for motion_blur.h
struct Wheel {
    float own[3][4];  // from places seen by the camera to its axes, the first of them its axle
    float half, radius;
    float turn;  // radians while the film is open
    float unused;
};

struct Movement {
    float wide, high;  // the last frame's, as in scene::Camera
    float cut;         // not 0 when the last frame showed something else
    float bodies;      // how many follow, the city first
    float wheels;      // after them, 0 without that blur
    float frames;      // of this movement while its film is open, 0 without it
    float people;      // after the wheels, as in people_motion.h
    float unused;
};

constexpr size_t kMovementFloats = sizeof(Movement) / 4, kBodyFloats = sizeof(Body) / 4;
inline size_t Floats(const Movement& m) {
    return kMovementFloats + size_t(m.bodies) * kBodyFloats + size_t(m.wheels) * (sizeof(Wheel) / 4) +
           size_t(m.people) * people_motion::kFloats;
}

// whether anybody asks for it: what enlarges with several frames, or the blur of movement
bool Wanted();

// a camera so far from the last frame's, or turned so much, shows something else
bool Cut(const scene::Camera& now, const scene::Camera& before);

// game thread: the movement since the last call, its bodies, wheels and people after it
std::vector<float> Of(const scene::Camera& camera);

// render thread: into a picture of pixels to the right and down, from `depth`, whose colour was moved by `jitter`
bool Draw(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
          const Movement& movement, const Body* bodies, gpu::Picture& out);
// over it, the road where it reflects: that moves as what it shows does. `mirrored` is wet_road.h's
bool Mirror(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
            const Movement& movement, const Body* bodies, gpu::Picture& mirrored, gpu::Picture& out);
// a depth for FSR 3's frame generation, whose vehicles stand out from the city: closer than a few centimetres to the road
// it takes the one for the other, and a second bumper trails behind the car. `ways` is Draw's
bool Apart(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
           const Movement& movement, const Body& city, gpu::Picture& ways, gpu::Picture& out);
// the pixels a box may show in, `own` as in the two above; false when none
bool Bounds(const view::View& view, const float own[3][4], const float low[3], const float high[3],
            const gpu::Picture& out, int32_t rect[4]);

}  // namespace motion
