#pragma once
#include <vector>

#include "game/scene.h"

// How the air of the streets moves: the wind, with its gusts, and what cars drag along behind them.
namespace street_air {

struct Mover {
    scene::Vec3 place, way;      // the way is a direction along the ground
    float speed, along, across;  // metres a second, and from its middle to its ends and sides
};
const std::vector<Mover>& Movers();

void Step(const scene::Vec3& viewer);        // the cars as they are in this frame
scene::Vec3 Wind(const scene::Vec3& place);  // metres in a second, along the ground
scene::Vec3 Wake(const scene::Vec3& place);  // of all cars that passed there
float Passed();                              // seconds from the frame before, 0 in a pause

}  // namespace street_air
