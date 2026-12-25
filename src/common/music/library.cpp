#include "common/music/library.h"

#include <algorithm>
#include <random>
#include <toml++/toml.hpp>
#include <utility>

#include "common/addon_folders.h"
#include "common/language.h"
#include "common/music/song_file.h"
#include "common/paths.h"

namespace fs = std::filesystem;

namespace music_library {

namespace {

constexpr const char *kTable = "music", *kHere = ".";
constexpr size_t kMostSongs = 500;     // of a station, as on the console: the game keeps a name for each in its memory
constexpr size_t kMostFound = 20'000;  // in a folder, someone's whole drive perhaps

std::vector<Station> g_all;

fs::path RootOf(const addon_folders::Folder& folder) { return folder.path / "music"; }
fs::path Own() { return RootOf(addon_folders::All()[0]); }

std::string FolderOf(const fs::path& path) {
    if (paths::Same(path, Own())) return kHere;
    return paths::Same(path.parent_path(), Own()) ? paths::Utf8(path.filename()) : paths::Utf8(path);
}

bool IsRoot(const fs::path& path) {
    return std::ranges::any_of(addon_folders::All(),
                               [&](const addon_folders::Folder& f) { return paths::Same(path, RootOf(f)); });
}

const char* LooseName() {
    switch (language::g_setting) {
        case language::Spanish:
            return "Mis canciones";
        case language::French:
            return "Mes morceaux";
        case language::German:
            return "Meine Songs";
        case language::Italian:
            return "I miei brani";
        case language::Portuguese:
            return "Minhas m\xC3\xBAsicas";
        default:
            return "My songs";
    }
}

// in a folder of add-ons whose drive is out: it stays in the list
bool Away(const Station& station) {
    const fs::path at = Of(station);
    return std::ranges::any_of(addon_folders::All(), [&](const addon_folders::Folder& f) {
        return !f.there && (paths::Same(at, RootOf(f)) || paths::Same(at.parent_path(), RootOf(f)));
    });
}

template <class Walk>
void Songs(const fs::path& folder, std::vector<fs::path>& out) {
    std::error_code ec;
    size_t seen = 0;
    constexpr auto kSkip = fs::directory_options::skip_permission_denied;
    for (Walk it(folder, kSkip, ec); !ec && it != Walk() && seen < kMostFound; it.increment(ec), seen++) {
        std::error_code file;
        if (song_file::IsSong(it->path()) && it->is_regular_file(file))
            out.push_back(it->path().lexically_relative(folder));
    }
    std::ranges::sort(out);
}

void Fill(Station& station) {
    const fs::path at = Of(station);
    const bool loose = Loose(station);
    std::error_code ec;
    station.there = fs::is_directory(at, ec);
    station.name = loose ? LooseName() : paths::Utf8(at.has_filename() ? at.filename() : at);
    station.songs.clear();
    if (!station.there) return;
    if (loose)
        Songs<fs::directory_iterator>(at, station.songs);
    else
        Songs<fs::recursive_directory_iterator>(at, station.songs);
}

}  // namespace

std::vector<Station>& All() { return g_all; }
fs::path Into() { return RootOf(addon_folders::All()[addon_folders::Into()]); }

fs::path Of(const Station& station) {
    return station.folder == kHere ? Own() : Own() / paths::From(station.folder);  // a whole path stays as it is
}

bool Loose(const Station& station) { return !station.linked && IsRoot(Of(station)); }

void Load(const void* settings) {
    g_all.clear();
    const toml::array* stations = (*static_cast<const toml::table*>(settings))[kTable].as_array();
    if (!stations) return;
    for (const toml::node& node : *stations) {
        const toml::table* one = node.as_table();
        if (!one) continue;
        Station station{.folder = paths::Utf8(paths::From((*one)["folder"].value_or(std::string()))),
                        .on = (*one)["on"].value_or(true),
                        .linked = (*one)["linked"].value_or(false)};
        if (const toml::array* out = (*one)["left_out"].as_array())
            for (const toml::node& song : *out) station.left_out.insert(song.value_or(std::string()));
        if (!station.folder.empty()) g_all.push_back(std::move(station));
    }
}

void Save(void* settings) {
    toml::array stations;
    for (const Station& station : g_all) {
        toml::table one{{"folder", station.folder}, {"on", station.on}, {"linked", station.linked}};
        if (!station.left_out.empty()) {
            toml::array out;
            for (const std::string& song : station.left_out) out.push_back(song);
            one.insert("left_out", std::move(out));
        }
        stations.push_back(std::move(one));
    }
    static_cast<toml::table*>(settings)->insert_or_assign(kTable, std::move(stations));
}

void Look() {
    std::vector<std::string> there;
    std::error_code ec;
    addon_folders::Look();
    for (const addon_folders::Folder& folder : addon_folders::All()) {
        there.push_back(FolderOf(RootOf(folder)));
        for (fs::directory_iterator it(RootOf(folder), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->is_directory(ec) && !it->path().filename().wstring().starts_with(L'.'))  // still being copied
                there.push_back(FolderOf(it->path()));
    }
    for (const std::string& name : there)
        if (std::ranges::find(g_all, name, &Station::folder) == g_all.end()) g_all.push_back(Station{.folder = name});
    for (Station& station : g_all) Fill(station);
    std::erase_if(g_all, [](const Station& s) { return !s.linked && s.songs.empty() && !Away(s); });
    // the loose songs first, then by name
    std::ranges::stable_sort(g_all, [](const Station& a, const Station& b) {
        if (Loose(a) != Loose(b)) return Loose(a);
        return _wcsicmp(paths::From(a.name).c_str(), paths::From(b.name).c_str()) < 0;
    });
}

std::string Link(const fs::path& folder) {
    Look();
    const auto same = [&](const Station& station) { return paths::Same(Of(station), folder); };
    if (auto found = std::ranges::find_if(g_all, same); found != g_all.end()) return found->folder;
    const std::string name = paths::Utf8(folder);
    g_all.push_back(Station{.folder = name, .linked = true});
    Look();
    return name;
}

std::vector<Playing> ToPlay() {
    std::vector<Playing> out;
    for (const Station& station : g_all) {
        if (!station.on || !station.there) continue;
        Playing playing{station.name, {}};
        for (const fs::path& song : station.songs)
            if (!station.left_out.contains(paths::Utf8(song))) playing.songs.push_back(Of(station) / song);
        if (playing.songs.size() > kMostSongs) {  // others at every start
            std::ranges::shuffle(playing.songs, std::mt19937(std::random_device()()));
            playing.songs.resize(kMostSongs);
            std::ranges::sort(playing.songs);
        }
        if (!playing.songs.empty()) out.push_back(std::move(playing));
    }
    return out;
}

}  // namespace music_library
