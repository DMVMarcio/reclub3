#pragma once
#include <string>

// What a key or a controller's button is called on the screen, in the game's language and with its font's signs.
namespace button_label {

std::u16string Key(const std::string& name);         // by its name in input/key_names.cpp
std::u16string Controller(const std::string& name);  // by its name in input/controls.h

}  // namespace button_label
