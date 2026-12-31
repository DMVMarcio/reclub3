#pragma once
#include <cstdint>
#include <vector>

#include "game/plants.h"
#include "game/ray_mesh.h"
#include "game/scene.h"

// A tree of the game's, whose crown is a few flat cards, made one with depth: boughs, and on them sprays of leaves that
// fill the room between the cards.
namespace tree_shape {

constexpr float kReach = 4;  // metres that one stands for in Vertex::from

struct Vertex {
    float place[3];
    uint32_t colour;  // blue in the low byte
    float uv[2];      // of the game's texture; leaf_hlsl.h draws those from kSprayUv on
    int16_t from[4];  // of a spray: where it is from the spray's middle, and the spray's place in their order
};
static_assert(sizeof(Vertex) == 32);

struct Ball {
    scene::Vec3 middle;
    float radius;
};

struct Shape {
    uint64_t name = 0;             // the same for the same vertices
    std::vector<Vertex> vertices;  // those of the bark and then four a spray, in their order: a few of the first ones
                                   // already cover all of the crown. None when the game's own cards are to stay
    std::vector<uint32_t> bark;    // its triangles
    std::vector<scene::Vec3> sprays;
    std::vector<Ball> crowns;
};

Shape Make(const ray_mesh::Mesh& mesh, const plants::Species& species, uint32_t seed);

}  // namespace tree_shape
