#pragma once
#include "upscale/temporal.h"

// AMD FSR 3.1: on Direct3D 12 its publisher's library beside the executable, on Vulkan built from its source. Render
// thread.
namespace fsr3 {

bool Available(const temporal::Device& device);
bool Upscale(const temporal::Frame& frame);  // false when it could not
void Reset();                                // the graphics card is done with all that was asked of it

}  // namespace fsr3
