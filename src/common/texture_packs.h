#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The texture packs of the player: a folder each in textures, in every folder of add-ons, and others used from where
// they are. Of two that have a picture for the same texture, the first in the list goes before; one put into
// textures\replacement by hand goes before them all.
namespace texture_packs {

struct Pack {
    std::string folder;  // UTF-8: its name for one beside the exe, else its path
    bool on = true;
    bool linked = false;                      // not in a folder of add-ons: the player's own, never deleted
    bool there = true;                        // false while its drive is out
    std::string name, author, version, text;  // its pack.toml's, the name else the folder's
};

std::vector<Pack>& All();
std::filesystem::path Into();  // where new ones are put
std::filesystem::path Of(const Pack& pack);
std::wstring NameOf(const std::filesystem::path& folder);  // of one from elsewhere: emulators' folders have dull names

void Load(const void* settings);  // toml::table
void Save(void* settings);
void Look();                                            // at the folders: new ones go first, those gone leave the list
std::string Link(const std::filesystem::path& folder);  // uses it from there, first in the list; its Pack::folder
void Apply();                                           // the list to the renderer
void Changed();                                         // the list was changed: keeps it and applies it

}  // namespace texture_packs
