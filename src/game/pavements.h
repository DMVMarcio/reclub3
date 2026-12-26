#pragma once
#include <cstdint>
#include <vector>

#include "game/scene.h"

// The pavements of the city, which the game keeps as polygons for its people to walk on.
namespace pavements {

struct Edge {
    scene::Vec3 from, to;
    scene::Vec3 out;  // level, one metre long, away from the pavement
};

uint64_t City();                   // tells one loaded city from another; 0 while there is none
const std::vector<Edge>& Edges();  // of the plain ones, but for those that two of them share

}  // namespace pavements
