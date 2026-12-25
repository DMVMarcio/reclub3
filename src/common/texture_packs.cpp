#include "common/texture_packs.h"

#include <algorithm>
#include <toml++/toml.hpp>
#include <utility>

#include "app/app.h"
#include "gpu/texturedumper.h"

namespace fs = std::filesystem;

namespace texture_packs {

namespace {

constexpr const char* kTable = "texture_packs";

std::vector<Pack> g_all;

std::string Utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

void Describe(Pack& pack) {
    pack.name = pack.folder;
    pack.author = pack.version = pack.text = {};
    constexpr uintmax_t kMost = 64 * 1024;  // nobody describes a pack in more
    const fs::path file = Of(pack) / "pack.toml";
    std::error_code ec;
    if (const uintmax_t size = fs::file_size(file, ec); ec || size > kMost) return;
    try {
        const toml::table t = toml::parse_file(Utf8(file));
        pack.name = t["name"].value_or(pack.name);
        pack.author = t["author"].value_or(std::string());
        pack.version = t["version"].value_or(std::string());
        pack.text = t["description"].value_or(std::string());
        if (pack.name.empty()) pack.name = pack.folder;
    } catch (const toml::parse_error&) {
        // the pictures are as good without it
    }
}

}  // namespace

std::vector<Pack>& All() { return g_all; }
fs::path Root() { return app::ExeDir() / "addons" / "textures"; }
fs::path Of(const Pack& pack) { return Root() / fs::path(std::u8string(pack.folder.begin(), pack.folder.end())); }

void Load(const void* settings) {
    g_all.clear();
    const toml::array* packs = (*static_cast<const toml::table*>(settings))[kTable].as_array();
    if (!packs) return;
    for (const toml::node& node : *packs)
        if (const toml::table* one = node.as_table()) {
            Pack pack{.folder = (*one)["folder"].value_or(std::string()), .on = (*one)["on"].value_or(true)};
            if (!pack.folder.empty()) g_all.push_back(std::move(pack));
        }
}

void Save(void* settings) {
    toml::array packs;
    for (const Pack& pack : g_all) packs.push_back(toml::table{{"folder", pack.folder}, {"on", pack.on}});
    static_cast<toml::table*>(settings)->insert_or_assign(kTable, packs);
}

void Look() {
    std::vector<std::string> there;
    std::error_code ec;
    for (fs::directory_iterator it(Root(), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string name = Utf8(it->path().filename());
        if (it->is_directory(ec) && !name.starts_with('.')) there.push_back(name);  // a dot: still being installed
    }
    std::erase_if(g_all, [&](const Pack& pack) { return std::ranges::find(there, pack.folder) == there.end(); });
    std::ranges::sort(there);
    size_t fresh = 0;
    for (const std::string& name : there)
        if (std::ranges::find(g_all, name, &Pack::folder) == g_all.end())
            g_all.insert(g_all.begin() + ptrdiff_t(fresh++), Pack{.folder = name});
    for (Pack& pack : g_all) Describe(pack);
}

void Apply() {
    std::vector<fs::path> folders;
    for (const Pack& pack : g_all)
        if (pack.on) folders.push_back(Of(pack));
    gpu::texturedumper::SetPacks(std::move(folders));
}

void Changed() {
    app::Save();
    Apply();
}

}  // namespace texture_packs
