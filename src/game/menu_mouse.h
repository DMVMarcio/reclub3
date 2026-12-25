#pragma once

namespace input {
struct Pad;
}

// The mouse in the game's own menus, on the buildings, in the pause menu and in the garage: what it points at is
// selected, a click picks it, the right button goes back and the wheel moves the selection.
namespace menu_mouse {

void Pad(input::Pad& pad);  // the first controller's: a click is a button of it

}  // namespace menu_mouse
