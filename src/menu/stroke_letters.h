#pragma once
#include <string_view>
#include <vector>

#include "menu/shapes.h"

// Letters of a few strokes for the names on a controller's buttons, sharp at any size: on the drawing of one and on the
// pictures of its buttons.
namespace stroke_letters {

// the strokes' middles, y down, of a text this high around a point. Of the alphabet it has what buttons carry
std::vector<shapes::Line> Lines(std::string_view text, shapes::Point middle, float height);
float Width(std::string_view text);  // of a height of 1

}  // namespace stroke_letters
