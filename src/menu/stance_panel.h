#pragma once
#include <cstdint>

namespace input {
struct Pad;
}

// Native Funilaria -> Rodas -> Cambagem & Espacamento UI.
// Triggered directly from the injected native WheelUpgradesNames item inside the Garage's Wheels submenu.
namespace stance_panel {

bool Open();
void SetNativeSlotFocused(bool focused);
bool NativeSlotFocused();
bool Message(uint32_t msg, uintptr_t wp);
void Pad(input::Pad& pad);
void Draw();

}  // namespace stance_panel
