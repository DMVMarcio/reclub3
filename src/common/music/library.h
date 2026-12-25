#pragma once
#include <filesystem>
#include <set>
#include <string>
#include <vector>

// The player's own music, in stations: each folder in music, in every folder of add-ons, the songs beside them as one
// more, and folders used from where they are. The game offers each as it did the soundtracks that the console's owners
// copied to its disk, beside its own kinds of music.
namespace music_library {

struct Station {
    std::string folder;  // UTF-8: its name for one beside the exe, "." for the music folder itself, else its path
    bool on = true;
    bool linked = false;                       // not in a folder of add-ons: the player's own, never deleted
    bool there = true;                         // false while its drive is out
    std::string name;                          // UTF-8
    std::vector<std::filesystem::path> songs;  // from its folder, in order
    std::set<std::string> left_out;            // of them, by the same path in UTF-8
};

inline bool g_mixed = true;  // the setting: they also play among the game's own songs, when it plays every kind

std::vector<Station>& All();
std::filesystem::path Into();  // where new ones are put
std::filesystem::path Of(const Station& station);
bool Loose(const Station& station);  // the songs beside the folders

void Load(const void* settings);  // toml::table
void Save(void* settings);
void Look();                                            // at the folders
std::string Link(const std::filesystem::path& folder);  // uses it from there; its Station::folder

// what the game offers: stations that are on, with the songs to play
struct Playing {
    std::string name;
    std::vector<std::filesystem::path> songs;
};
std::vector<Playing> ToPlay();

}  // namespace music_library
