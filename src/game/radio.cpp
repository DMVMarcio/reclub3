// The game's radio: its list of all kinds of music takes the player's songs in as well.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <string_view>
#include <utility>

#include "game/menus.h"
#include "game/player_songs.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kLists = 0x20;  // of the radio: a playlist of each kind of music, then one of every kind
constexpr uint32_t kEvery = 5;
constexpr uint32_t kNames = 0x18;           // of a playlist: an array of strings
constexpr uint32_t kAddName = 0x5F500;      // thiscall(characters, length | capacity << 16) on it, which frees them
constexpr uint32_t kAllocate = 0x1B3B90;    // cdecl(bytes)
constexpr uint32_t kPlayingName = 0x1BD10;  // thiscall(buffer, bytes) on the radio; al: something plays

// the name of a song of the console's soundtracks, which the game hands to XACT as it is
constexpr const char* kDirect = "Direct:";
constexpr size_t kMostMixed = 1000;  // names in the game's memory, on top of its own hundred

void AddName(X86Context& ctx, uint32_t names, uint32_t station, uint32_t song) {
    char name[32];
    const int size = std::snprintf(name, sizeof(name), "%s%05u:%05u", kDirect, station, song);
    const uint32_t text = CallGuest(ctx, kAllocate, {uint32_t(sizeof(name))});
    if (!text) return;
    std::memcpy(HostPtr(text), name, sizeof(name));
    menus::ThisCall(ctx, kAddName, names, {text, uint32_t(size) | uint32_t(sizeof(name)) << 16});
}

}  // namespace

// the playlists of the city about to be entered, thiscall() on the radio. The names go in afterwards: it asks the sound
// banks for every one it reads
X86_EXTERN_FUNC(__imp__sub_0001C270);
X86_FUNC(sub_0001C270) {
    const uint32_t radio = ctx.ecx;
    __imp__sub_0001C270(ctx, base);
    if (!music_library::g_mixed || player_songs::Stations().empty()) return;
    std::vector<std::pair<uint32_t, uint32_t>> songs;
    for (uint32_t station = 0; station < player_songs::Stations().size(); station++)
        for (uint32_t song = 0; player_songs::Song(station, song); song++) songs.emplace_back(station, song);
    if (songs.size() > kMostMixed) {
        std::ranges::shuffle(songs, std::mt19937(std::random_device()()));
        songs.resize(kMostMixed);
    }
    const uint32_t result = ctx.eax, every = R32(R32(radio + kLists) + kEvery * 4);
    for (const auto& [station, song] : songs) AddName(ctx, every + kNames, station, song);
    ctx.eax = result;
}

// the title of the song that plays, thiscall(UTF-16 buffer, its characters) on the radio; al: it has one. Only lists of
// the player's soundtracks do, the game's own songs have theirs in its texts
X86_EXTERN_FUNC(__imp__sub_0001BD90);
X86_FUNC(sub_0001BD90) {
    const uint32_t radio = ctx.ecx, to = R32(ctx.esp + 4), chars = R32(ctx.esp + 8);
    __imp__sub_0001BD90(ctx, base);
    if (ctx.eax & 0xFF || player_songs::Stations().empty()) return;
    if (!(menus::ThisCall(ctx, kPlayingName, radio, {to, chars}) & 0xFF)) {
        ctx.eax = 0;
        return;
    }
    uint32_t station = 0, song = 0;
    const std::string name = ReadCString(to, chars);
    const bool ours = std::sscanf(name.c_str(), "Direct:%u:%u", &station, &song) == 2;
    const std::filesystem::path* file = ours ? player_songs::Song(station, song) : nullptr;
    if (file) player_songs::WriteNotice(to, chars, *file);
    ctx.eax = file != nullptr;
}
