#pragma once
#include "input/controls.h"
#include "menu/controls_view.h"
#include "menu/quad.h"

// The port's screen for the controls: a picture of the controller with a box for each of its buttons, for a real
// controller or for the keyboard and mouse. It covers the game's own controller screen, which waits under it.
namespace controls_screen {

using controls_view::Actions;

enum class Place {
    Window,  // over the whole picture
    Wall,    // in the scene, where the main menu is written
};

void Open(const Actions& actions, Place place);
void Leave();   // the game's screen has closed: nothing to cover any more
bool Covers();  // from Open until Leave, or until the player asks for the game's own list of presets

void Pad(input::Pad& pad);  // the first controller's; the game gets none of it while this is open
void Draw();                // each frame, on ImGui

// the guest thread's part: it draws the wall
bool OnWall();
void DrawOnWall(ImDrawList* list, ImVec2 size);
void PlaceOnWall(const Quad& seen, float edge);  // where the wall is in the window; edge: what it leaves out, of 1

}  // namespace controls_screen
