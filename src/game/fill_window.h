#pragma once
#include <cstdint>

// The picture takes the whole window while it shows the city, also after the window is resized.
namespace fill_window {

// render thread
void Shown(const float* values, uint32_t count);  // the shape a frame was drawn for (scene::kShape)
void EndFrame();                                  // a frame is about to be shown

}  // namespace fill_window
