#pragma once
#include <cstdint>
#include <vector>

#include "menu/planes.h"

// The game's small pictures, its icons, arrows and frames, drawn finer than they are kept. Unlike a letter, one has
// shades: an edge is made sharp only between the colours on its two sides, and what is soft stays so.
namespace fine_pictures {

inline bool g_on = true;  // the setting

// this many times as large, ARGB
std::vector<uint32_t> Redraw(const planes::Page& page, int finer);

}  // namespace fine_pictures
