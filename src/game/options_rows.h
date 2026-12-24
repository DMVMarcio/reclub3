#pragma once
#include <string>
#include <vector>

// What the port's screen in the game's Options menu shows and does (src/game/options_menu.cpp puts it on the screen).
namespace options_rows {

struct Row {
    std::u16string text;
    bool picked;  // answers to A; the others are stepped left and right
};

std::vector<Row> Rows();  // of the current page, the page's own first
void Pick(size_t row);
void Step(size_t row, int step);  // -1 or 1
bool Update();                    // each frame: true when the rows changed by themselves

}  // namespace options_rows
