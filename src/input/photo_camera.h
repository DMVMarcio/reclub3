#pragma once
#include <cstdint>

namespace input {
struct Pad;
}

// The keys of the camera that flies off for pictures (src/game/free_camera.cpp): F7 lets it go and takes it back, H
// hides the race's display meanwhile.
namespace photo_camera {

bool Message(uint32_t msg, uintptr_t wp, intptr_t lp);  // of the game's window; true takes it
void Pad(input::Pad& pad);                              // the car gets nothing while the camera is out

}  // namespace photo_camera
