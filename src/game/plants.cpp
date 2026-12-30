#include "game/plants.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

#include "game/texture_pixels.h"
#include "gpu/shaders.h"
#include "gpu/texturedumper.h"
#include "kernel/kernel.h"

namespace {

using plants::Leaf;
using plants::Species;

constexpr uint32_t kSourceAlpha = 0x302;
constexpr size_t kTextures = 1024;  // by address: the game loads others in the place of those left behind
constexpr size_t kPigments = 64;
constexpr uint8_t kOpaque = 80;

// by texturedumper::Key: San Diego, Atlanta, Detroit and Tokyo use each other's
struct Known {
    uint64_t key;
    Leaf leaf;
    float size;
};
constexpr Known kKnown[] = {
    // trees
    {0x92c0ef4eee59e1c0, Leaf::Broad, 1},
    {0xeb74b17b3a54d6ad, Leaf::Narrow, 0.8f},
    {0x2c4af7fd15a0bfb5, Leaf::Narrow, 0.8f},
    {0x9b4623f2740b2f18, Leaf::Broad, 1},
    {0xc81e033f8f1d49f3, Leaf::Broad, 1},
    {0xd3630d30a54cf6c6, Leaf::Broad, 1},
    {0x32321b9c80ebf884, Leaf::Narrow, 1.1f},
    {0x51aa0ad4483e411c, Leaf::Broad, 1},
    {0x611fbe2a3f29fa7e, Leaf::Broad, 1},
    {0x8cd0108c62a1470c, Leaf::Broad, 1},
    {0x00cb96afa21e3557, Leaf::Broad, 1},
    {0xd2fb01d32ea69b3f, Leaf::Broad, 1},
    {0xe67163f24bf80a97, Leaf::Broad, 1},
    {0x0bb80ade441eabb7, Leaf::Needle, 1},
    // bushes and plants in pots
    {0xeecc330110416401, Leaf::Broad, 0.8f},
    {0x2c7675287a448c59, Leaf::Broad, 1},
    {0x263512b4e11fed22, Leaf::Broad, 1},
    {0xb66445975952626e, Leaf::Narrow, 1.2f},
    {0xedbe67bc67313174, Leaf::Narrow, 1},
    {0xafdf5abc4a67d396, Leaf::Broad, 0.7f},
    {0x9f5e1854eda6d0aa, Leaf::Broad, 0.8f},
    {0x9b2bb4c82d2c8deb, Leaf::Needle, 0.8f},
    // palms
    {0x5590f63dc30dc38b, Leaf::Frond, 1},
    {0x851cff29547eb2a8, Leaf::Frond, 1},
};

std::unordered_map<uint64_t, Species> g_species;                             // by key
std::unordered_map<uint32_t, std::pair<uint64_t, const Species*>> g_places;  // by address: some of its data, and which

DXGI_FORMAT Compressed(gpu::Host host) {
    switch (host) {
        case gpu::Host::BC1:
            return DXGI_FORMAT_BC1_UNORM;
        case gpu::Host::BC2:
            return DXGI_FORMAT_BC2_UNORM;
        case gpu::Host::BC3:
            return DXGI_FORMAT_BC3_UNORM;
        default:
            return DXGI_FORMAT_UNKNOWN;
    }
}

// how many lines from the first on, or from the last back, are opaque all along
template <typename Full>
std::pair<uint32_t, uint32_t> Ends(uint32_t lines, Full full) {
    uint32_t first = 0, last = 0;
    while (first < lines && full(first)) first++;
    while (last < lines - first && full(lines - 1 - last)) last++;
    return {first, last};
}

Species Learn(const Known& known, const gpu::TextureDesc& desc, const uint8_t* data) {
    Species s{.leaf = known.leaf, .size = known.size, .width = desc.width, .height = desc.height};
    const DXGI_FORMAT format = Compressed(gpu::Format(desc.format).host);
    if (format == DXGI_FORMAT_UNKNOWN) return s;
    gpu::texturedumper::Image image{.format = format, .width = desc.width, .height = desc.height, .levels = {{}}};
    auto& level = image.levels.front();
    gpu::DecodeLevel(desc, 0, 0, data, nullptr, level.px, level.pitch);
    if (!texture_pixels::UnpackBgra(image)) return s;
    const auto& pixels = image.levels.front().px;
    const auto pixel = [&](uint32_t x, uint32_t y) { return pixels.data() + (size_t(y) * s.width + x) * 4; };
    const auto full = [&](uint32_t line, bool column) {
        const uint32_t length = column ? s.height : s.width;
        uint32_t holes = 0;
        for (uint32_t i = 0; i < length; i++) holes += pixel(column ? line : i, column ? i : line)[3] < kOpaque;
        return holes * 32 <= length;
    };

    const auto [left, right] = Ends(s.width, [&](uint32_t x) { return full(x, true); });
    const auto [top, bottom] = Ends(s.height, [&](uint32_t y) { return full(y, false); });
    const float wide = float(s.width), high = float(s.height);
    const uint32_t beside = std::max(left, right), above = std::max(top, bottom);
    if (float(beside) / wide >= std::max(float(above) / high, 0.06f)) {
        s.bark[0] = left >= right ? 0 : 1 - float(right) / wide;
        s.bark[2] = left >= right ? float(left) / wide : 1;
        s.bark[3] = 1;
    } else if (float(above) / high >= 0.06f) {
        s.bark[1] = top >= bottom ? 0 : 1 - float(bottom) / high;
        s.bark[3] = top >= bottom ? float(top) / high : 1;
        s.bark[2] = 1;
    }

    s.leaves.resize(size_t(s.width) * s.height);
    std::vector<uint32_t> found;
    for (uint32_t y = 0; y < s.height; y++) {
        for (uint32_t x = 0; x < s.width; x++) {
            const uint8_t* p = pixel(x, y);
            if (p[3] < kOpaque || s.Bark((float(x) + 0.5f) / wide, (float(y) + 0.5f) / high)) continue;
            s.leaves[size_t(y) * s.width + x] = 1;
            // green, and not the dark that stands for the gaps between leaves
            if (p[1] > 24 && p[1] * 25 > p[2] * 23 && p[1] * 25 > p[0] * 27)
                found.push_back(uint32_t(p[0] | p[1] << 8 | p[2] << 16));
        }
    }
    // the brighter ones: the others are leaves in the shade of these, which there is of its own
    const auto bright = [](uint32_t c) { return (c & 255) + 6 * (c >> 8 & 255) + 3 * (c >> 16 & 255); };
    std::ranges::sort(found, {}, bright);
    found.erase(found.begin(), found.begin() + ptrdiff_t(found.size() * 2 / 5));
    for (size_t i = 0; i < std::min(kPigments, found.size()); i++)
        s.pigments.push_back(found[found.size() * i / std::min(kPigments, found.size())]);
    if (s.pigments.empty()) s.leaves.clear();
    return s;
}

}  // namespace

