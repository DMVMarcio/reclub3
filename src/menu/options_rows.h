#pragma once
#include <string>
#include <vector>

// PC Options, the port's screen in the game's Options menu: what it shows and does (src/game/options_menu.cpp puts it
// on the screen). A first page leads to the others.
namespace options_rows {

struct Row {
    std::u16string text;
    bool picked;  // answers to A; the others are stepped left and right
};

void Open();  // on its first page
std::u16string Title();
std::vector<Row> Rows();
bool Stale();  // what they said last changed by itself

enum class Then { Stay, NewPage, Controls };  // Controls: the caller opens that screen
Then Pick(size_t row);
void Step(size_t row, int step);  // -1 or 1
bool Back();                      // to the first page; false when it is there, and the game goes back itself
size_t Selected();                // the row to start on after a new page or Back

}  // namespace options_rows
