#pragma once
#include <imgui.h>

// The controls, on the same picture of the controller as the game's own screen for them (src/menu/controls_view.h).
namespace launcher::controls_page {

void Draw(ImVec2 from, ImVec2 size);
bool Back();  // closes the list of a stick; false when none is open

}  // namespace launcher::controls_page
