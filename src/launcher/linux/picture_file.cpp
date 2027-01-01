#include "launcher/picture_file.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "linux/pictures.h"

namespace launcher::picture_file {

namespace {

// each pixel the mean of those it stands for
Pixels Smaller(const Pixels& from, uint32_t w, uint32_t h) {
    Pixels out{w, h, std::vector<uint32_t>(size_t(w) * h)};
    for (uint32_t y = 0; y < h; y++) {
        const uint32_t y0 = uint32_t(uint64_t(y) * from.height / h);
        const uint32_t y1 = std::max(y0 + 1, uint32_t(uint64_t(y + 1) * from.height / h));
        for (uint32_t x = 0; x < w; x++) {
            const uint32_t x0 = uint32_t(uint64_t(x) * from.width / w);
            const uint32_t x1 = std::max(x0 + 1, uint32_t(uint64_t(x + 1) * from.width / w));
            uint64_t sum[4] = {};
            for (uint32_t fy = y0; fy < y1; fy++)
                for (uint32_t fx = x0; fx < x1; fx++)
                    for (int c = 0; c < 4; c++) sum[c] += from.bgra[size_t(fy) * from.width + fx] >> c * 8 & 255;
            const uint64_t count = uint64_t(y1 - y0) * (x1 - x0);
            uint32_t& to = out.bgra[size_t(y) * w + x];
            for (int c = 0; c < 4; c++) to |= uint32_t((sum[c] + count / 2) / count) << c * 8;
        }
    }
    return out;
}

Pixels Of(const pictures::Picture& from) {
    Pixels out{from.width, from.height, std::vector<uint32_t>(from.pixels.size() / 4)};
    if (!out.bgra.empty()) std::memcpy(out.bgra.data(), from.pixels.data(), from.pixels.size());
    return out;
}

}  // namespace

Pixels Load(const std::filesystem::path& file, uint32_t widest, float& shape) {
    Pixels whole = Of(pictures::Load(file, 16384));
    if (whole.bgra.empty()) return whole;
    shape = float(whole.width) / float(whole.height);
    const float part = float(widest) / float(std::max(whole.width, whole.height));
    if (part >= 1) return whole;
    return Smaller(whole, std::max(1u, uint32_t(float(whole.width) * part)),
                   std::max(1u, uint32_t(float(whole.height) * part)));
}

Pixels Read(const unsigned char* bytes, size_t size) { return Of(pictures::Read(bytes, size)); }

}  // namespace launcher::picture_file
