#pragma once
#include <imgui.h>

#include <filesystem>

// The player's own music: the folders it is in, which of them and of their songs play, and new ones.
namespace launcher::music_section {

void Draw(ImVec2 from, ImVec2 size);
bool Take(const std::filesystem::path& dropped);  // copies a song, or asks what to do with a folder of them
void Stop();

}  // namespace launcher::music_section
