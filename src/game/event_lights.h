#pragma once
#include <vector>

#include "game/light_sources.h"

// The lights of what happens on the road: nitro and flames, sparks, the neon under cars and the police's light bars.
namespace event_lights {

bool Wanted();
// those since the last call
void Add(std::vector<light_sources::Light>& out);
// a light bar's lamp, as its glow is offered: false for what else the game draws in the same way
bool IsLightBar();
light_sources::Light LightBar(const scene::Vec3& place, const scene::Vec3& direction, const scene::Vec3& colour);

}  // namespace event_lights
