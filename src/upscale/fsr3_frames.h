#pragma once
#include <array>

#include "upscale/temporal.h"

// AMD FSR 3.1's frame generation, built from its source (third_party/fidelityfx). Render thread.
namespace fsr3_frames {

bool Available(const temporal::Device& device);

// each frame, in this order, both into the renderer's list. False when it could not
// `scene` is enlarged or not: its depth and motion are of `from`, the pictures shown of `to`; the rest is unused
bool Prepare(const temporal::Frame& scene);
struct Pictures {
    temporal::Picture scene, shown;  // without the display and with it, alike in size and format
    // written, at equal steps of the time from the last frame to this one: of `count`, where an empty one is left out
    std::array<temporal::Picture, 3> between;
    uint32_t count;
};
bool Make(const temporal::Frame& scene, const Pictures& pictures);
void Reset();  // the graphics card is done with all that was asked of it

}  // namespace fsr3_frames
