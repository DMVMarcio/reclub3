#pragma once
#include <cstdint>
#include <vector>

#include "common/ps2/image.h"

// Pictures of the PS2 version: indices in the order in which its graphics chip keeps them, and a palette whose alpha
// goes to 128.
namespace ps2 {

struct Picture {
    uint32_t width = 0, height = 0;
    std::vector<uint32_t> pixels;  // ARGB
};

// Whether a texture object with its own picture is at `at`.
bool IsTexture(const Image& image, uint32_t at);

// The one that a texture object at `at` holds.
Picture ReadTexture(const Image& image, uint32_t at);

// Makes the texture object at `at` the Xbox's, with its picture as 32-bit pixels.
void ConvertTexture(Image& image, uint32_t at);

}  // namespace ps2
