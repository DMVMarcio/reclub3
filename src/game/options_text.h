#pragma once
#include <string>

// The words of the port's rows in the game's Options menu, in the languages the game ships.
namespace options_text {

// a label, page or value of the settings panel, a control or a key in the game's current language; numbers and names
// come back unchanged
std::u16string Translate(const std::string& panel_text);

}  // namespace options_text
