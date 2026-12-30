#pragma once
#include <vector>

#include "game/scene.h"
#include "game/view.h"
#include "kernel/kernel.h"

// The lights around the camera: street lamps and signs, the lamps of the traffic and of the race's cars.
namespace light_sources {

struct Light {
    scene::Vec3 place;
    float reach;  // metres
    scene::Vec3 colour;
    float city;  // share the city takes, whose textures already have some lamps' light in them
    scene::Vec3 direction;
    float cone;    // cosine of its edge around the direction, kAllAround when it has none
    float ground;  // share the ground takes, on which the game lights the player's headlights itself
    float core;    // metres over which it stays strong
    float casts;   // how dark the shadow is of what stands in its way, 0 to 1, or kThrough or kLow
    float follow;  // metres of that way, from the lit place, in which it is looked for
};
constexpr float kThrough = -1;  // rays are not asked either
constexpr float kLow = -2;      // the same, and it stays by the road: smoke, mist and rain do not take it
constexpr float kAllAround = -2;
constexpr float kTube = -3;  // all around too, from a tube that lies along the direction, as on the garage's ceiling

bool IsHeadlight(const Light& light);

// those around the view just drawn, behind the camera too; forgets what the game has offered since the last call
std::vector<Light> Take(X86Context& ctx, const scene::Camera& camera);
// of them, the ones that matter most to the picture
std::vector<Light> Seen(const scene::Camera& camera, std::vector<Light> all);

// its place and direction as the camera sees them: right, up and back
Light SeenBy(const scene::Camera& camera, Light light);
// the same for the render thread
void Put(const scene::Camera& camera, Light light, std::vector<float>& out);
// the pixels such a light can reach, inside `rect`; false when none
bool Bounds(const view::View& view, const Light& light, int32_t rect[4]);

}  // namespace light_sources
