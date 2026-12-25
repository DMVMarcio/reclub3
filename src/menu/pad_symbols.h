#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

#include "menu/shapes.h"

// The signs of PlayStation controllers, by the console's control in their place (input/controls.h): a is the cross, b the
// circle, x the square, y the triangle; start and back too.
namespace pad_symbols {

// lines from -1 to 1 with y down, 1 being the edge of the button
const std::vector<shapes::Line>& Strokes(std::string_view id);
uint32_t Color(std::string_view id);  // RGB

}  // namespace pad_symbols
