#pragma once
#include <cstdint>

// Live wheel stance (camber & track spacing) overlay shown inside the Garage (toggleable with F7 or click).
namespace stance_panel {

bool Open();
bool Message(uint32_t msg, uintptr_t wp);
void Draw();

}  // namespace stance_panel
