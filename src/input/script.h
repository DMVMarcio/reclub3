#pragma once

namespace input {
struct Pad;
}

// Test runs without anyone at the controls: MC3_INPUT="12:start 14.5:a 20:right_trigger:5" presses a control of the
// controller at that many seconds after the first poll, for 0.15 seconds or the length given. "30:key_g" presses the
// key G, by the names in key_names.cpp, "30:look_400_-50:1" moves the mouse that far to the right and up, and
// "30:type_ABC" types that on a screen that asks for a text. "30:point_50_40" puts the pointer of the menus there, in
// hundredths of the window across and down, "30:click_50_40" clicks there and "30:back_50_40" with the right button;
// "30:wheel_-1" turns the wheel a notch towards the player.
// "menu+2:start" and "city+3:x" count from when the game first got to its front end and to driving, however long it
// took to load; a script with any of these leaves out the opening movies.
namespace script {

void Press(input::Pad& pad);  // what is held now
bool KeyDown(int vk);

enum Place { kStart, kMenu, kCity, kPlaces };
void Reached(Place place);  // the first call counts
bool StartsAtMenu();

}  // namespace script
