#pragma once
#include <span>

#include "game/scene.h"
#include "gpu/vertex.h"

namespace foliage_surface {

struct Anchor {
    scene::Vec3 place;
    float variation;
    scene::Vec3 normal;
    float material;  // packed colour, breadth and neighbouring leaf coverage, exact in 24 float bits
};

// Positions on the opaque green parts of a foliage card, in the draw's local coordinates.
std::span<const Anchor> Of(const gpu::State& state, const gpu::Assembled& geometry);
void Reset();

}  // namespace foliage_surface
