#pragma once
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

// The player's mods, a folder each in mods: files that stand for the game's own, which stay as they are, and pictures
// that stand for its textures. Of two mods with the same file, the first in the list goes before.
namespace mods {

// what a mod holds, told by the names of its files
struct Contents {
    bool files = false;          // of the game's Xbox version
    std::filesystem::path root;  // the folder in it that stands for the disc
    bool textures = false;
    std::filesystem::path pictures;   // the folder in it that has them
    uint32_t ps2_models = 0;          // files of the PlayStation 2 version, which ps2/convert.h makes the Xbox's
    bool ps2_texts = false;           // its tables of texts, see mod_texts.h
    std::set<std::string> ps2_files;  // the endings of others of that version, of no use here
    bool scripts = false;             // scripts/main.lua, for src/modding
    bool memory = false;              // and its mod.toml asks for the console's memory
    std::filesystem::path around;     // folders around the whole mod, as an archive unpacked by hand has

    bool Any() const { return files || textures || ps2_models || ps2_texts || scripts; }
};
Contents Judge(const std::vector<std::filesystem::path>& files);  // by their paths in the mod
// folders around a whole mod, as archives have, that are no part of it
std::filesystem::path Wrapping(const std::vector<std::filesystem::path>& files);

struct Mod {
    std::string folder;  // UTF-8: its name in mods, or its path when linked
    bool on = true;
    bool linked = false;  // used from where it is, as only the settings can tell: never deleted
    bool there = true;
    std::string name, author, version, text;  // its mod.toml's, the name else the folder's
    uint32_t count = 0;                       // of files
    uint64_t bytes = 0;
    Contents has;
    std::filesystem::path converted;  // where its files are, made the Xbox's; empty for none
    uint32_t failed = 0;              // files that could not be
};

std::vector<Mod>& All();
std::filesystem::path Into();  // where new ones are put
std::filesystem::path Of(const Mod& mod);

void Load(const void* settings);  // toml::table
void Save(void* settings);
void Look();       // at the folder: new ones go first, those gone leave the list; converts what is not converted yet
void Apply();      // the list to the game and the renderer
void JoinTexts();  // those of the mods that are on, once the game's disc is there and before the game reads its own
void Changed();    // the list was changed: keeps it and applies it
uint32_t Convert(const std::filesystem::path& folder);  // a mod's files; how many could not be
void Forget(const Mod& mod);                            // what was made out of it

std::vector<std::filesystem::path> TextureFolders();  // of those that are on, by their order

}  // namespace mods
