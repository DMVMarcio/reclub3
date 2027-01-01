#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// What mods draw over the picture, in units of which it is 720 high. A script makes the list on the game's thread, once a
// frame; the window draws the last whole one.
namespace modding::screen {

struct Mark {
    enum What : uint8_t { kText, kBox, kLine, kRound } what = kText;
    bool filled = true;
    float x = 0, y = 0, w = 0, h = 0;  // of a line its other end, of a round one its radius in w
    float size = 24;                   // of letters, or how thick a line is
    float align = 0;                   // 0 left, 0.5 middle, 1 right
    uint32_t colour = 0xFFFFFFFF;      // ABGR, as ImGui's
    std::string text;
};

void Begin();
void Add(Mark mark);
void End();
void Clear();

// a word to whoever makes a mod, such as what is wrong with a script: stays for some seconds
void Tell(const std::string& text);

float Width();                                         // of the picture in those units
float TextWidth(const std::string& text, float size);  // of the last picture's letters

void LoadFont(std::span<const unsigned char> letters);  // a TrueType font, before the atlas is made; it has to stay
void Draw();                                            // on ImGui, each of the window's frames

}  // namespace modding::screen
