#pragma once
#include <imgui.h>

#include <vector>

// Where everything is on the controls screen, on a canvas fitted into what it is drawn on.
namespace controls_layout {

struct Box {
    const char* id;  // a control, or a stick by "left_stick" or "right_stick"
    char16_t sign;   // the button's in the menu font, 0 for none
    ImVec2 at;       // its upper left corner
    float width;
    std::vector<ImVec2> line;  // from the button to the box
};

struct Rect {
    ImVec2 from, to;
};

struct Layout {
    ImVec2 canvas;
    float text;     // the size of the texts, 1 on the window
    float caption;  // that of a box's first line, what its button does
    Rect title, device;
    ImVec2 art;  // the controller's middle
    float art_scale;
    float box_height;
    std::vector<Box> boxes;
    Rect parts;  // the rows of a stick's list
    ImVec2 prompts;
    float prompt_step;
};
const Layout& OnWindow();
const Layout& OnWall();  // the menus' wall in the main menu, nearly square

// the box to go to from one, -1 for the row of the device above them; dx or dy is -1 or 1. Itself if there is none
int Next(const Layout& layout, int box, int dx, int dy);

}  // namespace controls_layout
