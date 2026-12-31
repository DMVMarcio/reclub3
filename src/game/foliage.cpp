// The game's trees are a few flat cards with a picture of leaves, half of each dark and half lit. In their place, in the
// same draw, goes a crown with depth (tree_shape.cpp): what lights it, reflects it and hides behind it takes it for the
// game's own. Farther ones have fewer and larger sprays of leaves, and each grows from nothing as one comes nearer.
#include "game/foliage.h"

#include <dxgiformat.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "common/draw_distance.h"
#include "common/effects.h"
#include "game/crowns.h"
#include "game/leaf_hlsl.h"
#include "game/menus.h"
#include "game/plants.h"
#include "game/ray_mesh.h"
#include "game/ray_scene.h"
#include "game/tree_shape.h"
#include "gpu/shaders.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr size_t kPlace = 0, kColour = 3, kCoordinates = 9, kFrom = 10;  // D3DVSDE registers; the last one is ours
constexpr uint32_t kGameRegisters = 1u << kPlace | 1u << kColour | 1u << kCoordinates;
// some have coordinates for a second texture too, and none
constexpr uint32_t kSpare = 1u << kFrom;
// The game keeps its projection in the vertex programs' constants for these draws too, which have no program
constexpr size_t kProjectionRows = 96 + 4;
constexpr size_t kShown = 0;  // of the vertex programs' registers, free in these draws

constexpr float kWhole = 14;       // metres up to which a crown has all of its sprays, times the draw distance
constexpr float kFewest = 0.11f;   // of them
constexpr float kLargest = 3.3f;   // times its size a spray grows to where they are few: enough to cover as much
constexpr float kMost = 26000;     // to a draw, which may be of ten trees
constexpr float kGrowing = 0.25f;  // of its share of them: over which a spray grows to its size
constexpr float kSorted = 90;      // metres up to which the sprays go from back to front, for their edges
constexpr uint32_t kMadeAtOnce = 4, kStale = 1200;  // trees, views since one was last seen
constexpr size_t kShapes = 384;

struct Kept {
    std::future<tree_shape::Shape> made;  // on a thread of its own: a group of trees takes up to 20 ms
    tree_shape::Shape shape;
    uint32_t used = 0;
};
std::unordered_map<uint64_t, Kept> g_shapes;
uint32_t g_views = 0, g_making = 0;
uint32_t g_target = 0;
Camera g_camera{};
constexpr uint32_t kViewFloats = sizeof(Camera) / sizeof(float);

const tree_shape::Shape* g_drawn = nullptr;  // by the draw under way
float g_share = 1, g_size = 1;
std::vector<uint32_t> g_indices;
std::vector<float> g_depths;
std::vector<uint16_t> g_bins;

float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }

Vec3 Seen(const gpu::State& s, const Vec3& local) {
    const auto project = [&](size_t r) {
        const auto& row = s.vsc[kProjectionRows + r];
        return row[0] * local[0] + row[1] * local[1] + row[2] * local[2] + row[3];
    };
    return {project(0) * g_camera.wide, project(1) * g_camera.high, -project(3)};
}

void Forget() {
    g_shapes.clear();
    g_making = 0;
}

