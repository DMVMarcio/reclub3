#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "gpu/vertex.h"
#include "raytracing/world.h"

// A draw's vertices as rays need them: the console's many formats made one, and strips made lists.
namespace ray_mesh {

struct Mesh {
    std::vector<rays::Vertex> vertices;
    std::vector<uint32_t> triangles;
};

// People are bent by the vertex shader: bones is null, or its constants, from which each vertex takes up to three
// matrices of three rows
using Bones = const std::array<float, 4>*;
Bones FindBones(const gpu::State& state, const gpu::Assembled& draw);

// whether the draw is something solid; adds rays::kSeeThrough to flags when its alpha has holes, where it is under `hole`
bool Solid(const gpu::State& state, uint32_t& flags, float& hole);

// the same for each drawing of the same shape; 0 when it is none that rays can hit
uint64_t Key(const gpu::Assembled& draw, Bones bones);
bool Read(const gpu::Assembled& draw, Bones bones, Mesh& out);

}  // namespace ray_mesh
