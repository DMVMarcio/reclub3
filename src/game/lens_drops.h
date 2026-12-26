#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

// In rain some drops land on the lens: they bend what is behind them, stand for a while or run down, and at speed the
// wind drives them off to the sides.
namespace lens_drops {

struct Water {
    float amount;   // 0 to 1; 0 is a dry lens
    float seconds;  // of play
    float wind;     // 0 standing to 1 at speed
    float blown;    // how far the wind has driven them, in no unit
};

// game thread
bool Wanted();
Water Of(const scene::Camera& camera);  // once a view and frame

// render thread
void Draw(gpu::RenderContext& context, gpu::TargetBase& picture, const int32_t place[4], const Water& water);

}  // namespace lens_drops
