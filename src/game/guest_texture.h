#pragma once
#include <cstdint>
#include <vector>

// Pictures of our own as textures of the console, for its draws to use in place of the game's.
namespace guest_texture {

struct Texture {
    uint32_t header = 0, data = 0;  // a D3DTexture and its pixels, 0 before there is memory for them
    uint32_t w = 0, h = 0;
    uint32_t capacity = 0;  // bytes reserved in data, reused when resizing smaller or equal
};

// memory for a picture of this size, sides powers of two; one that already has it is left alone. False without memory
bool Fit(Texture& texture, uint32_t w, uint32_t h);
void Write(const Texture& texture, const std::vector<uint32_t>& pixels);  // ARGB, w * h of them, top row first

// where the console keeps a pixel of such a picture, counted in pixels
uint32_t Place(uint32_t x, uint32_t y, uint32_t w, uint32_t h);

}  // namespace guest_texture
