#pragma once
#include <cstdint>

#include "launcher/own_profiles.h"

// F8 in the game: the console's picture in place of the player's, to compare them, and back. The frame rate, the camera,
// the controls and the menus' ways stay. The settings file never gets the console's values from it.
namespace launcher::comparison {

bool On();
own_profiles::Values Players();  // while on, the player's settings, and what they have changed since in the menus
bool Message(uint32_t msg, uintptr_t wp, intptr_t lp);  // of the game's window; true takes it
void Step();  // on the game's thread between two frames, where the settings may change

}  // namespace launcher::comparison
