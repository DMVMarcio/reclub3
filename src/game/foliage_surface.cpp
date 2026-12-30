#include "game/foliage_surface.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "game/ray_mesh.h"
#include "game/texture_pixels.h"
#include "gpu/shaders.h"
#include "kernel/kernel.h"

using namespace scene;

namespace {

using foliage_surface::Anchor;
using foliage_surface::Shape;

constexpr uint32_t kSourceAlpha = 0x302, kInverseSourceAlpha = 0x303;
constexpr uint32_t kTextureCoordinates = 1u << 9;  // D3DVSDE_TEXCOORD0
constexpr size_t kTextures = 512, kShapes = 512, kAnchors = 4096;
constexpr uint32_t kStale = 600;  // views since a kept one was last used
constexpr float kDensity = 11;    // candidates per square metre of the card

struct Mask {
    std::vector<uint16_t> leaves;
    uint32_t width = 0, height = 0;
    uint32_t breadth = 0;
    uint32_t used = 0;

    uint16_t At(float u, float v) const {
        if (!std::isfinite(u) || !std::isfinite(v)) return 0;
        const auto x = std::min(uint32_t((u - std::floor(u)) * width), width - 1);
        const auto y = std::min(uint32_t((v - std::floor(v)) * height), height - 1);
        return leaves[size_t(y) * width + x];
    }
};

std::unordered_map<uint64_t, Mask> g_masks;
std::unordered_map<uint64_t, Shape> g_shapes;
uint32_t g_view = 0;

// the kept one of that key, made when there is none; what no view has used lately goes first
template <typename T, typename Make>
T& Kept(std::unordered_map<uint64_t, T>& all, size_t most, uint64_t key, Make make) {
    auto found = all.find(key);
    if (found == all.end()) {
        if (all.size() >= most) std::erase_if(all, [](const auto& e) { return g_view - e.second.used > kStale; });
        if (all.size() >= most) all.clear();
        found = all.emplace(key, make()).first;
    }
    found->second.used = g_view;
    return found->second;
}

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

Mask FindLeaves(const gpu::TextureDesc& desc, DXGI_FORMAT format, const uint8_t* data) {
    gpu::texturedumper::Image image{.format = format, .width = desc.width, .height = desc.height, .levels = {{}}};
    auto& level = image.levels.front();
    gpu::DecodeLevel(desc, 0, 0, data, nullptr, level.px, level.pitch);
    if (!texture_pixels::UnpackBgra(image)) return {};
    const auto& pixels = image.levels.front().px;

    // Tree atlases also contain bark. Place detail only on opaque leaf texels and require a cutout with substantial
    // foliage before using an atlas. The colour check also rejects vivid decals that use a similar blend state.
    Mask mask{std::vector<uint16_t>(size_t(desc.width) * desc.height), desc.width, desc.height};
    size_t covered = 0, leaves = 0, saturated_non_leaf = 0;
    for (size_t at = 0; at < mask.leaves.size(); at++) {
        const uint8_t* pixel = pixels.data() + at * 4;
        if (pixel[3] < 80) continue;
        covered++;
        const auto [blue, green, red] = std::array{pixel[0], pixel[1], pixel[2]};
        const bool leafy = green > 17 && green * 25 > red * 23 && green * 25 > blue * 30;
        // where a card is thin the picture shows more of what is behind it
        if (leafy && pixel[3] > 170) mask.leaves[at] = uint16_t((red >> 3) << 11 | (green >> 2) << 5 | (blue >> 3));
        leaves += leafy;
        const auto [low, high] = std::minmax({blue, green, red});
        saturated_non_leaf += !leafy && high > 80 && high - low > 50;
    }
    if (covered * 20 < mask.leaves.size() || covered * 10 > mask.leaves.size() * 9 || leaves * 5 < covered ||
        saturated_non_leaf > leaves)
        return {};
    // Frond atlases have more bark and gaps than the dense tree crowns. Keep their new leaves slimmer.
    mask.breadth = uint32_t(31 * std::clamp((float(leaves) / covered - 0.27f) / 0.44f, 0.0f, 1.0f));
    return mask;
}

uint64_t TextureKey(const gpu::TextureDesc& desc, const uint8_t* data) {
    // Streaming can reuse a texture's address. Take samples from its first level, including the atlas interior.
    const uint32_t size = gpu::LevelSize(desc, 0);
    const uint32_t id[] = {desc.data, desc.width, desc.height, desc.format};
    uint64_t key = gpu::Hash(id, sizeof(id));
    constexpr uint32_t kSamples = 8, kBytes = 32;
    for (uint32_t i = 0; i < kSamples; i++) key = gpu::Hash(data + (size - kBytes) * i / (kSamples - 1), kBytes, key);
    return key;
}

float Random(uint32_t n) {
    n = (n ^ (n >> 16)) * 0x7FEB352D;
    n = (n ^ (n >> 15)) * 0x846CA68B;
    return float((n ^ (n >> 16)) & 0xFFFFFF) / 16777216;
}

Shape Scatter(const gpu::Assembled& geometry, const Mask& mask) {
    static ray_mesh::Mesh mesh;
    if (!ray_mesh::Read(geometry, nullptr, mesh)) return {};
    Shape shape;
    auto& anchors = shape.anchors;
    for (size_t i = 0; i < mesh.triangles.size() && anchors.size() < kAnchors; i += 3) {
        const auto& a = mesh.vertices[mesh.triangles[i]];
        const auto& b = mesh.vertices[mesh.triangles[i + 1]];
        const auto& c = mesh.vertices[mesh.triangles[i + 2]];
        const Vec3 first{b.place[0] - a.place[0], b.place[1] - a.place[1], b.place[2] - a.place[2]};
        const Vec3 second{c.place[0] - a.place[0], c.place[1] - a.place[1], c.place[2] - a.place[2]};
        const Vec3 normal{first[1] * second[2] - first[2] * second[1], first[2] * second[0] - first[0] * second[2],
                          first[0] * second[1] - first[1] * second[0]};
        const float area = std::sqrt(Dot(normal, normal));
        const float samples = 0.5f * area * kDensity;
        if (!std::isfinite(samples) || samples < 0.15f) continue;
        const uint32_t seed = uint32_t(i) * 0x9E3779B9;
        const uint32_t count = uint32_t(std::min(samples + Random(seed), 160.0f));
        for (uint32_t sample = 0; sample < count && anchors.size() < kAnchors; sample++) {
            const uint32_t id = seed + 3 * sample + 1;
            const float r = std::sqrt(Random(id)), s = r * Random(id + 1), t = r - s, q = 1 - r;
            const float u = q * a.uv[0] + s * b.uv[0] + t * c.uv[0], v = q * a.uv[1] + s * b.uv[1] + t * c.uv[1];
            const uint16_t colour = mask.At(u, v);
            if (!colour) continue;
            const float du = 2.0f / mask.width, dv = 2.0f / mask.height;
            const uint32_t neighbours = (mask.At(u - du, v) != 0) + (mask.At(u + du, v) != 0) +
                                        (mask.At(u, v - dv) != 0) + (mask.At(u, v + dv) != 0);
            if (neighbours < 2) continue;
            const float material = float(colour | mask.breadth << 16 | neighbours << 21);
            anchors.push_back({Vec3{a.place[0], a.place[1], a.place[2]} + first * s + second * t, Random(id + 2),
                               normal * (1 / area), material});
        }
    }
    if (anchors.empty()) return shape;
    std::ranges::sort(anchors, {}, &Anchor::variation);
    Vec3 low = anchors[0].place, high = low;
    for (const Anchor& anchor : anchors) {
        for (size_t k = 0; k < 3; k++) {
            low[k] = std::min(low[k], anchor.place[k]);
            high[k] = std::max(high[k], anchor.place[k]);
        }
    }
    shape.middle = (low + high) * 0.5f;
    for (const Anchor& anchor : anchors) {
        const Vec3 off = anchor.place - shape.middle;
        shape.radius = std::max(shape.radius, std::sqrt(Dot(off, off)));
    }
    return shape;
}

}  // namespace

