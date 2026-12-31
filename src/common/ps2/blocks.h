#pragma once
#include <cstdint>
#include <vector>

#include "common/ps2/picture.h"

// Pictures packed in blocks of 4x4 pixels, as most of those on the Xbox's disc are.
namespace ps2 {

struct Packed {
    uint32_t width = 0, height = 0;  // at least 4
    uint32_t format = 0;             // as Direct3D's header of a texture has it, sides included
    bool clear = false;              // DXT5, with alpha; else DXT1
    std::vector<uint8_t> blocks;
};
Packed Pack(const Picture& picture);
Picture Unpack(const Packed& packed);

}  // namespace ps2
