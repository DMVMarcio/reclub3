#pragma once
#include <string>
#include <string_view>

// Letters of up to three bytes, which is all the game's movies and the port's texts have.
namespace utf8 {

std::u16string To16(std::string_view text);
std::string From(std::u16string_view text);

}  // namespace utf8
