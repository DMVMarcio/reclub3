#pragma once
#include <dxgiformat.h>

#include <cstdint>
#include <filesystem>
#include <vector>

// Pictures in files, what Windows's own codecs do there: PNG, JPEG, BMP, TGA, GIF
namespace pictures {

struct Picture {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> pixels;  // BGRA, top row first; empty when there is none
};
Picture Load(const std::filesystem::path& file, uint32_t largest);  // none when a side is longer
Picture Read(const uint8_t* bytes, size_t size, uint32_t largest = 16384);
bool SavePng(const std::filesystem::path& file, uint32_t width, uint32_t height, uint32_t pitch, const std::vector<uint8_t>& bgra);
// blocks (BC1 to BC3) into BGRA
std::vector<uint8_t> Unpack(const std::vector<uint8_t>& blocks, DXGI_FORMAT format, uint32_t width, uint32_t height);

}  // namespace pictures
