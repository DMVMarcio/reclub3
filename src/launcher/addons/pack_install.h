#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

// Takes in texture packs on a thread of its own, one after another. A copy of a folder or a .zip goes into a folder of
// add-ons: only the pictures of this game, the description, the cover and the texts. Or a folder is used where it is,
// after a look at whether it is one.
namespace launcher::pack_install {

enum class Phase { Idle, Reading, Copying, Done, Failed };
enum class Fault { None, Unreadable, NoPictures, NoRoom, Write };
struct State {
    Phase phase = Phase::Idle;
    Fault fault = Fault::None;
    std::string name;              // of what is being installed
    uint64_t done = 0, whole = 0;  // bytes
};

enum class Way { Copy, Link };
struct Came {
    std::filesystem::path folder;  // empty: none has
    Way way = Way::Copy;
};

void CleanUp();  // what a run that ended in the middle of one left
void Add(const std::filesystem::path& from, Way way);
void Cancel();
void Dismiss();  // of what went wrong
State Now();
bool Busy();
Came TakeInstalled();  // the first that has come since the last call

}  // namespace launcher::pack_install
