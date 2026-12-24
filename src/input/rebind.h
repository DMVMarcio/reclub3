#pragma once
#include <cstddef>

namespace input {
struct Pad;
}

// Waits for the next key or button pressed and binds it to a control. Any thread may call these.
namespace rebind {

enum class Device { Controller, Keyboard };

void Start(Device device, size_t control);
bool Active();
bool Listening(Device device, size_t control);

// Each poll of the first controller, as the controller sends it. True while the game must get no input. Escape gives
// up, and so does a button of the controller while a key is awaited.
bool Poll(const input::Pad& pad);

}  // namespace rebind
