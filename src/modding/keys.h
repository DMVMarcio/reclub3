#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace input {
struct Pad;
}

// The keys, the mouse and the controller for the scripts of mods, and the controller as they would have the game see it.
namespace modding::keys {

struct Press {
    std::string name;  // by key_names.h
    bool down;
};
struct Mouse {
    float x = 0, y = 0;  // in screen.h's units
    int wheel = 0;       // notches since the last turn
};

void Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp, bool taken);  // window thread; taken by a panel
std::vector<Press> Take();                                                        // since the last time
bool Down(const std::string& name);
Mouse TakeMouse();

// The controller, whatever the player holds: its controls by the names in controls.h, 0 to 1, sticks -1 to 1
void Apply(input::Pad& pad);             // as the game reads it
float Control(const std::string& name);  // what the player does
// for this turn of the game
void Begin();
void Hold(bool held);                             // the game sees nothing of what the player does, but for Start
bool Push(const std::string& name, float value);  // false for an unknown one

}  // namespace modding::keys
