#pragma once
#include <imgui.h>

#include <vector>

// Where everything is on the controls screen, on a canvas of 1280x720 fitted into the window.
namespace controls_layout {

constexpr ImVec2 kCanvas{1280, 720};
constexpr ImVec2 kArt{640, 338};
constexpr float kArtScale = 1.6f;
constexpr float kBoxHeight = 46;

struct Box {
    const char* id;  // a control, or a stick by "left_stick" or "right_stick"
    char16_t sign;   // the button's in the menu font, 0 for none
    ImVec2 at;       // its upper left corner
    float width;
    std::vector<ImVec2> line;  // from the button to the box
};
const std::vector<Box>& Boxes();

// the box to go to from one, -1 for the row of the device above them; dx or dy is -1 or 1. Itself if there is none
int Next(int box, int dx, int dy);

}  // namespace controls_layout
