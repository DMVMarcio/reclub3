#pragma once
#include <imgui.h>

#include <filesystem>

// The mods: which are on, which goes before which, and new ones from a .zip or a folder.
namespace launcher::mods_section {

void Draw(ImVec2 from, ImVec2 size);
bool Take(const std::filesystem::path& dropped);  // starts to install it; not one that only has pictures

}  // namespace launcher::mods_section
