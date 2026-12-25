#include "common/addon_folders.h"

#include <algorithm>
#include <string>
#include <toml++/toml.hpp>
#include <utility>

#include "app/app.h"
#include "common/paths.h"

namespace fs = std::filesystem;

namespace addon_folders {

namespace {

constexpr const char *kFolders = "addon_folders", *kInto = "addons_into";

std::vector<Folder> g_all;
size_t g_into = 0;

void Begin() {
    if (g_all.empty()) g_all.push_back({app::ExeDir() / "addons"});
}

}  // namespace

const std::vector<Folder>& All() {
    Begin();
    return g_all;
}

// with its drive out they go beside the exe
size_t Into() { return g_into < All().size() && g_all[g_into].there ? g_into : 0; }

void SetInto(size_t at) {
    g_into = at;
    app::Save();
}

bool Add(fs::path path) {
    Begin();
    std::error_code ec;
    if (std::ranges::any_of(g_all, [&](const Folder& f) { return paths::Same(f.path, path); })) return true;
    for (const char* kind : {"textures", "music"})
        if (fs::create_directories(path / kind, ec); ec) return false;
    g_all.push_back({std::move(path)});
    app::Save();
    return true;
}

void Remove(size_t at) {
    if (!at || at >= All().size()) return;
    g_all.erase(g_all.begin() + ptrdiff_t(at));
    if (g_into == at) g_into = 0;
    if (g_into > at) g_into--;
    app::Save();
}

void Look() {
    Begin();
    std::error_code ec;
    for (size_t i = 1; i < g_all.size(); i++) g_all[i].there = fs::is_directory(g_all[i].path, ec);
}

void Load(const void* settings) {
    const toml::table& table = *static_cast<const toml::table*>(settings);
    g_all.clear();
    Begin();
    if (const toml::array* folders = table[kFolders].as_array())
        for (const toml::node& node : *folders)
            if (const std::string path = node.value_or(std::string()); !path.empty())
                g_all.push_back({paths::From(path)});
    g_into = size_t(std::clamp<int64_t>(table[kInto].value_or(int64_t(0)), 0, int64_t(g_all.size()) - 1));
    Look();
}

void Save(void* settings) {
    toml::array folders;
    for (size_t i = 1; i < All().size(); i++) folders.push_back(paths::Utf8(g_all[i].path));
    toml::table& table = *static_cast<toml::table*>(settings);
    table.insert_or_assign(kFolders, folders);
    table.insert_or_assign(kInto, int64_t(g_into));
}

}  // namespace addon_folders
