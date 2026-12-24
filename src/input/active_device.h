#pragma once

namespace input {
struct Pad;
}

// What the player is playing with, for what the screen calls the controls: the device pressed last.
namespace active_device {

void Seen(const input::Pad& controller, bool key_pressed);  // each poll of the first controller, before any binding
bool Keyboard();  // until something is pressed, whether no controller is connected. Any thread

}  // namespace active_device
