#pragma once
#include <cstdint>
#include <vector>

#include "game/scene.h"

// Leaves, paper and scraps that lie in the streets, fly up behind cars and fall again. litter_pass.cpp draws them.
namespace litter {

enum Kind : uint8_t { kLeaf, kSheet, kScrap };

struct Piece {
    scene::Vec3 place;
    scene::Vec3 along, across;  // its own axes, one metre long
    float half;                 // of its length, metres
    Kind kind;
    uint8_t own;  // tells its colour and shape from the others'
    bool lies;    // on whatever ground there is by its place
};

// The pieces around the camera, `street_air` having been told of this frame's cars.
const std::vector<Piece>& Step(const scene::Vec3& viewer);

}  // namespace litter
