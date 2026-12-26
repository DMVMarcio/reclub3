#pragma once
#include <vector>

#include "game/scene.h"

// Steam that rises from the ground here and there in the streets, for puffs.cpp to draw.
namespace steam {

struct Cloud {
    scene::Vec3 place, going;  // metres, and in a second
    float strength, life;      // seconds it lasts
    float age;                 // of them
    int own;                   // tells its curls from the others'
};
float Half(const Cloud& cloud);      // of its width, which grows
float Strength(const Cloud& cloud);  // at its age

bool Wanted();
// `street_air` having been told of this frame's cars
void Step(const scene::Vec3& viewer);
const std::vector<Cloud>& All();
const std::vector<scene::Vec3>& Covers();  // the manholes it comes out of, those near enough

}  // namespace steam
