#pragma once
#include <cstdint>
#include <vector>

#include "common/ps2/image.h"

// A whole vehicle of the PS2 version: <name>.pck, and _g and _o beside it, to the Xbox's .xbck.
namespace ps2 {

std::vector<uint8_t> ConvertVehicle(const std::vector<uint8_t>& file);  // throws Broken

// A model on its own, with its materials and the meshes of every distance, made `scale` times as large; not the
// textures it has.
void ConvertModel(Image& image, uint32_t at, float scale = 1.0f);

}  // namespace ps2
