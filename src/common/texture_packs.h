#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The texture packs the player installed, a folder each under addons\textures beside the exe. Of two that have a
// picture for the same texture, the first in the list goes before; one put into textures\replacement by hand goes
// before them all.
namespace texture_packs {

struct Pack {
    std::string folder;  // its name, UTF-8
    bool on = true;
    std::string name, author, version, text;  // its pack.toml's, the name else the folder's
};

std::vector<Pack>& All();
std::filesystem::path Root();
std::filesystem::path Of(const Pack& pack);

void Load(const void* settings);  // toml::table
void Save(void* settings);
void Look();     // at the folders: new ones go first, those gone leave the list
void Apply();    // the list to the renderer
void Changed();  // the list was changed: keeps it and applies it

}  // namespace texture_packs
