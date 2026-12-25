#pragma once
#include "gpu/shaders.h"

// The pictures and letters of the race's display, made for 480 lines: drawn larger, their edges stay smooth and sharp.
namespace display_shader {

const gpu::ShaderHooks* Hooks();

}  // namespace display_shader
