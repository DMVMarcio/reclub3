#pragma once
#include <cstdint>

#include "common/ps2/image.h"

// The materials of a model ("carpaint.shadert"), which the PS2 version keeps as commands for its graphics chip and the
// Xbox one as the values of an effect.
namespace ps2 {

// Puts the Xbox's in the place of those of a group: {class, pointer to pointers, how many (16 bits)}.
void ConvertMaterials(Image& image, uint32_t group);

}  // namespace ps2
