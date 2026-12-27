#pragma once
#include <cstdint>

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
// took to load; a script with any of these leaves out the opening movies. It also hurries through the menus until the
// city is there: each frame is one of the console's, as fast as they come, and the script's clock goes by them. A load
// takes few frames, so a press does not come before what it is meant for. MC3_HURRY=0 turns that off.
namespace script {

void Press(input::Pad& pad);  // what is held now
bool KeyDown(int vk);

enum Place { kStart, kMenu, kCity, kPlaces };
void Reached(Place place);  // the first call counts
bool StartsAtMenu();
double InCity();  // seconds since the city was reached, below 0 before that

// "@41:start" presses Start whenever the menu's screen 41 is in front, "@7:dpad_down,dpad_down,a" one after another. They
// wait for the screen to be there and begin again if it stays, until the city is reached; the log names each screen.
void Screen(uint32_t id);  // the one in front, each frame

bool Hurries();             // now
void Frame(float seconds);  // of the game's time, while it hurries

}  // namespace script
