#pragma once
#include <string>
#include <vector>

// The names of the keys and of the mouse's buttons in the settings file's [keyboard] table.
namespace keyboard {

struct KeyName {
    std::string name;
    int vk;
};

const std::vector<KeyName>& KeyNames();    // every key that can be bound
int KeyCode(const std::string& name);      // its virtual key, 0 for none
char16_t Symbol(const std::string& name);  // what a punctuation key types on this keyboard, 0 for any other key

}  // namespace keyboard
