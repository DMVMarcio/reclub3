#include "common/ps2/picture.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace ps2 {
namespace {

// The PS2's texture object. Its class has another number in each version of the tools that made the cars, all of them
// in the same stretch.
constexpr uint32_t kSize = 0x88;
constexpr uint16_t kClasses = 0x007A;  // the upper half
constexpr uint32_t kOwn = 0x04;        // whether it has the pixels, or only the name of one that does
constexpr uint16_t kIsOwn = 0xCD00;
constexpr uint32_t kTex0 = 0x10;  // the graphics chip's TEX0 register: format, size, palette's format
constexpr uint32_t kData = 0x48;  // a pointer for each level, twelve bytes apart: its pixels come 0x90 after it
constexpr uint32_t kDataStep = 12, kDataSkip = 0x90;
constexpr uint32_t kName = 0x78;      // pointer
constexpr uint32_t kQuads = 0x80;     // the size in 16 bytes of the last level, which the palette follows
constexpr uint32_t kShuffled = 0x84;  // whether they are in the chip's order
constexpr uint32_t kLevels = 0x86, kMostLevels = 4;
// The formats of TEX0
constexpr uint32_t kIndexed8 = 0x13, kIndexed4 = 0x14;

// The Xbox's
constexpr uint32_t kXboxClass = 0x005DCDAC;  // the game writes its own over it
constexpr uint32_t kXboxSize = 0x80, kXboxName = 0x70;
// What it draws from: a block of the memory of the tool that made the file, that one's notes about it, Direct3D's
// header, and the pixels.
constexpr uint32_t kBlockHeader = 0x20, kBlockPixels = 0x80;
constexpr uint32_t kTool = 0x0073C2C0, kKeptApart = 0xFFFF0010;  // as in every file
constexpr uint32_t kMostSide = 1024;

uint32_t Colour(const uint8_t* rgba) {
    const uint32_t alpha = std::min(rgba[3] * 255u / 128u, 255u);
    return alpha << 24 | uint32_t(rgba[0]) << 16 | uint32_t(rgba[1]) << 8 | rgba[2];
}

// Where the chip keeps the 8-bit pixel (x, y) of a picture sent to it as a 32-bit one of half the sides.
uint32_t Shuffled8(uint32_t x, uint32_t y, uint32_t width) {
    const uint32_t block = (y & ~15u) * width + (x & ~15u) * 2;
    const uint32_t swap = (((y + 2) >> 2) & 1) * 4, row = (((y & ~3u) >> 1) + (y & 1)) & 7;
    return block + row * width * 2 + ((x + swap) & 7) * 4 + ((y >> 1) & 1) + ((x >> 2) & 2);
}

// The order of the Xbox's textures: the bits of x and y in turns, until one of the sides has no more.
uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    uint32_t out = 0;
    for (uint32_t bit = 1, to = 1; bit < width || bit < height; bit <<= 1) {
        if (bit < width) {
            if (x & bit) out |= to;
            to <<= 1;
        }
        if (bit < height) {
            if (y & bit) out |= to;
            to <<= 1;
        }
    }
    return out;
}

uint32_t Levels(const Image& image, uint32_t at) {
    const uint32_t levels = image.Get<uint8_t>(at + kLevels);
    if (!levels || levels > kMostLevels) throw Broken("a texture of no known kind");
    return levels;
}

uint32_t Pixels(const Image& image, uint32_t at, uint32_t level) {
    return image.Follow(at + kData + level * kDataStep) + kDataSkip;
}

}  // namespace

bool IsTexture(const Image& image, uint32_t at) {
    if (at + kSize > image.Size() || image.Get<uint16_t>(at + 2) != kClasses) return false;
    if (image.Get<uint16_t>(at + kOwn) != kIsOwn) return false;
    if (!image.Points(image.Get(at + kData)) || !image.Points(image.Get(at + kName))) return false;
    const uint32_t format = uint32_t(image.Get<uint64_t>(at + kTex0) >> 20) & 0x3F;
    return format == kIndexed8 || format == kIndexed4;
}

