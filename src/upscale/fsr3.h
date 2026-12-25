#pragma once
#include "upscale/temporal.h"

// AMD FSR 3.1, from its publisher's library beside the executable. Render thread.
namespace fsr3 {

bool Available(ID3D12Device* device);
bool Upscale(const temporal::Frame& frame);  // false when it could not
void Reset();                                // the graphics card is done with all that was asked of it

}  // namespace fsr3
