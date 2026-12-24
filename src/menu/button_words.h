#pragma once
#include <string>
#include <string_view>

// The game's texts with the controller's buttons in them: signs of its fonts, and names in words.
namespace button_words {

// the text with the names of the keys that press those controls; empty when it names none
std::u16string WithKeys(std::u16string_view text, bool brackets = true);
std::string WithKeys(std::string_view utf8, bool brackets = true);

}  // namespace button_words
