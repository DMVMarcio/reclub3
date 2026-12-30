#pragma once
#include "game/scene.h"
#include "game/view.h"
#include "gpu/render_hooks.h"

// Light found with few samples a pixel in each frame, gathered over the last ones. Alone each frame's is blotches that
// stand still on the picture, and so seem to crawl over walls and the road as the camera goes.
namespace steady_light {

// from places the camera sees now to those it saw in the last frame, for the shaders: see STEADY_HLSL
struct Past {
    float was[3][4];
    float was_wide, was_high;
    float frame;   // to look elsewhere in each
    float frames;  // to gather, 1 when the last one showed something else
};

// game thread, once for each view and frame
Past Of(const scene::Camera& camera);

// what is kept, by who asks
struct Kept {
    gpu::Picture *light = nullptr, *faces = nullptr, *fresh = nullptr;
};

// render thread: `found` and `faces` (see BOUNCE_HLSL) are of half the picture's size, whose view `fitted` is. Null when
// it could not
gpu::Picture* Gather(gpu::RenderContext& context, Kept& kept, const view::View& fitted, const Past& past,
                     gpu::Picture& faces, gpu::Picture& found);

}  // namespace steady_light

// another of the ways of view.h's Turn and Begin for each frame
#define STEADY_HLSL \
    R"(
float Other(float way, float frame) { return frac(way + frame * 0.618034); }
)"
