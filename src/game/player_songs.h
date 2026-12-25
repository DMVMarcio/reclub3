#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

#include "common/music/library.h"

// The player's songs as the game counts them: the station's number, then the song's.
namespace player_songs {

const std::vector<music_library::Playing>& Stations();  // as they were when the game started
const std::filesystem::path* Song(uint32_t station, uint32_t index);
void WriteNotice(uint32_t to, uint32_t chars, const std::filesystem::path& song);  // UTF-16, into guest memory

}  // namespace player_songs
