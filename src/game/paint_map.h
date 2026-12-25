#pragma once
#include "gpu/render_hooks.h"

// Softens the picture that cars reflect once the game has made it (src/game/scene.cpp sends it).
namespace paint_map {

bool Wanted();
void Send();                                                      // game thread, with that picture as the target
void Draw(gpu::RenderContext& context, const gpu::State& state);  // render thread
void Reset();

}  // namespace paint_map
