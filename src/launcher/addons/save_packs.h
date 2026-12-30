#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The player's saves, in packs: one is the game's hard disk, the others are folders of save_packs with the same inside
// (E/UDATA/<title>/<save>), and the game starts with the one in use. What is deleted or replaced goes to the recycle bin.
namespace launcher::save_packs {

struct Save {
    std::string id;    // its folder's name
    std::string name;  // the profile's, as the game shows it
    uint64_t bytes = 0;
    std::string modified;  // YYYY-MM-DD HH:MM
};

struct Pack {
    std::string id;  // UTF-8: its folder's name, empty for the game's hard disk
    std::vector<Save> saves;
    uint64_t bytes = 0;
};

enum class Fault { None, NoSaves, Write };
struct Result {
    Fault fault = Fault::None;
    int saves = 0, replaced = 0;
};

std::vector<Pack> List();
std::filesystem::path Of(const std::string& pack);
std::string InUse();
void Use(const std::string& pack);
std::string Create(const std::string& name, bool copy);  // with the saves in use, or empty; its id, empty on failure
bool Remove(const std::string& pack);

bool Holds(const std::filesystem::path& from);  // saves of this game, in a folder or a .zip
Result Import(const std::filesystem::path& from, const std::string& pack);
Result ImportPack(const std::filesystem::path& from, std::string& created);
bool Export(const std::string& pack, const std::string& save, const std::filesystem::path& zip);  // no save: all
Result Copy(const std::string& pack, const std::string& save, const std::string& to);
bool Remove(const std::string& pack, const std::string& save);
void CleanUp();  // what a run that ended in the middle of an import left

}  // namespace launcher::save_packs