namespace foliage_surface {

const Shape* Of(const gpu::State& state, const gpu::Assembled& geometry) {
    const auto simple = [&](uint32_t method) { return state.simple[method >> 2]; };
    if (state.ps || !(state.vs_handle & 1) || !(geometry.regs & kTextureCoordinates) || !state.rs[gpu::kRsZEnable] ||
        !simple(gpu::kMZWriteEnable) || !simple(gpu::kMColorWriteEnable) || !simple(gpu::kMAlphaTestEnable) ||
        !simple(gpu::kMBlendEnable) || simple(gpu::kMSrcBlend) != kSourceAlpha ||
        simple(gpu::kMDestBlend) != kInverseSourceAlpha)
        return nullptr;

    gpu::TextureDesc desc;
    if (!gpu::DescribeStage(state, 0, desc) || desc.cube || desc.depth != 1 || desc.width < 32 || desc.height < 32 ||
        desc.width > 512 || desc.height > 512)
        return nullptr;
    const DXGI_FORMAT format = Compressed(gpu::Format(desc.format).host);
    if (format == DXGI_FORMAT_UNKNOWN) return nullptr;
    const auto* data = static_cast<const uint8_t*>(kernel::HostPtr(desc.data));
    uint64_t key = TextureKey(desc, data);
    const Mask& mask = Kept(g_masks, kTextures, key, [&] { return FindLeaves(desc, format, data); });
    if (mask.leaves.empty()) return nullptr;

    const uint64_t mesh = ray_mesh::Key(geometry, nullptr);
    if (!mesh) return nullptr;
    key = gpu::Hash(&mesh, sizeof(mesh), key);
    const Shape& shape = Kept(g_shapes, kShapes, key, [&] { return Scatter(geometry, mask); });
    return shape.anchors.empty() ? nullptr : &shape;
}

void EndView() { g_view++; }

void Reset() {
    g_masks.clear();
    g_shapes.clear();
}

}  // namespace foliage_surface
