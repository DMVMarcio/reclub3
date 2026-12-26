#pragma once
#include <vector>

#include "game/scene.h"

// The smoke that wheels leave behind them, for puffs.cpp to draw. The game only tells which wheel smokes.
namespace tyre_smoke {

struct Cloud {
    scene::Vec3 place, going;  // metres, and in a second
    scene::Vec3 colour;
    float strength;
    float life;       // seconds it lasts
    float age = 0;    // of them
    int own = 0;      // tells its curls from the others'
    float grows = 1;  // how large it becomes, for its kind
};
float Half(const Cloud& cloud);      // of its width, which grows
float Strength(const Cloud& cloud);  // at its age

// a puff the game made; false when no car of the race is by it
bool Hear(const scene::Vec3& place, const scene::Vec3& colour, float strength);
// `passed` seconds on, with what the wheels heard of since then have left
void Step(float passed, const scene::Vec3& viewer);
void Clear();
const std::vector<Cloud>& All();

}  // namespace tyre_smoke
