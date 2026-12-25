#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "game/scene.h"

// The cars of the race, the player's and the rivals', as the game is about to draw them.
namespace race_cars {

struct Car {
    uint32_t drawing, model;
    std::array<scene::Vec3, 3> axes;  // across, up, and along, which points to the rear
    scene::Vec3 place;
    scene::Vec3 low, high;  // corners of its box in those axes; it begins above the wheels
};

std::vector<Car> List();
void NextFrame();  // before anything of a frame is drawn

}  // namespace race_cars
