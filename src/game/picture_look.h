#pragma once
#include <cstdint>

#include "gpu/render_hooks.h"

// The city's picture finished: its brightest parts glow, colour and contrast take a style, and what is brighter than
// the screen can be comes back to it.
namespace picture_look {

// game thread
bool Wanted();  // any of it
bool Glows();   // in place of the console's glow

// render thread: the picture as it is to be shown, its alpha kept; null when it could not. `part` is the view's, left,
// top, right and bottom
gpu::Picture* Finish(gpu::RenderContext& context, gpu::Picture& scene, const int32_t part[4]);
void Reset();

}  // namespace picture_look
