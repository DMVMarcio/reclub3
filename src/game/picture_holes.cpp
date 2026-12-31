#include "game/picture_holes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "gpu/shaders.h"
#include "kernel/kernel.h"

namespace picture_holes {

struct Mask {
    int w = 0, h = 0;
    std::vector<bool> open;  // empty when there are none
};

namespace {

constexpr uint32_t kDxt1 = 0xC, kDxt3 = 0xE, kDxt5 = 0xF;
constexpr uint32_t kHashed = 4096;  // bytes that tell pictures apart, as the city's addresses are used again
constexpr int kLooks = 6;           // on each side of a triangle
constexpr float kLittle = 0.2f;     // of it, holes in the seams of a wall

std::unordered_map<uint64_t, Mask> g_masks;

// alpha of the 16 pixels of a block, 0 to 255
std::array<int, 16> Alpha(const uint8_t* block, uint32_t format) {
    std::array<int, 16> out;
    if (format == kDxt1) {
        const int first = block[0] | block[1] << 8, second = block[2] | block[3] << 8;
        for (int i = 0; i < 16; i++)
            out[size_t(i)] = first <= second && (block[4 + i / 4] >> (i % 4 * 2) & 3) == 3 ? 0 : 255;
    } else if (format == kDxt3) {
        for (int i = 0; i < 16; i++) out[size_t(i)] = (block[i / 2] >> (i % 2 * 4) & 15) * 17;
    } else {
        const int a = block[0], b = block[1];
        uint64_t bits = 0;
        for (int i = 0; i < 6; i++) bits |= uint64_t(block[2 + i]) << (i * 8);
        for (int i = 0; i < 16; i++) {
            const int k = int(bits >> (i * 3) & 7);
            int& to = out[size_t(i)];
            if (k < 2) {
                to = k ? b : a;
            } else if (a > b) {
                to = ((8 - k) * a + (k - 1) * b) / 7;
            } else {
                to = k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a + (k - 1) * b) / 5;
            }
        }
    }
    return out;
}

}  // namespace

const Mask* Of(const gpu::State& state, float limit) {
    gpu::TextureDesc d;
    if (!state.textures[0] || !gpu::DescribeStage(state, 0, d) || d.cube || d.depth > 1) return nullptr;
    if (d.format != kDxt1 && d.format != kDxt3 && d.format != kDxt5) return nullptr;
    const auto* from = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
    const uint32_t size = gpu::LevelSize(d, 0), bytes = d.format == kDxt1 ? 8 : 16;
    if (!from || d.width < 4 || d.height < 4 || size < d.width / 4 * (d.height / 4) * bytes) return nullptr;
    const int least = int(limit * 255);
    const uint64_t key = gpu::Hash(from, std::min(size, kHashed), uint64_t(d.data) << 8 | uint64_t(least));
    auto [it, made] = g_masks.try_emplace(key);
    Mask& mask = it->second;
    if (!made) return &mask;
    mask.w = int(d.width);
    mask.h = int(d.height);
    std::vector<bool> open(size_t(mask.w) * size_t(mask.h));
    bool any = false;
    for (int y = 0; y < mask.h / 4; y++) {
        for (int x = 0; x < mask.w / 4; x++, from += bytes) {
            const std::array<int, 16> alpha = Alpha(from, d.format);
            for (int i = 0; i < 16; i++) {
                if (alpha[size_t(i)] > least) continue;
                open[size_t(y * 4 + i / 4) * size_t(mask.w) + size_t(x * 4 + i % 4)] = any = true;
            }
        }
    }
    if (any) mask.open = std::move(open);
    return &mask;
}

bool Any(const Mask& mask) { return !mask.open.empty(); }

bool Holed(const Mask& mask, const float a[2], const float b[2], const float c[2]) {
    return Open(mask, a, b, c) > kLittle;
}

float Open(const Mask& mask, const float a[2], const float b[2], const float c[2]) {
    if (mask.open.empty()) return 0;
    int looks = 0, holes = 0;
    for (int i = 0; i < kLooks; i++) {
        for (int j = 0; i + j < kLooks; j++) {
            const float s = (float(i) + 0.33f) / kLooks, t = (float(j) + 0.33f) / kLooks, r = 1 - s - t;
            const float u = a[0] * r + b[0] * s + c[0] * t, v = a[1] * r + b[1] * s + c[1] * t;
            const int x = std::min(int((u - std::floor(u)) * float(mask.w)), mask.w - 1),
                      y = std::min(int((v - std::floor(v)) * float(mask.h)), mask.h - 1);
            if (x < 0 || y < 0) return 1;  // no number
            looks++;
            holes += mask.open[size_t(y) * size_t(mask.w) + size_t(x)];
        }
    }
    return float(holes) / float(looks);
}

float Across(const Mask& mask, const float a[2], const float b[2], const float c[2]) {
    const auto along = [&](int i) {
        const auto [low, high] = std::minmax({a[i], b[i], c[i]});
        return high - low;
    };
    return std::max(along(0) * float(mask.w), along(1) * float(mask.h));
}

void Forget() { g_masks.clear(); }

}  // namespace picture_holes
