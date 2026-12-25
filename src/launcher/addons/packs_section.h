#pragma once
#include <imgui.h>

#include <filesystem>

// The texture packs: which are on, which goes before which, and new ones from a .zip or a folder.
namespace launcher::packs_section {

void Draw(ImVec2 from, ImVec2 size);
bool Take(const std::filesystem::path& dropped);  // starts to install it, or asks how
void Stop();                                      // its picture goes with the window

}  // namespace launcher::packs_section
