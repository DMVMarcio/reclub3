#include "common/ps2/blocks.h"

#include <algorithm>
#include <bit>
#include <cstring>

// a copy of its own, as the SDK's pack_memory.cpp has
#define STB_DXT_IMPLEMENTATION
#define STB_DXT_STATIC
#include <stb_dxt.h>

namespace ps2 {
namespace {

constexpr uint32_t kDxt1 = 0x0C, kDxt5 = 0x0F;   // the Xbox's numbers of the formats
constexpr uint32_t kFlatOneLevel = 0x00010029u;  // two dimensions, one level

uint32_t Wide(uint32_t c) {  // of 5, 6 and 5 bits
    const uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}
// `a` in `whole - part` parts, `b` in `part`
uint32_t Between(uint32_t a, uint32_t b, uint32_t part, uint32_t whole) {
    return (a * (whole - part) + b * part) / whole;
}

void UnpackColours(const uint8_t* block, bool clear, uint32_t (&out)[16]) {
    uint16_t ends[2];
    uint32_t which, four[4];
    std::memcpy(ends, block, 4);
    std::memcpy(&which, block + 4, 4);
    four[0] = Wide(ends[0]) | 0xFF000000;
    four[1] = Wide(ends[1]) | 0xFF000000;
    const bool thirds = clear || ends[0] > ends[1];
    for (uint32_t i = 0; i < 2; ++i) {
        four[2 + i] = thirds || !i ? 0xFF000000 : 0;
        if (!thirds && i) continue;
        for (uint32_t shift = 0; shift < 24; shift += 8)
            four[2 + i] |= Between(four[0] >> shift & 255, four[1] >> shift & 255, i + 1, thirds ? 3 : 2) << shift;
    }
    for (uint32_t i = 0; i < 16; ++i) out[i] = four[which >> (i * 2) & 3];
}

void UnpackAlpha(const uint8_t* block, uint32_t (&out)[16]) {
    uint32_t steps[8] = {block[0], block[1], 0, 0, 0, 0, 0, 255};
    const uint32_t between = block[0] > block[1] ? 7 : 5;
    for (uint32_t i = 1; i < between; ++i) steps[1 + i] = Between(block[0], block[1], i, between);
    uint64_t which = 0;
    std::memcpy(&which, block + 2, 6);
    for (uint32_t i = 0; i < 16; ++i) out[i] = (out[i] & 0xFFFFFF) | steps[which >> (i * 3) & 7] << 24;
}

}  // namespace

Picture Unpack(const Packed& packed) {
    Picture out{packed.width, packed.height, std::vector<uint32_t>(size_t(packed.width) * packed.height)};
    const uint8_t* from = packed.blocks.data();
    for (uint32_t y = 0; y < packed.height; y += 4)
        for (uint32_t x = 0; x < packed.width; x += 4, from += packed.clear ? 16 : 8) {
            uint32_t pixels[16];
            UnpackColours(packed.clear ? from + 8 : from, packed.clear, pixels);
            if (packed.clear) UnpackAlpha(from, pixels);
            for (uint32_t i = 0; i < 16; ++i) out.pixels[size_t(y + i / 4) * packed.width + x + i % 4] = pixels[i];
        }
    return out;
}

Packed Pack(const Picture& picture) {
    Packed out;
    out.width = std::max(picture.width, 4u);
    out.height = std::max(picture.height, 4u);
    out.clear = std::ranges::any_of(picture.pixels, [](uint32_t pixel) { return pixel >> 24 != 255; });
    out.format = kFlatOneLevel | (out.clear ? kDxt5 : kDxt1) << 8 | uint32_t(std::countr_zero(out.width)) << 20 |
                 uint32_t(std::countr_zero(out.height)) << 24;
    const uint32_t block = out.clear ? 16 : 8;
    out.blocks.resize(size_t(out.width / 4) * (out.height / 4) * block);

    uint8_t* to = out.blocks.data();
    for (uint32_t y = 0; y < out.height; y += 4)
        for (uint32_t x = 0; x < out.width; x += 4, to += block) {
            uint8_t rgba[64];
            for (uint32_t i = 0; i < 16; ++i) {
                const uint32_t px = std::min(x + i % 4, picture.width - 1),
                               py = std::min(y + i / 4, picture.height - 1);
                const uint32_t pixel = picture.pixels[py * picture.width + px];
                const uint8_t four[4] = {uint8_t(pixel >> 16), uint8_t(pixel >> 8), uint8_t(pixel),
                                         uint8_t(pixel >> 24)};
                std::memcpy(rgba + i * 4, four, 4);
            }
            stb_compress_dxt_block(to, rgba, out.clear, STB_DXT_HIGHQUAL);
        }
    return out;
}

}  // namespace ps2