void TakeMade() {
    if (!g_making) return;
    for (auto& [key, kept] : g_shapes) {
        if (!kept.made.valid() || kept.made.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        kept.shape = kept.made.get();
        kept.shape.name = key;
        g_making--;
    }
}

const tree_shape::Shape* Find(const gpu::Assembled& geometry, const plants::Species& species) {
    uint64_t key = ray_mesh::Key(geometry, nullptr);
    if (!key) return nullptr;
    key = gpu::Hash(&species.pigments[0], sizeof(species.pigments[0]), key);
    auto at = g_shapes.find(key);
    if (at == g_shapes.end()) {
        ray_mesh::Mesh mesh;
        if (g_making == kMadeAtOnce || !ray_mesh::Read(geometry, nullptr, mesh)) return nullptr;
        if (g_shapes.size() >= kShapes)
            std::erase_if(g_shapes,
                          [](const auto& e) { return !e.second.made.valid() && g_views - e.second.used > kStale; });
        if (g_shapes.size() >= kShapes) Forget();
        const uint32_t seed = uint32_t(key ^ key >> 32) | 1;
        at = g_shapes.emplace(key, Kept{}).first;
        at->second.made = std::async(std::launch::async, [mesh = std::move(mesh), &species, seed] {
            return tree_shape::Make(mesh, species, seed);
        });
        g_making++;
    }
    Kept& kept = at->second;
    kept.used = g_views;
    return kept.made.valid() ? nullptr : &kept.shape;
}

// Tells put the place of each of the first sprays from the farthest on. By steps of depth, a thousand over the tree:
// sorting them outright took longer than all the rest of the city's drawing
void BackToFront(const gpu::State& state, const std::vector<Vec3>& sprays, size_t count, const auto& put) {
    constexpr size_t kSteps = 1024;
    const auto& row = state.vsc[kProjectionRows + 3];
    const float x = row[0], y = row[1], z = row[2];
    g_depths.resize(count);
    g_bins.resize(count);
    float least = 1e9f, most = -1e9f;
    for (size_t i = 0; i < count; i++) {
        const float depth = x * sprays[i][0] + y * sprays[i][1] + z * sprays[i][2];
        g_depths[i] = depth;
        least = std::min(least, depth);
        most = std::max(most, depth);
    }
    const float steps = float(kSteps - 1) / std::max(most - least, 1e-3f);
    uint32_t starts[kSteps + 1] = {};
    for (size_t i = 0; i < count; i++) {
        g_bins[i] = uint16_t((most - g_depths[i]) * steps);
        starts[g_bins[i] + 1]++;
    }
    for (size_t i = 0; i < kSteps; i++) starts[i + 1] += starts[i];
    for (size_t i = 0; i < count; i++) put(starts[g_bins[i]]++, i);
}

void Dress(const gpu::State& state, const tree_shape::Shape& shape, float nearest, gpu::Assembled& a) {
    const size_t all = shape.sprays.size(), first = shape.vertices.size() - 4 * all;
    g_share = std::max(std::pow(std::min(1.0f, kWhole * draw_distance::Times() / nearest), 1.1f), kFewest);
    g_share = std::min(g_share, kMost / float(all));
    g_size = std::min(1 / std::sqrt(g_share), kLargest);
    const size_t count = std::min(all, size_t(std::ceil(float(all) * g_share)));
    g_indices.resize(shape.bark.size() + 6 * count);
    std::ranges::copy(shape.bark, g_indices.begin());
    uint32_t* const sprays = g_indices.data() + shape.bark.size();
    const auto put = [&](size_t place, size_t spray) {
        const uint32_t v = uint32_t(first + 4 * spray);
        uint32_t* const at = sprays + 6 * place;
        at[0] = at[3] = v;
        at[1] = v + 1;
        at[2] = at[4] = v + 2;
        at[5] = v + 3;
    };
    if (nearest < kSorted) {
        BackToFront(state, shape.sprays, count, put);
    } else {
        for (size_t i = 0; i < count; i++) put(i, i);
    }

    a.vertices.clear();
    a.regs = kGameRegisters | 1u << kFrom;
    a.vertex_count = uint32_t(first + 4 * count);
    a.topology = gpu::Topology::Triangles;
    a.strip = false;
    a.decode = 0;
    const auto element = [&](size_t reg, DXGI_FORMAT format, size_t offset) {
        a.elements[reg] = {.format = uint8_t(format), .buffer = 0, .offset = uint16_t(offset)};
    };
    using tree_shape::Vertex;
    element(kPlace, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(Vertex, place));
    element(kColour, DXGI_FORMAT_B8G8R8A8_UNORM, offsetof(Vertex, colour));
    element(kCoordinates, DXGI_FORMAT_R32G32_FLOAT, offsetof(Vertex, uv));
    element(kFrom, DXGI_FORMAT_R16G16B16A16_SNORM, offsetof(Vertex, from));
    a.buffers[0] = {reinterpret_cast<const uint8_t*>(shape.vertices.data()), uint32_t(a.vertex_count * sizeof(Vertex)),
                    sizeof(Vertex), shape.name, uint32_t(shape.vertices.size() * sizeof(Vertex))};
    a.buffer_count = 1;
    a.index_src = g_indices.data();
    a.index16 = false;
    a.index_count = uint32_t(g_indices.size());
    a.base_vertex = 0;
    g_drawn = &shape;
}

bool Put(std::string& in, std::string_view what, std::string_view by) {
    const size_t at = in.find(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

bool Wanted() { return effects::g_foliage && !menus::InGarage() && !menus::InFrontEnd(); }

}  // namespace

namespace foliage {

bool Watched() { return Wanted() || crowns::Wanted(); }

void SendBegin(const Camera& camera) {
    d3d::Post(scene::kFoliageBegin, reinterpret_cast<const float*>(&camera), kViewFloats);
}

void Begin(const gpu::State& state, const float* values, uint32_t count) {
    EndView();
    crowns::Clear();
    if (count != kViewFloats) return;
    TakeMade();
    std::memcpy(&g_camera, values, sizeof(g_camera));
    g_target = state.rt.data;
}

void Draw(const gpu::State& state, gpu::Assembled& geometry) {
    g_drawn = nullptr;
    if (!g_target || state.rt.data != g_target || ray_scene::Learning() || (geometry.regs & ~kSpare) != kGameRegisters)
        return;
    const plants::Species* species = plants::Of(state);
    if (!species) return;
    const tree_shape::Shape* shape = Find(geometry, *species);
    if (!shape || shape->crowns.empty()) return;
    float nearest = 1e9f;
    for (const auto& [middle, radius] : shape->crowns) {
        const Vec3 at = Seen(state, middle);
        crowns::Add(at, radius);
        nearest = std::min(nearest, std::max(Length(at) - radius, 1.0f));
    }
    if (Wanted() && !shape->sprays.empty()) Dress(state, *shape, nearest, geometry);
}

void EndView() {
    g_target = 0;
    g_views++;
}

void Reset() {
    EndView();
    crowns::Clear();
    g_drawn = nullptr;
    Forget();
    plants::Reset();
}

uint32_t Variant() { return g_drawn ? kVariant : 0; }

void Constants(float (*registers)[4]) {
    if (!g_drawn) return;
    const float shown[4] = {g_share, g_size, kGrowing, tree_shape::kReach};
    std::memcpy(registers[kShown], shown, sizeof(shown));
}

std::string Vertex(std::string hlsl) {
    Put(hlsl, "float4 ip = float4(i.v0.xyz, 1);",
        "float4 ip = float4(i.v0.xyz, 1);\n"
        "    ip.xyz += i.v10.xyz * c[0].w * (saturate((1 + c[0].z - i.v10.w / c[0].x) / c[0].z) * c[0].y - 1);");
    return hlsl;
}

std::string Pixel(std::string hlsl) {
    const std::string kept = hlsl;
    const size_t at = hlsl.find("float4 t0 = ");
    if (at == std::string::npos) return hlsl;
    hlsl.insert(hlsl.find('\n', at) + 1, "if (tc0.x > 900) t0 = Spray(tc0.xy);\n");
    return Put(hlsl, "float4 main(", std::string(kLeafHlsl) + "float4 main(") ? hlsl : kept;
}

}  // namespace foliage
