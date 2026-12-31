#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "common/ps2/image.h"

// Pictures of the PS2 version: indices in the order in which its graphics chip keeps them, and a palette whose alpha
// goes to 128.
namespace ps2 {

struct Picture {
    uint32_t width = 0, height = 0;
    std::vector<uint32_t> pixels;  // ARGB
};

// The same, still with its palette.
struct Indexed {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> indices;
    std::vector<uint32_t> palette;  // ARGB

    Picture Coloured() const;
};

// Where the Xbox keeps the pixel (x, y) of a picture that is not packed.
uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t width, uint32_t height);

// Whether a texture object with its own picture is at `at`.
bool IsTexture(const Image& image, uint32_t at);

// The one that a texture object at `at` holds.
Picture ReadTexture(const Image& image, uint32_t at);

// Makes the texture object at `at` the Xbox's, with its picture as 32-bit pixels.
void ConvertTexture(Image& image, uint32_t at);

// A texture of the menus' movies: another object, and where in the file its parts are.
struct MovieTexture {
    Indexed picture;
    uint32_t pixels = 0, pixel_bytes = 0;
    uint32_t palette = 0, palette_bytes = 0;
};
MovieTexture ReadMovieTexture(const Image& image, uint32_t at);

// Where a piece of a page file is: the file's number in the upper 9 bits of the page.
struct Place {
    uint32_t offset = 0, page = 0;
    auto operator<=>(const Place&) const = default;
};

// A texture object whose pixels are in a page file. By its form alone, for most of what it does not use holds garbage:
// the caller knows whether the place exists.
bool IsPagedTexture(const Image& image, uint32_t at);
// Of a level, each half as large as the one before. The palette is with the last.
Place PlaceOf(const Image& image, uint32_t at, uint32_t level = 0);
uint32_t LevelsOf(const Image& image, uint32_t at);
// `first` and `last`: the pieces that are there, of the largest level and of the smallest, their headers included.
Indexed ReadPagedTexture(const Image& image, uint32_t at, std::span<const uint8_t> first,
                         std::span<const uint8_t> last);
// Makes it the Xbox's, of these sides and with its pixels at `place`.
void ConvertPagedTexture(Image& image, uint32_t at, uint32_t width, uint32_t height, Place place);

}  // namespace ps2
