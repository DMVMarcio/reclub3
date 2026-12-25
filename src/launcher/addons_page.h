#pragma once
#include <imgui.h>

// What the player adds to the game, a section for each kind.
namespace launcher::addons_page {

void Draw(ImVec2 from, ImVec2 size);
bool Take();  // what was dropped on the window; true when there was something for a section

}  // namespace launcher::addons_page
