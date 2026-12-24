#pragma once
#include "menu/controls_screen.h"
#include "xdk/hle.h"

// The game's side of the controls screen (src/menu/controls_screen.cpp).
namespace controls_menu {

void Open(X86Context& ctx, controls_screen::From from);
void ShowPresets();    // the next time the game's controller screen opens, it stays in view
bool PresetsInView();  // from then until that screen has closed

}  // namespace controls_menu
