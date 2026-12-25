#pragma once
#include <cstdint>
#include <span>
#include <vector>

// The game's letters drawn finer than its pages of them have them. Their edges say how much of each pixel a letter
// covers, which is enough to find where the edge runs through it: the shape stays the game's own, in every language.
namespace fine_letters {

inline bool g_on = true;  // the setting, for the game's own texts

// A page as the renderer has it, BGRA in rows without gaps
struct Page {
    std::span<const uint8_t> pixels;
    int w, h;
};

// told by its opacities, of which the game's pages of letters have 16; the ones behind them, all black, are soft
// on purpose and do not count
bool IsLetters(const Page& page);

// the page this many times as large, ARGB
std::vector<uint32_t> Redraw(const Page& page, int finer);

}  // namespace fine_letters
