#pragma once
#include <string>

#include "gpu/state.h"

// The pictures and letters of the race's display, made for 480 lines: drawn larger, their edges stay smooth and sharp.
namespace display_shader {

bool Wanted(const gpu::State& state);  // for a draw
std::string Pixel(std::string hlsl);

}  // namespace display_shader
