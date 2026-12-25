#pragma once
#include <filesystem>
#include <string>
#include <vector>

// Who made a song and what it is called: from the tags in its file (ID3, Vorbis comments, RIFF's list), else from the
// file's name.
namespace song_tags {

struct Tags {
    std::wstring title, artist;  // the artist may be empty, the title never is
};

Tags Read(const std::filesystem::path& file);
Tags FromName(const std::filesystem::path& file);

// the same read on a thread of its own and kept: false, with the file's name, until then
bool Get(const std::filesystem::path& file, Tags& out);
void ReadAhead(const std::vector<std::filesystem::path>& files);

}  // namespace song_tags
