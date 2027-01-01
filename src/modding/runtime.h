#pragma once
#include <cstdint>
#include <string>

#include "modding/world.h"

// The mods that have scripts, as the game runs: starts those that are on, tells them what happens, and starts one again
// when its files are saved.
namespace modding {

inline bool g_enabled = true;  // whether scripts run at all

bool Any();      // a mod that is on has a script
bool Turning();  // on the thread the objects are for, once there may be some

// each turn of the game's main loop, on its thread
void Turn(World& world);

// an object ran into something, told to its mod in the next turn
void Collided(uint32_t object, bool person, uint32_t other, float speed);

}  // namespace modding
