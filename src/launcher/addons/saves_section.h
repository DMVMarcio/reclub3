#pragma once
#include <imgui.h>

#include <filesystem>

// The saves: the packs they are in, the one the game uses, and saves in and out of them.
namespace launcher::saves_section {

void Draw(ImVec2 from, ImVec2 size);
bool Take(const std::filesystem::path& dropped);  // a new pack with the saves in it

}  // namespace launcher::saves_section
