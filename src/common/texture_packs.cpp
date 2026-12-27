#include "common/texture_packs.h"

#include <algorithm>
#include <cwchar>
#include <toml++/toml.hpp>
#include <utility>

#include "app/app.h"
#include "common/addon_folders.h"
#include "common/mods.h"
#include "common/paths.h"
#include "gpu/texturedumper.h"

namespace fs = std::filesystem;

namespace texture_packs {

namespace {

constexpr const char* kTable = "texture_packs";

std::vector<Pack> g_all;

fs::path RootOf(const addon_folders::Folder& folder) { return folder.path / "textures"; }
fs::path Own() { return RootOf(addon_folders::All()[0]); }

std::string FolderOf(const fs::path& path) {
    return paths::Same(path.parent_path(), Own()) ? paths::Utf8(path.filename()) : paths::Utf8(path);
}

// in a folder of add-ons whose drive is out: it stays in the list
bool Away(const Pack& pack) {
    return std::ranges::any_of(addon_folders::All(), [&](const addon_folders::Folder& f) {
        return !f.there && paths::Same(Of(pack).parent_path(), RootOf(f));
    });
}

void Describe(Pack& pack) {
    pack.name = paths::Utf8(pack.linked ? fs::path(NameOf(Of(pack))) : Of(pack).filename());
    const std::string plain = pack.name;
    pack.author = pack.version = pack.text = {};
    constexpr uintmax_t kMost = 64 * 1024;  // nobody describes a pack in more
    const fs::path file = Of(pack) / "pack.toml";
    std::error_code ec;
    if (const uintmax_t size = fs::file_size(file, ec); ec || size > kMost) return;
    try {
        const toml::table t = toml::parse_file(paths::Utf8(file));
        pack.name = t["name"].value_or(pack.name);
        pack.author = t["author"].value_or(std::string());
        pack.version = t["version"].value_or(std::string());
        pack.text = t["description"].value_or(std::string());
        if (pack.name.empty()) pack.name = plain;
    } catch (const toml::parse_error&) {
        // the pictures are as good without it
    }
}

}  // namespace

std::vector<Pack>& All() { return g_all; }
fs::path Into() { return RootOf(addon_folders::All()[addon_folders::Into()]); }
fs::path Of(const Pack& pack) { return Own() / paths::From(pack.folder); }  // a whole path stays as it is

std::wstring NameOf(const fs::path& folder) {
    auto dull = [](const std::wstring& name) {  // PCSX2: textures/<the disc's number>/replacements
        return !_wcsicmp(name.c_str(), L"replacements") || !_wcsicmp(name.c_str(), L"textures") ||
               !_wcsnicmp(name.c_str(), L"SLUS-", 5) || !_wcsnicmp(name.c_str(), L"SLES-", 5);
    };
    fs::path at = folder;
    while (dull(at.filename().wstring()) && at.parent_path().has_filename()) at = at.parent_path();
    return at.filename().wstring();
}

void Load(const void* settings) {
    g_all.clear();
    const toml::array* packs = (*static_cast<const toml::table*>(settings))[kTable].as_array();
    if (!packs) return;
    for (const toml::node& node : *packs)
        if (const toml::table* one = node.as_table()) {
            Pack pack{.folder = paths::Utf8(paths::From((*one)["folder"].value_or(std::string()))),
                      .on = (*one)["on"].value_or(true),
                      .linked = (*one)["linked"].value_or(false)};
            if (!pack.folder.empty()) g_all.push_back(std::move(pack));
        }
}

void Save(void* settings) {
    toml::array packs;
    for (const Pack& pack : g_all)
        packs.push_back(toml::table{{"folder", pack.folder}, {"on", pack.on}, {"linked", pack.linked}});
    static_cast<toml::table*>(settings)->insert_or_assign(kTable, packs);
}

void Look() {
    std::vector<std::string> there;
    std::error_code ec;
    addon_folders::Look();
    for (const addon_folders::Folder& folder : addon_folders::All())
        for (fs::directory_iterator it(RootOf(folder), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->is_directory(ec) && !it->path().filename().wstring().starts_with(L'.'))  // still being installed
                there.push_back(FolderOf(it->path()));
    std::erase_if(g_all, [&](Pack& pack) {
        pack.there = fs::is_directory(Of(pack), ec);
        return !pack.linked && std::ranges::find(there, pack.folder) == there.end() && !Away(pack);
    });
    std::ranges::sort(there);
    size_t fresh = 0;
    for (const std::string& name : there)
        if (std::ranges::find(g_all, name, &Pack::folder) == g_all.end())
            g_all.insert(g_all.begin() + ptrdiff_t(fresh++), Pack{.folder = name});
    for (Pack& pack : g_all) Describe(pack);
}

std::string Link(const fs::path& folder) {
    Look();
    const auto same = [&](const Pack& pack) { return paths::Same(Of(pack), folder); };
    if (auto found = std::ranges::find_if(g_all, same); found != g_all.end()) return found->folder;
    g_all.insert(g_all.begin(), Pack{.folder = paths::Utf8(folder), .linked = true});
    Describe(g_all.front());
    return g_all.front().folder;
}

void Apply() {
    std::vector<fs::path> folders = mods::EnabledTextureFolders();
    for (const Pack& pack : g_all)
        if (pack.on && pack.there) folders.push_back(Of(pack));
    gpu::texturedumper::SetPacks(std::move(folders));
}

void Changed() {
    app::Save();
    Apply();
}

}  // namespace texture_packs
