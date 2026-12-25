#pragma once
#include <cstdint>

namespace input {
struct Pad;
}

// What turns the camera: each controller's right stick, keys bound to it included, and the mouse.
namespace look {

struct Turn {
    float right = 0, up = 0;
};

// the game's thread
void Seen(int port, const input::Pad& pad);  // as the game is about to get it
Turn Stick(int port);                        // -1 to 1, nothing for a stick at rest
Turn TakeMouse();                            // its way since the last call, in the mouse's own counts
void HoldPointer();                          // each frame the mouse turns the camera; let go soon after the last call
void Move(float right, float up);            // as if the mouse had, for test runs

// the window's, on its thread
void Start(void* window);
void Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp);

}  // namespace look
