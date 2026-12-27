#pragma once
#include <vector>

#include "game/scene.h"
#include "xdk/hle.h"

// Every lamp of the city that shines far, wherever the camera is: the game keeps them all, and draws those near it.
namespace far_lamps {

struct Lamp {
    scene::Vec3 place, colour;
    float size;  // of its glow, as the game has it
};
// once a view: goes over a part of the city, so that what it returns is complete after some seconds
const std::vector<std::vector<Lamp>>& Step(X86Context& ctx);

}  // namespace far_lamps
