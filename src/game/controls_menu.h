#pragma once
#include "xdk/hle.h"

// The game's side of the controls screen (src/menu/controls_screen.cpp).
namespace controls_menu {

void Open(X86Context& ctx);  // from another of the game's screens
bool InView();               // from then until the player is back on that one

}  // namespace controls_menu
