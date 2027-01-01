#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

// A picture out of a file, by what the system reads them with
namespace launcher::picture_file {

struct Pixels {
    uint32_t width = 0, height = 0;
    std::vector<uint32_t> bgra;  // empty without a picture
};
Pixels Load(const std::filesystem::path& file, uint32_t widest,
            float& shape);  // no larger; width over height of the file's
Pixels Read(const unsigned char* bytes, size_t size);

}  // namespace launcher::picture_file
