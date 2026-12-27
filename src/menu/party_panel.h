#pragma once

#include <cstdint>

namespace input {
struct Pad;
}

namespace party_panel {

void Init();
void LoadFonts();
void DrawOverlay();
void Pad(input::Pad& pad);
bool Message(uint32_t msg, uintptr_t wp);
bool Open();

}  // namespace party_panel
