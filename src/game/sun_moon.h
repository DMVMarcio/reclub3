#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// The sun or the moon, whichever is up: a disc in the sky, and where it stands.
namespace sun_moon {

struct Body {
    scene::Vec3 way;     // towards it, in the world
    scene::Vec3 lights;  // and where its light comes from, never as low as the sun may be seen
    scene::Vec3 colour;  // of its light, the brightest part 1
    float light;         // how much of it comes through the weather
    bool moon;
};

// game thread
Body Now();
bool Wanted();
void Send(const scene::Camera& camera);

// render thread, once the sky's clouds are drawn
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace sun_moon
