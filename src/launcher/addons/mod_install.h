#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

// Copies mods from folders and .zip files into the folder of mods, on a thread of its own, one after another.
namespace launcher::mod_install {

enum class Fault { None, Unreadable, Nothing, NoRoom, Write };
struct State {
    Fault fault = Fault::None;
    std::string name;              // of what is being installed
    uint64_t done = 0, whole = 0;  // bytes
};

bool Holds(const std::filesystem::path& from);  // files of the game: more than the pictures a texture pack has
void CleanUp();                                 // what a run that ended in the middle of one left
void Add(const std::filesystem::path& from);
void Cancel();
void Dismiss();  // of what went wrong
State Now();
bool Busy();
std::filesystem::path TakeInstalled();  // the first that has come since the last call; empty: none has

}  // namespace launcher::mod_install
