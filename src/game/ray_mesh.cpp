#include "game/ray_mesh.h"

#include <dxgiformat.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/water.h"
#include "gpu/shaders.h"

namespace {

// D3DVSDE registers
constexpr size_t kPlace = 0, kWeights = 1, kNormal = 2, kColour = 3, kCoordinates = 9, kIndices = 12;
constexpr int kBoneRows = 96;        // vertex shader constants, from the first one
constexpr size_t kIndexScale = 105;  // the one whose last number turns an index into a row
constexpr uint32_t kMostVertices = 1u << 16;
constexpr uint32_t kGreater = 0x204, kAtLeast = 0x206;  // alpha tests
constexpr uint32_t kZero = 0, kOne = 1, kSrcAlpha = 0x302, kInvSrcAlpha = 0x303;

template <typename T>
void Numbers(const uint8_t* from, int n, float scale, float* out) {
    for (int i = 0; i < n; i++) {
        T v;
        std::memcpy(&v, from + size_t(i) * sizeof(T), sizeof(T));
        out[i] = float(v) * scale;
    }
}

// false for one no city or car has
bool Element(uint8_t format, uint64_t decode, const uint8_t* from, float out[4]) {
    switch (format) {
        case DXGI_FORMAT_R32G32_FLOAT:
            Numbers<float>(from, 2, 1, out);
            return true;
        case DXGI_FORMAT_R32G32B32_FLOAT:
            Numbers<float>(from, 3, 1, out);
            return true;
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
            Numbers<float>(from, 4, 1, out);
            return true;
        case DXGI_FORMAT_R16G16_SNORM:
            Numbers<int16_t>(from, 2, 1 / 32767.0f, out);
            return true;
        case DXGI_FORMAT_R16G16B16A16_SNORM:
            Numbers<int16_t>(from, 4, 1 / 32767.0f, out);
            return true;
        case DXGI_FORMAT_R16G16_SINT:
            Numbers<int16_t>(from, 2, 1, out);
            return true;
        case DXGI_FORMAT_R16G16B16A16_SINT:
            Numbers<int16_t>(from, 4, 1, out);
            return true;
        case DXGI_FORMAT_B8G8R8A8_UNORM:
            Numbers<uint8_t>(from, 4, 1 / 255.0f, out);
            std::swap(out[0], out[2]);
            return true;
        case DXGI_FORMAT_R32_UINT: {
            if (decode != gpu::kDecodePacked) return false;
            uint32_t v;
            std::memcpy(&v, from, 4);
            out[0] = float(int32_t(v << 21) >> 21) / 1023;
            out[1] = float(int32_t(v << 10) >> 21) / 1023;
            out[2] = float(int32_t(v) >> 22) / 511;
            return true;
        }
        default:
            return false;
    }
}

struct Source {
    const uint8_t* bytes = nullptr;
    uint32_t stride = 0, room = 0;
    uint8_t format = 0;
    uint64_t decode = 0;
    bool At(uint32_t vertex, float out[4]) const {
        return bytes && vertex < room && Element(format, decode, bytes + size_t(vertex) * stride, out);
    }
};

Source Find(const gpu::Assembled& a, size_t reg) {
    if (!(a.regs >> reg & 1)) return {};
    const gpu::VertexElement& e = a.elements[reg];
    const gpu::VertexBuffer& b = a.buffers[e.buffer];
    if (!b.stride) return {};
    return {b.src + e.offset, b.stride, b.bytes / b.stride, e.format, a.decode >> (reg * 4) & 15};
}

uint32_t Byte(float f) { return uint32_t(std::lround(std::clamp(f, 0.0f, 1.0f) * 255)); }
uint32_t SignedByte(float f) { return uint32_t(std::lround(std::clamp(f, -1.0f, 1.0f) * 127)) & 255; }

// a place and a direction, each by three matrices
void Bend(ray_mesh::Bones bones, const float weights[4], const float indices[4], float place[3], float normal[3]) {
    const float shares[3] = {weights[0], weights[1], weights[3] - weights[0] - weights[1]};
    float at[3] = {}, to[3] = {};
    for (int b = 0; b < 3; b++) {
        int first = std::clamp(int(std::floor(indices[b] * bones[kIndexScale][3])), 0, kBoneRows - 3);
        for (int r = 0; r < 3; r++) {
            const auto& row = bones[first + r];
            at[r] += (row[0] * place[0] + row[1] * place[1] + row[2] * place[2] + row[3]) * shares[b];
            to[r] += (row[0] * normal[0] + row[1] * normal[1] + row[2] * normal[2]) * shares[b];
        }
    }
    std::copy(at, at + 3, place);
    std::copy(to, to + 3, normal);
}

uint32_t Index(const gpu::Assembled& a, uint32_t i) {
    if (!a.index_count) return i;
    if (!a.index16) return static_cast<const uint32_t*>(a.index_src)[i];
    return static_cast<const uint16_t*>(a.index_src)[i];
}

}  // namespace

