#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"
#include "xdk/hle.h"

// Lightning in rain, which lights the clouds and the street.
namespace lightning {

struct Strike {
    scene::Vec3 place = {};  // of the world, where it leaves the clouds
    float flash = 0;         // how bright it is now, 0 to 1
    float seed = 0;          // of its way down
    float seen = 0;          // 1 when it comes down in sight, 0 for one inside the clouds
};
constexpr scene::Vec3 kColour = {0.72f, 0.80f, 1.0f};

const Strike& Now();

bool Wanted();
// the game's thread, once a view and before its sky is drawn
void Step(const scene::Camera& camera);
// after the city and its cars: the flash on them
void Send(const scene::Camera& camera);
// renderer thread, for scene::kFlash
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace lightning
