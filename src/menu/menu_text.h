#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

// The words of the port's menus, in the languages the game ships.
namespace menu_text {

// a label, page or value of the settings panel, a control or a key in the game's current language; numbers and names
// come back unchanged
std::u16string Translate(const std::string& panel_text);

// a language::Id in place of the game's, while there is no game to ask yet; 0 for the game's
void Use(uint32_t language);
size_t Column();  // of the language in use, in a row of texts (language::kColumns)

}  // namespace menu_text
