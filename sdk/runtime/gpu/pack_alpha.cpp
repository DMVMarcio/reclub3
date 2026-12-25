#include "gpu/pack_alpha.h"

#include <algorithm>
#include <cstring>

#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include <bcdec.h>

namespace gpu::pack_alpha {

using texturedumper::Image;
using texturedumper::Level;

namespace {

uint8_t Twice(uint32_t v) { return uint8_t(std::min(v * 2, 255u)); }

// 4 bits a pixel
void DoubleBc2(uint8_t* block) {
    for (int i = 0; i < 8; i++)
        block[i] = uint8_t(std::min((block[i] & 15) * 2, 15) | std::min((block[i] >> 4) * 2, 15) << 4);
}

// Two ends and steps between them. The first being larger means six steps, else four with 0 and 255 beside them: the
// ends must keep their order when both reach the top
void DoubleBc3(uint8_t* block) {
    const bool six = block[0] > block[1];
    block[0] = Twice(block[0]);
    block[1] = Twice(block[1]);
    if (six && block[0] == block[1]) block[1]--;
}

// BC7 has its alpha in with the colours
void Unpack(Image& image) {
    for (size_t l = 0; l < image.levels.size(); l++) {
        const uint32_t w = std::max(image.width >> l, 1u), h = std::max(image.height >> l, 1u);
        const Level from = std::move(image.levels[l]);
        Level to{std::vector<uint8_t>(size_t(w) * h * 4), w * 4};
        for (uint32_t y = 0; y < h; y += 4)
            for (uint32_t x = 0; x < w; x += 4) {
                uint8_t px[4 * 4 * 4];
                bcdec_bc7(&from.px[size_t(y / 4) * from.pitch + x / 4 * 16], px, 4 * 4);
                const uint32_t across = std::min(4u, w - x), down = std::min(4u, h - y);
                for (uint32_t row = 0; row < down; row++)
                    std::memcpy(&to.px[size_t(y + row) * to.pitch + x * 4], &px[row * 16], across * 4);
            }
        image.levels[l] = std::move(to);
    }
    image.format = DXGI_FORMAT_R8G8B8A8_UNORM;
}

}  // namespace

void Double(Image& image) {
    if (image.format == DXGI_FORMAT_BC7_UNORM) Unpack(image);
    for (Level& level : image.levels) {
        std::vector<uint8_t>& px = level.px;
        switch (image.format) {
            case DXGI_FORMAT_BC2_UNORM:
                for (size_t i = 0; i + 16 <= px.size(); i += 16) DoubleBc2(&px[i]);
                break;
            case DXGI_FORMAT_BC3_UNORM:
                for (size_t i = 0; i + 16 <= px.size(); i += 16) DoubleBc3(&px[i]);
                break;
            case DXGI_FORMAT_B8G8R8A8_UNORM:
            case DXGI_FORMAT_R8G8B8A8_UNORM:
                for (size_t i = 3; i < px.size(); i += 4) px[i] = Twice(px[i]);
                break;
            default: break;  // BC1 is opaque or clear
        }
    }
}

}  // namespace gpu::pack_alpha
