#pragma once
#include "game/motion.h"

// What FSR 3's frame generation is told of depth and movement, where the truth alone would have it draw vehicles twice.
// Render thread, at the end of the scene.
namespace frame_ways {

// a depth for FSR 3's frame generation, whose vehicles stand out from the city: closer than a few centimetres to the road
// it takes the one for the other, and a second bumper trails behind the car. `ways` is Draw's
bool Apart(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
           const motion::Movement& movement, const motion::Body& city, gpu::Picture& ways, gpu::Picture& out);
// for the same: the road around a vehicle goes along with it, as its shadow and the glow of its lamps do, and little by
// little less further off. With the road's own movement the vehicle's outline stands in the road behind it. Over `ways`,
// after Apart; `vehicles` is of four floats and a quarter of their size
bool Settle(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
            const motion::Movement& movement, const motion::Body* bodies, gpu::Picture& vehicles, gpu::Picture& ways);

}  // namespace frame_ways
