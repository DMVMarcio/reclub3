#pragma once
#include <string_view>

// The Portuguese of the game's texts. The game's own are never distributed, so each translation goes with a code
// computed from the text it replaces: tools/translation.py writes portuguese.inc from the player's archive.
namespace translation {

// null: the text stays as it is, a name or one without a translation
const char16_t* Find(std::u16string_view english);

}  // namespace translation