namespace plants {

bool Species::Bark(float u, float v) const {
    u -= std::floor(u), v -= std::floor(v);
    return u >= bark[0] && u <= bark[2] && v >= bark[1] && v <= bark[3] && bark[2] > bark[0] && bark[3] > bark[1];
}

bool Species::Leafy(float u, float v) const {
    if (leaves.empty() || !std::isfinite(u) || !std::isfinite(v)) return false;
    const auto x = std::min(uint32_t((u - std::floor(u)) * float(width)), width - 1);
    const auto y = std::min(uint32_t((v - std::floor(v)) * float(height)), height - 1);
    return leaves[size_t(y) * width + x] != 0;
}

const Species* Of(const gpu::State& state) {
    const auto simple = [&](uint32_t method) { return state.simple[method >> 2]; };
    if (state.ps || !(state.vs_handle & 1) || !state.rs[gpu::kRsZEnable] || !simple(gpu::kMZWriteEnable) ||
        !simple(gpu::kMColorWriteEnable) || !simple(gpu::kMAlphaTestEnable) ||
        (simple(gpu::kMBlendEnable) && simple(gpu::kMSrcBlend) != kSourceAlpha))
        return nullptr;
    gpu::TextureDesc desc;
    if (!gpu::DescribeStage(state, 0, desc) || desc.cube || desc.depth != 1 || desc.width < 32 || desc.height < 32 ||
        desc.width > 256 || desc.height > 256)
        return nullptr;

    const auto* data = static_cast<const uint8_t*>(kernel::HostPtr(desc.data));
    const uint32_t size = gpu::LevelSize(desc, 0);
    const uint32_t shape[] = {desc.format, desc.width, desc.height};
    uint64_t some = gpu::Hash(shape, sizeof(shape));
    const uint64_t start = some;
    constexpr uint32_t kSamples = 8, kBytes = 32;
    for (uint32_t i = 0; i < kSamples; i++) some = gpu::Hash(data + (size - kBytes) * i / (kSamples - 1), kBytes, some);
    if (auto at = g_places.find(desc.data); at != g_places.end() && at->second.first == some) return at->second.second;

    const uint64_t key = gpu::Hash(data, size, start);
    const Known* known = std::ranges::find(kKnown, key, &Known::key);
    const Species* species = nullptr;
    if (known != std::end(kKnown)) {
        auto at = g_species.find(key);
        if (at == g_species.end()) at = g_species.emplace(key, Learn(*known, desc, data)).first;
        if (!at->second.leaves.empty()) species = &at->second;
    }
    if (g_places.size() >= kTextures) g_places.clear();
    g_places[desc.data] = {some, species};
    return species;
}

void Reset() { g_places.clear(); }

}  // namespace plants
