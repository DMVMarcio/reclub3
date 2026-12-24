#pragma once
#include <array>
#include <string>

#include "input/controls.h"

// The port's screen for the controls: a picture of the controller with a box for each of its buttons, for a real
// controller or for the keyboard and mouse. Drawn over the game, which waits in the menu it was opened from.
namespace controls_screen {

using Actions = std::array<std::u16string, controls::kCount>;  // what each control does in the game, may be empty

enum class From {
    Options,  // the port's own menu, which stays as it was
    Presets,  // the game's controller screen, left together with this one
};

void Open(const Actions& actions, From from);
bool IsOpen();
bool PresetsAsked();  // true once after the player leaves for the game's own list of presets

void Pad(input::Pad& pad);  // the first controller's; the game gets none of it while this is open
void Draw();                // each frame, on ImGui

}  // namespace controls_screen
