#pragma once
#include <cstdint>
#include <string>
#include <vector>

// A key of the keyboard, or a button of the mouse, as a small picture: a light cap with what is written on it.
namespace key_cap {

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;  // ARGB
};

// by its name in input/key_names.cpp, over the whole picture. A square one has the sign or the short word real keys
// carry, a wide one the key's name in the game's language
Picture Draw(const std::string& key, int w, int h);

// the width a cap of this height needs for the key's name
int WidthOf(const std::string& key, int h);

}  // namespace key_cap
