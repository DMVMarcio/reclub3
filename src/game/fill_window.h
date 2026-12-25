#pragma once
#include <cstdint>

// The picture takes the whole window while it shows the city, also after the window is resized.
namespace fill_window {

// the game's thread: a pixel's width for its height, as the game set it at its start, in the frame being drawn, and the
// one cameras get from now on
float OwnPixel();
float Pixel();
void SetPixel(float shape);

// render thread
void Shown(const float* values, uint32_t count);  // the shape a frame was drawn for (scene::kShape)
void EndFrame();                                  // a frame is about to be shown

}  // namespace fill_window
