#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

// Copies songs, or the songs of a folder, into the folder of add-ons on a thread of its own, one after another. Or a
// folder is used where it is, after a look at whether it has any.
namespace launcher::music_install {

enum class Fault { None, NoSongs, NoRoom, Write };
struct State {
    Fault fault = Fault::None;
    std::string name;              // of what is being copied
    uint64_t done = 0, whole = 0;  // bytes
};

struct Came {
    std::filesystem::path folder;  // empty: none has
    bool linked = false;
};

void CleanUp();  // what a run that ended in the middle of one left
void Add(const std::filesystem::path& from, bool link);
bool Holds(const std::filesystem::path& folder);  // songs, in what a quick look shows
void Cancel();
void Dismiss();  // of what went wrong
State Now();
bool Busy();
Came TakeInstalled();  // the first that has come since the last call

}  // namespace launcher::music_install
