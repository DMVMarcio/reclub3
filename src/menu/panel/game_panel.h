#pragma once
#include <cstdint>

namespace input {
struct Pad;
}

// The panel over the game, on F10 or LB+RB in a menu: the room of the players, every option of the port as in the
// launcher, and tools for tests.
namespace game_panel {

void LoadFonts();  // into ImGui's, before its texture is made
void Draw();       // each frame, what the room has to tell included

bool Taking();  // it has the keyboard, the mouse and the controller
void Pad(input::Pad& pad, bool in_menu);
bool Message(uint32_t msg, uintptr_t wp, intptr_t lp);  // of the game's window; true takes it

}  // namespace game_panel
