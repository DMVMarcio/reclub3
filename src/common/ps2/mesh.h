#pragma once
#include <cstdint>
#include <vector>

#include "common/ps2/image.h"

// The meshes of the PS2 version, which are lists of commands for its vector unit, made the vertex and index buffers of
// the Xbox one.
namespace ps2 {

// Puts one of the Xbox's in the place of the one at `at`, made `scale` times as large.
void ConvertMesh(Image& image, uint32_t at, float scale = 1.0f);

// A file with one mesh: a part of a car (.mesh.pck to .mesh.xbck).
std::vector<uint8_t> ConvertPart(const std::vector<uint8_t>& file);

}  // namespace ps2
