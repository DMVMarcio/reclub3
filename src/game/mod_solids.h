#pragma once
#include "modding/world.h"

// What the solid objects of mods do to the cars and the people they meet, and these to them.
namespace mod_solids {

void Step(modding::World& world, float seconds);
void Forget();

}  // namespace mod_solids
