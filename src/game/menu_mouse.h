#pragma once

namespace input {
struct Pad;
}

// The mouse in the game's own menus, on the buildings, in the pause menu and in the garage: what it points at is
// selected, a click picks it, the right button goes back and the wheel moves the selection.
namespace menu_mouse {

void Pad(input::Pad& pad);  // the first controller's: a click is a button of it

// For a screen that has something else than a list to point at, which asks once a frame
struct Pointer {
    float x, y;           // on the menu, 0 to 1 across and down
    bool moved, clicked;  // since it was last asked
    int wheel;            // notches, up is positive
};
Pointer Take();
void Press(const char* control);  // for the player
bool Pressing();                  // one of them is still down, or was a moment ago
float Width();                    // of what the menus are laid out on; they are 480 high

}  // namespace menu_mouse
