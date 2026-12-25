#pragma once
#include <filesystem>
#include <string>

// The player's music in the game's own words: what its fonts can write.
namespace song_notice {

// "Title", and by whom on a second line, as the game announces its own songs
std::u16string Of(const std::filesystem::path& song);

std::u16string Station(const std::string& name);  // for the options' list of music, from UTF-8

}  // namespace song_notice
