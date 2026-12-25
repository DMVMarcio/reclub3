#pragma once
#include <cstdint>
#include <span>
#include <string_view>

// The letters of Portuguese that the menus' font, smallspace, lacks: Â Ã Ê Õ ã õ. Each takes the place of a letter that
// Portuguese does without, whose own accent gives way to one put together from the font's pixels.
namespace accents {

inline constexpr std::string_view kFont = "smallspace";

struct Letter {
    char16_t was, now;
};
std::span<const Letter> Letters();

// a text for the font with those letters: the replaced ones lose their accent
char16_t Plain(char16_t c);

// One of the font's pages, 128 by 128, in the order of its file: palette indices of 4 bits, the low half first, or 8,
// or whole colors.
struct Page {
    uint8_t* pixels;
    int width, height, bits;
};

// puts the letters into the page called this (without folders or extension); any other stays
void Compose(std::string_view name, const Page& page);

}  // namespace accents
