#pragma once
#include <cstdint>

#include "gpu/render_hooks.h"

// AMD FidelityFX Super Resolution 1: one picture enlarged along its edges and sharpened, on any graphics card.
namespace fsr1 {

struct Rect {
    int32_t left, top, right, bottom;
};

// render thread; false when it could not
bool Draw(gpu::RenderContext& context, gpu::Picture& from, const Rect& part, gpu::TargetBase& to, const Rect& place);
void Reset();

}  // namespace fsr1