Picture ReadTexture(const Image& image, uint32_t at) {
    const uint64_t tex0 = image.Get<uint64_t>(at + kTex0);
    const uint32_t format = uint32_t(tex0 >> 20) & 0x3F;
    Picture out{1u << (uint32_t(tex0 >> 26) & 15), 1u << (uint32_t(tex0 >> 30) & 15), {}};
    const uint32_t bits = format == kIndexed8 ? 8 : 4, last = Levels(image, at) - 1;
    if ((format != kIndexed8 && format != kIndexed4) || out.width > kMostSide || out.height > kMostSide ||
        (out.width * out.height * bits / 8) >> (last * 2) != image.Get<uint16_t>(at + kQuads) * 16u)
        throw Broken("a texture of no known kind");
    const bool shuffled = image.Get<uint8_t>(at + kShuffled) != 0;
    if (shuffled && (format == kIndexed4 || out.width < 16 || out.height < 16))
        throw Broken("a texture in no known order");

    const uint32_t texels = out.width * out.height;
    const uint8_t* data = image.At(Pixels(image, at, 0), texels * bits / 8);
    const uint8_t* palette = image.At(Pixels(image, at, last) + image.Get<uint16_t>(at + kQuads) * 16u, 4u << bits);
    out.pixels.resize(texels);
    for (uint32_t y = 0; y < out.height; ++y)
        for (uint32_t x = 0; x < out.width; ++x) {
            const uint32_t i = y * out.width + x;
            uint32_t index =
                bits == 4 ? (data[i / 2] >> (i % 2 * 4)) & 15u : data[shuffled ? Shuffled8(x, y, out.width) : i];
            // the second and the third row of eight colours of every 32 change places
            if (bits == 8) index = (index & ~0x18u) | (index & 8u) << 1 | (index & 16u) >> 1;
            out.pixels[i] = Colour(palette + index * 4);
        }
    return out;
}

void ConvertTexture(Image& image, uint32_t at) {
    const Picture picture = ReadTexture(image, at);
    const uint32_t name = image.Follow(at + kName);
    for (uint32_t levels = Levels(image, at), i = 0; i < levels; ++i)
        image.Free(Pixels(image, at, i), image.Get<uint16_t>(at + kQuads) * 16u << (levels - 1 - i) * 2);
    const uint32_t bytes = uint32_t(picture.pixels.size()) * 4;
    const uint32_t block = image.Add(kBlockPixels, 128), data = image.AddPlain(bytes, 128);
    const uint32_t header = block + kBlockHeader;

    std::memset(image.At(at, kXboxSize) + 8, 0, kXboxSize - 8);  // the kind and its users stay
    image.Set(at, kXboxClass);
    image.Set(at + 0x08, uint16_t(picture.width));
    image.Set(at + 0x0A, uint16_t(picture.height));
    image.SetPointer(at + 0x0C, block);
    image.Set(at + 0x68, 0x01000001u);
    image.SetPointer(at + kXboxName, name);

    image.Set(block + 0x04, kTool);
    image.SetPointer(block + 0x08, at + 0x0C);
    image.Set(block + 0x0C, bytes + 0x100);
    image.Set(block + 0x14, kKeptApart);
    // Direct3D's: a texture, used once; where; no lock; two dimensions, 32-bit in its own order, one level, the sides
    image.Set(header, 0x00040001u);
    image.Set(header + 0x04, (image.Base() + data) & 0x0FFFFFFFu);
    image.Set(header + 0x0C, 0x00010629u | uint32_t(std::countr_zero(picture.width)) << 20 |
                                 uint32_t(std::countr_zero(picture.height)) << 24);
    for (uint32_t y = 0; y < picture.height; ++y)
        for (uint32_t x = 0; x < picture.width; ++x)
            image.Set(data + Swizzled(x, y, picture.width, picture.height) * 4, picture.pixels[y * picture.width + x]);
}

}  // namespace ps2
