#pragma once
#include "upscale/temporal.h"

// NVIDIA DLSS, from its publisher's library beside the executable. Render thread.
namespace dlss {

bool Available(ID3D12Device* device);
bool Upscale(const temporal::Frame& frame);  // false when it could not
void Reset();                                // the graphics card is done with all that was asked of it

}  // namespace dlss
