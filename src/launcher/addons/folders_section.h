#pragma once
#include <imgui.h>

// The folders that hold what the player adds: which there are, and where new ones are put.
namespace launcher::folders_section {

void Draw(ImVec2 from, ImVec2 size);
int Changes();  // of the list, or of which are there, since the start

}  // namespace launcher::folders_section
