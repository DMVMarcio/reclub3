#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

// Puts a texture pack, a folder or a .zip, into addons\textures, on a thread of its own. Of what is in it only the
// pictures, its description, its cover and its texts are taken; one after another when several are asked for.
namespace launcher::pack_install {

enum class Phase { Idle, Reading, Copying, Done, Failed };
enum class Fault { None, Unreadable, NoPictures, NoRoom, Write };
struct State {
    Phase phase = Phase::Idle;
    Fault fault = Fault::None;
    std::string name;              // of what is being installed
    uint64_t done = 0, whole = 0;  // bytes
};

void CleanUp();  // what a run that ended in the middle of one left
void Add(const std::filesystem::path& from);
void Cancel();
void Dismiss();  // of what went wrong
State Now();
bool Busy();
std::string TakeInstalled();  // the folder of one that has come since the last call

}  // namespace launcher::pack_install
