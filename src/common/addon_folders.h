#pragma once
#include <filesystem>
#include <vector>

// Where the player keeps what they add to the game: addons beside the exe, and folders of their own, on other drives
// if they like. In each of them every kind has a folder: textures for the packs, music for the player's songs.
namespace addon_folders {

struct Folder {
    std::filesystem::path path;
    bool there = true;  // false while its drive is out
};

const std::vector<Folder>& All();      // the one beside the exe first
size_t Into();                         // where new ones are put, of All()
void SetInto(size_t at);               // keeps it
bool Add(std::filesystem::path path);  // false when it cannot be made ready
void Remove(size_t at);                // from the list alone
void Look();                           // which are there

void Load(const void* settings);  // toml::table
void Save(void* settings);

}  // namespace addon_folders
