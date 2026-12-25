#pragma once
#include <imgui.h>

// The folders that hold what the player adds: which there are, and where new ones are put.
namespace launcher::folders_section {

void Draw(ImVec2 from, ImVec2 size);
bool TakeChanged();  // true once after the list changed

}  // namespace launcher::folders_section
