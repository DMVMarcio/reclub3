#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "game/scene.h"
#include "xdk/hle.h"

// The cars of the race, the player's and the rivals', as the game is about to draw them.
namespace race_cars {

struct Car {
    uint32_t drawing, model;
    std::array<scene::Vec3, 3> axes;  // across, up, and along, which points to the rear
    scene::Vec3 place;
    scene::Vec3 low, high;  // corners of its box in those axes; it begins above the wheels
};

struct Wheel {
    std::array<scene::Vec3, 3> axes;  // as the car's, but for the steering: it does not turn as it rolls
    scene::Vec3 place;
    float radius, width;
    float spin;  // radians in a second about the first axis, less than 0 as the car goes forward
};

std::vector<Car> List();
// dents and scratches all of a car, as [drawing - 4] has it: each part keeps half of what it is given
void Hurt(X86Context& ctx, uint32_t car, float dent, float scratch);
// the one of `cars` that a camera there follows, or none
const Car* Followed(const std::vector<Car>& cars, const scene::Vec3& viewer);
std::vector<Wheel> Wheels(const Car& car);
std::vector<scene::Vec3> Pipes(const Car& car);  // where its exhausts end, in the world

}  // namespace race_cars
