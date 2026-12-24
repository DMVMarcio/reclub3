#pragma once
#include <imgui.h>

#include <array>

// Four corners of a flat rectangle as a camera sees it: upper left, lower left, upper right, lower right.
using Quad = std::array<ImVec2, 4>;

// where on the rectangle a point of the picture is, 0 to 1 across and down it
ImVec2 OnRectangle(const Quad& seen, ImVec2 point);