namespace ray_mesh {

bool Solid(const gpu::State& s, uint32_t& flags, float& hole) {
    auto simple = [&](uint32_t method) { return s.simple[method >> 2]; };
    if (!simple(gpu::kMZWriteEnable) || !simple(gpu::kMColorWriteEnable) || !s.rs[gpu::kRsZEnable]) return false;
    // it lies as good as in the sand, and would hide the light from it where its picture has foam
    if (water::IsSurf(s)) return false;
    uint32_t from = simple(gpu::kMSrcBlend), to = simple(gpu::kMDestBlend);
    if (!simple(gpu::kMBlendEnable) || (from == kOne && to == kZero)) {
        uint32_t test = simple(gpu::kMAlphaFunc), limit = simple(gpu::kMAlphaRef);
        if (simple(gpu::kMAlphaTestEnable) && (test == kGreater || (test == kAtLeast && limit))) {
            flags |= rays::kSeeThrough;
            hole = float(limit) / 255;
        }
        return true;
    }
    // the road, windows and paint: alpha is how much of the reflection under them shows
    if (from == kInvSrcAlpha && to == kSrcAlpha) return true;
    // what is painted over the rest, not light added to it
    flags |= rays::kSeeThrough;
    hole = 0.5f;
    return from == kSrcAlpha && to == kInvSrcAlpha;
}

Bones FindBones(const gpu::State& s, const gpu::Assembled& a) {
    constexpr uint32_t kBoth = 1u << kWeights | 1u << kIndices;
    return (s.vs_handle & 1) && (a.regs & kBoth) == kBoth ? s.vsc.data() : nullptr;
}

// an address is used again for another shape as the city streams in: a sample of what is there tells them apart
uint64_t Key(const gpu::Assembled& a, Bones bones) {
    uint32_t count = a.index_count ? a.index_count : a.draw_count;
    if (a.topology != gpu::Topology::Triangles || a.pretransformed || count < 3 || !(a.regs & 1)) return 0;
    if (!a.vertex_count || a.vertex_count > kMostVertices) return 0;
    const gpu::VertexBuffer& b = a.buffers[a.elements[kPlace].buffer];
    uint64_t key = gpu::Hash(&a.mesh, sizeof(a.mesh), count);
    constexpr uint32_t kSamples = 8;
    uint32_t bytes = std::min<uint32_t>(b.stride, 32);
    for (uint32_t i = 0; i < kSamples; i++) {
        uint32_t vertex = uint32_t(uint64_t(a.vertex_count - 1) * i / (kSamples - 1));
        size_t at = size_t(vertex) * b.stride;
        if (at + bytes <= b.bytes) key = gpu::Hash(b.src + at, bytes, key);
    }
    if (a.index_count) {
        size_t size = a.index16 ? 2 : 4, sample = std::min<size_t>(count * size, 32);
        const auto* from = static_cast<const uint8_t*>(a.index_src);
        key = gpu::Hash(from, sample, key);
        key = gpu::Hash(from + count * size - sample, sample, key);
    }
    if (bones) key = gpu::Hash(bones, kBoneRows * sizeof(*bones), key);
    return key ? key : 1;
}

bool Read(const gpu::Assembled& a, Bones bones, Mesh& out) {
    Source weights = Find(a, kWeights), indices = Find(a, kIndices);
    Source place = Find(a, kPlace), normal = Find(a, kNormal), colour = Find(a, kColour), uv = Find(a, kCoordinates);
    out.vertices.resize(a.vertex_count);
    out.triangles.clear();
    for (uint32_t i = 0; i < a.vertex_count; i++) {
        rays::Vertex& v = out.vertices[i];
        float f[4] = {0, 0, 0, 1};
        if (!place.At(i, f)) return false;
        float n[4] = {};
        bool smooth = normal.At(i, n);
        if (bones) {
            float w[4] = {0, 0, 0, 1}, bone[4] = {};
            weights.At(i, w);
            if (!indices.At(i, bone)) return false;
            Bend(bones, w, bone, f, n);
        }
        std::copy(f, f + 3, v.place);
        v.normal = smooth ? SignedByte(n[0]) | SignedByte(n[1]) << 8 | SignedByte(n[2]) << 16 : 0;
        float c[4] = {1, 1, 1, 1};
        colour.At(i, c);
        v.colour = Byte(c[0]) | Byte(c[1]) << 8 | Byte(c[2]) << 16 | Byte(c[3]) << 24;
        float t[4] = {};
        uv.At(i, t);
        std::copy(t, t + 2, v.uv);
    }
    uint32_t count = a.index_count ? a.index_count : a.draw_count;
    for (uint32_t i = 0; i + 2 < count; i += a.strip ? 1 : 3) {
        int64_t corner[3];
        for (uint32_t j = 0; j < 3; j++) corner[j] = int64_t(Index(a, i + j)) + a.base_vertex;
        if (corner[0] == corner[1] || corner[1] == corner[2] || corner[0] == corner[2]) continue;
        if (std::ranges::any_of(corner, [&](int64_t c) { return c < 0 || c >= a.vertex_count; })) continue;
        if (a.strip && (i & 1)) std::swap(corner[0], corner[1]);
        for (int64_t c : corner) out.triangles.push_back(uint32_t(c));
    }
    return !out.triangles.empty();
}

}  // namespace ray_mesh
