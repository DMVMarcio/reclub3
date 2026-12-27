#pragma once
#include <cstdint>

namespace input {
struct Pad;
}

// Native-styled in-Garage Camber & Wheel Spacing tab (integrated into the Garage header bar with a wheel icon).
namespace stance_panel {

bool Open();
bool Message(uint32_t msg, uintptr_t wp);
void Pad(input::Pad& pad);
void Draw();

}  // namespace stance_panel
