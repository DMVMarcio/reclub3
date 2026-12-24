#pragma once
#include <string>

// The words of the port's menus, in the languages the game ships.
namespace menu_text {

// a label, page or value of the settings panel, a control or a key in the game's current language; numbers and names
// come back unchanged
std::u16string Translate(const std::string& panel_text);

}  // namespace menu_text
