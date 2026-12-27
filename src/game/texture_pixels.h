#pragma once
#include "gpu/texturedumper.h"

namespace texture_pixels {

// Unpacks the top level of a BC1, BC2 or BC3 image into BGRA pixels.
bool UnpackBgra(gpu::texturedumper::Image& image);

}  // namespace texture_pixels
