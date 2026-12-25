#pragma once
#include <cstdint>
#include <vector>

#include "menu/planes.h"
#include "xdk/hle.h"

// Where each letter is on the pages of the game's fonts. On many they touch: drawn anew as one picture (font_pages.h), a
// letter would run into the next, and be cut off straight where its own box ends.
namespace letter_boxes {

void AddFont(uint32_t font);  // of the texts, once it is loaded

// the game's own drawing of a movie's letter, 0x66CA0, with room for its soft edge while they are drawn anew
void DrawMovieLetter(X86Context& ctx, uint8_t* base);

std::vector<planes::Box> Of(uint32_t data);  // on the page with its pixels there, none for one unknown

}  // namespace letter_boxes
