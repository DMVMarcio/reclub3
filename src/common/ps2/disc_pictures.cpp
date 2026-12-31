#include "common/ps2/disc_pictures.h"

#include <algorithm>
#include <cstdlib>

#include "common/ps2/image.h"

namespace ps2 {
namespace {

// Direct3D's header: a texture used once, the address of its pixels, no lock, the format with the sides.
constexpr uint32_t kTexture = 0x00040001, kDirect3dSize = 0x10, kAddressBits = 0x0FFFFFFF;
constexpr uint32_t kDxt1 = 0x00010C29, kDxt5 = 0x00010F29, kMostSide = 10;  // 1024

// How far apart, of 255: one picture packed twice is up to 8 in the whole and, where it is worst, 41 in a
// block of 4x4.
constexpr uint32_t kMostApart = 8, kMostApartInBlock = 48;

// of two pixels, their colours only as much as they are seen
uint32_t Apart(uint32_t a, uint32_t b) {
    const uint32_t alpha = std::max(a >> 24, b >> 24);
    uint32_t out = 0;
    for (uint32_t shift = 0; shift < 24; shift += 8)
        out += uint32_t(std::abs(int(a >> shift & 255) - int(b >> shift & 255)));
    return out * alpha / (3 * 255) + uint32_t(std::abs(int(a >> 24) - int(b >> 24)));
}

// UINT32_MAX for two that are not the same
uint32_t Apart(const Picture& a, const Picture& b) {
    uint32_t all = 0;
    const uint32_t most = kMostApart * a.width * a.height;
    for (uint32_t y = 0; y < a.height; y += 4)
        for (uint32_t x = 0; x < a.width; x += 4) {
            uint32_t block = 0;
            for (uint32_t i = 0; i < 16; ++i) {
                const size_t at = size_t(y + i / 4) * a.width + x + i % 4;
                block += Apart(a.pixels[at], b.pixels[at]);
            }
            all += block;
            if (block > kMostApartInBlock * 16 || all > most) return UINT32_MAX;
        }
    return all;
}

}  // namespace

void DiscPictures::Add(const std::vector<uint8_t>& movie) {
    try {
        const Image image(movie);
        for (uint32_t at = 0; at + kDirect3dSize <= image.Size(); at += 4) {
            if (image.Get(at) != kTexture || image.Get(at + 8)) continue;
            const uint32_t format = image.Get(at + 0x0C), across = format >> 20 & 15, down = format >> 24 & 15;
            const uint32_t kind = format & 0xFFFFF;
            if ((kind != kDxt1 && kind != kDxt5) || std::min(across, down) < 2 || std::max(across, down) > kMostSide)
                continue;
            const uint32_t size = (1u << (across + down)) / (kind == kDxt1 ? 2 : 1);
            const uint32_t data = image.Get(at + 4) - (image.Base() & kAddressBits);
            if (data > image.Size() || size > image.Size() - data) continue;
            const uint8_t* blocks = image.At(data, size);
            Entry entry{{1u << across, 1u << down, format, kind == kDxt5, {blocks, blocks + size}}, {}};
            entry.picture = Unpack(entry.packed);
            all_.push_back(std::move(entry));
        }
    } catch (const Broken&) {}
}

const Packed* DiscPictures::Find(const Picture& picture) const {
    const Entry* best = nullptr;
    uint32_t least = UINT32_MAX;
    for (const Entry& entry : all_) {
        if (entry.picture.width != picture.width || entry.picture.height != picture.height) continue;
        const uint32_t apart = Apart(entry.picture, picture);
        if (apart >= least) continue;
        least = apart;
        best = &entry;
    }
    return best ? &best->packed : nullptr;
}

}  // namespace ps2
