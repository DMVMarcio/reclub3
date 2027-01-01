#include "linux/pictures.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_HDR
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include <stb_image_write.h>
#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#include <bcdec.h>

namespace pictures {

Picture Read(const uint8_t* bytes, size_t size, uint32_t largest) {
    Picture out;
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(bytes, int(size), &w, &h, &channels) || w <= 0 || h <= 0 || uint32_t(std::max(w, h)) > largest) return out;
    uint8_t* read = stbi_load_from_memory(bytes, int(size), &w, &h, &channels, 4);
    if (!read) return out;
    out = {uint32_t(w), uint32_t(h), std::vector<uint8_t>(read, read + size_t(w) * size_t(h) * 4)};
    stbi_image_free(read);
    for (size_t i = 0; i < out.pixels.size(); i += 4) std::swap(out.pixels[i], out.pixels[i + 2]);
    return out;
}

Picture Load(const std::filesystem::path& file, uint32_t largest) {
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    return bytes.empty() ? Picture{} : Read(bytes.data(), bytes.size(), largest);
}

bool SavePng(const std::filesystem::path& file, uint32_t width, uint32_t height, uint32_t pitch, const std::vector<uint8_t>& bgra) {
    std::vector<uint8_t> rgba(size_t(width) * height * 4);
    for (uint32_t y = 0; y < height; y++)
        for (uint32_t x = 0; x < width; x++) {
            const uint8_t* from = &bgra[size_t(y) * pitch + x * 4];
            uint8_t* to = &rgba[(size_t(y) * width + x) * 4];
            to[0] = from[2], to[1] = from[1], to[2] = from[0], to[3] = from[3];
        }
    return stbi_write_png(file.c_str(), int(width), int(height), 4, rgba.data(), int(width * 4)) != 0;
}

std::vector<uint8_t> Unpack(const std::vector<uint8_t>& blocks, DXGI_FORMAT format, uint32_t width, uint32_t height) {
    std::vector<uint8_t> out(size_t(width) * height * 4);
    const uint32_t across = (width + 3) / 4, size = format == DXGI_FORMAT_BC1_UNORM ? 8 : 16;
    for (uint32_t by = 0; by * 4 < height; by++)
        for (uint32_t bx = 0; bx < across; bx++) {
            const size_t at = (size_t(by) * across + bx) * size;
            if (at + size > blocks.size()) return out;
            uint8_t block[4 * 4 * 4];
            if (format == DXGI_FORMAT_BC1_UNORM) bcdec_bc1(&blocks[at], block, 16);
            else if (format == DXGI_FORMAT_BC2_UNORM) bcdec_bc2(&blocks[at], block, 16);
            else bcdec_bc3(&blocks[at], block, 16);
            for (uint32_t i = 0; i < 16; i++) {
                const uint32_t x = bx * 4 + i % 4, y = by * 4 + i / 4;
                if (x >= width || y >= height) continue;
                uint8_t* to = &out[(size_t(y) * width + x) * 4];
                to[0] = block[i * 4 + 2], to[1] = block[i * 4 + 1], to[2] = block[i * 4], to[3] = block[i * 4 + 3];
            }
        }
    return out;
}

}  // namespace pictures
