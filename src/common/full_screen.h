#pragma once
#include <cstdint>

// F11 and Alt+Enter: the game fills the screen, or is in a window again.
namespace full_screen {

// a window's message: true for one of the two, which is then nobody else's
bool Asked(uint32_t msg, uintptr_t wp, intptr_t lp);
// Windows answers Alt+Enter with a beep unless this is taken too
bool Echo(uint32_t msg, uintptr_t wp);

void Toggle();  // the game's window; saves

}  // namespace full_screen
