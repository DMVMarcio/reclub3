#pragma once
#include <cstdint>
#include <vector>

#include "common/ps2/disc_pictures.h"

// The movies of the PS2 version's menus (flash/<name>.pck), which are Flash's made objects in memory, made the Xbox's
// (flash/<name>.xbck).
namespace ps2 {

// Throws Broken. `disc`: those that the Xbox's has already.
std::vector<uint8_t> ConvertMovie(const std::vector<uint8_t>& file, const DiscPictures& disc);

}  // namespace ps2
