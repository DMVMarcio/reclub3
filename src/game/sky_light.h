#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// The light of the sun and the moon on the city and in its air, with the shadows of its buildings.
namespace sky_light {

bool Wanted();       // on what the picture shows
bool WantedInAir();  // as beams between the buildings
bool Any();

void Send(const scene::Camera& camera);  // game thread

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
// adds what the air sends to `air`, half the size of the picture (light_beams.cpp), in the view last drawn
void AddAir(gpu::RenderContext& context, const gpu::TargetBase& picture, gpu::Picture* depth, gpu::Picture& air);
void Reset();

}  // namespace sky_light

// How much of its light the air sends to the camera, by the cosine between the way looked and the way to the light: most
// goes on the way it came. The rest is more than in real air, or a beam would go out as the camera turns from the light
#define SENT_ON_HLSL \
    R"(
float SentOn(float facing) { return 0.21 / pow(1.25 - facing, 1.5) + 0.30; }
)"
