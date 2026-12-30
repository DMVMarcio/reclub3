#pragma once
#include <cstdint>
#include <vector>

#include "game/scene.h"
#include "gpu/vertex.h"

namespace foliage_surface {

struct Anchor {
    scene::Vec3 place;
    float variation;
    scene::Vec3 normal;
    float material;  // packed colour, breadth and neighbouring leaf coverage, exact in 24 float bits
};

// What the foliage cards of a draw hold, in its local coordinates
struct Shape {
    std::vector<Anchor> anchors;  // on the opaque green parts, by their variation
    scene::Vec3 middle{};
    float radius = 0;
    uint32_t used = 0;
};

const Shape* Of(const gpu::State& state, const gpu::Assembled& geometry);  // null when it has none
void EndView();
void Reset();

}  // namespace foliage_surface
