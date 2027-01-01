#include "common/mods.h"

#include <toml++/toml.hpp>

#include <algorithm>
#include <array>
#include <cwctype>
#include <fstream>
#include <set>
#include <string_view>

#include "app/app.h"
#include "common/paths.h"
#include "common/mod_texts.h"
#include "common/ps2/convert.h"
#include "common/texture_packs.h"
#include "core/log.h"
#include "kernel/kernel.h"

namespace fs = std::filesystem;

namespace mods {

namespace {

// the folders of the disc, and the endings of files that only the Xbox version has
constexpr std::array<std::wstring_view, 16> kDiscFolders = {
    L"resources", L"audio", L"flash",   L"media",     L"video", L"anim", L"tune",  L"city",
    L"vehicle",   L"fonts", L"texture", L"texture_x", L"model", L"ped",  L"rider", L"cutscene"};
constexpr std::array<std::wstring_view, 15> kXbox = {L".xbpf", L".xbpmap", L".xbck", L".xsb",  L".xwb",
                                                     L".dat",  L".bik",    L".csv",  L".tune", L".race",
                                                     L".veh",  L".cfg",    L".xml",  L".skel", L".anim"};
// what scripts use lies in these, and is no texture of the game
constexpr std::array<std::wstring_view, 4> kOwnFolders = {L"scripts", L"models", L"sounds", L"images"};
constexpr std::array<std::wstring_view, 6> kPs2 = {L".pck", L".bnk", L".pnach", L".elf", L".irx", L".vag"};
constexpr std::wstring_view kSoundList = L".td";  // beside a bank of sounds, on both
constexpr std::array<std::wstring_view, 3> kPictureFolders = {L"textures", L"replacements", L"replacement"};
constexpr std::wstring_view kPs2Model = L".mesh.pck", kAssets = L"assets";
constexpr const wchar_t* kConverted = L".converted";  // in mods, beside them
constexpr const wchar_t* kJoined = L".joined";        // there: made out of all that are on

std::vector<Mod> g_all;
bool g_joined = false;

std::wstring Lower(const fs::path& path) {
    std::wstring text = path.wstring();
    std::ranges::transform(text, text.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return text;
}

template <size_t N>
bool In(const std::array<std::wstring_view, N>& all, const std::wstring& one) {
    return std::ranges::find(all, one) != all.end();
}

bool Known(const std::wstring& folder) {
    return folder == kAssets || In(kDiscFolders, folder) || In(kPictureFolders, folder) || In(kOwnFolders, folder);
}

// those of a folder's files, and how many bytes they have
std::vector<fs::path> Files(const fs::path& root, uint64_t& bytes) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code no;
        const std::wstring name = Lower(it->path().filename());
        if (it->is_directory(no) && name.starts_with(L'.')) {
            it.disable_recursion_pending();
        } else if (it->is_regular_file(no)) {
            out.push_back(it->path().lexically_relative(root));
            bytes += it->file_size(no);
        }
    }
    return out;
}

fs::path Converted(const fs::path& folder) { return Into() / kConverted / folder.filename(); }

uint32_t Convert(const fs::path& folder, const fs::path& around) {
    return ps2::ConvertFolder(folder / around, Converted(folder)).failed;
}

void Read(Mod& mod) {
    const fs::path root = Of(mod);
    std::error_code ec;
    Mod fresh{.folder = mod.folder, .on = mod.on, .linked = mod.linked, .there = fs::is_directory(root, ec)};
    fresh.name = paths::Utf8(root.filename());
    if (fresh.there) {
        bool memory = false;
        if (std::ifstream file(root / L"mod.toml"); file) try {
                const toml::table about = toml::parse(file);
                fresh.name = about["name"].value_or(fresh.name);
                fresh.author = about["author"].value_or(fresh.author);
                fresh.version = about["version"].value_or(fresh.version);
                fresh.text = about["description"].value_or(fresh.text);
                memory = about["memory"].value_or(false);
            } catch (const toml::parse_error& e) {
                LOGW("mods: %s has a mod.toml that cannot be read: %s", mod.folder.c_str(),
                     std::string(e.description()).c_str());
            }
        std::vector<fs::path> files = Files(root, fresh.bytes);
        fresh.count = uint32_t(files.size());
        const fs::path around = Wrapping(files);  // one unpacked by hand may still have it
        if (!around.empty())
            for (fs::path& file : files) file = file.lexically_relative(around);
        fresh.has = Judge(files);
        fresh.has.around = around;
        fresh.has.memory = memory;
        fresh.has.root = around / fresh.has.root;
        fresh.has.pictures = around / fresh.has.pictures;
        if (fresh.has.ps2_models) {
            fresh.failed = Convert(root, around);
            if (fresh.failed < fresh.has.ps2_models) fresh.converted = Converted(root);
        }
    }
    mod = std::move(fresh);
}

}  // namespace

fs::path Wrapping(const std::vector<fs::path>& files) {
    fs::path out;
    for (;;) {
        std::set<std::wstring> folders;
        fs::path next;
        for (const fs::path& file : files) {
            const fs::path rel = out.empty() ? file : file.lexically_relative(out);
            // a file beside the folder, or a car's folder of models: this is the mod
            if (!rel.has_parent_path()) return out;
            if (!rel.parent_path().has_parent_path() && Lower(rel).ends_with(kPs2Model)) return out;
            next = *rel.begin();
            folders.insert(Lower(next));
        }
        if (folders.size() != 1 || Known(*folders.begin())) return out;
        out /= next;
    }
}

Contents Judge(const std::vector<fs::path>& files) {
    Contents out;
    bool loose = false;  // pictures in no folder of theirs
    for (const fs::path& file : files) {
        const std::wstring first = file.has_parent_path() ? Lower(*file.begin()) : L"";
        const std::wstring name = Lower(file.filename()), ending = Lower(file.extension());
        if (first == kAssets) out.root = *file.begin();
        if (In(kOwnFolders, first)) {
            out.scripts |= first == kOwnFolders[0] && name == L"main.lua" && !file.parent_path().has_parent_path();
            continue;
        }
        if (ending == L".png" || ending == L".dds") {
            if (In(kPictureFolders, first)) {
                out.textures = true;
                out.pictures = *file.begin();
            } else if (first != kAssets && !In(kDiscFolders, first) && name != L"cover.png") {
                loose = true;
            }
        } else if (ps2::Convertible(file)) {
            out.ps2_models++;
        } else if (mod_texts::IsTable(file)) {
            out.ps2_texts = true;
        } else if (In(kPs2, ending)) {
            out.ps2_files.insert(paths::Utf8(ending));
        } else if (ending == kSoundList) {
            continue;
        } else if (In(kXbox, ending) || ((first == kAssets || In(kDiscFolders, first)) && ending != L".txt")) {
            out.files = true;
        }
    }
    if (!out.textures && loose) out.textures = true;  // from the mod's own folder on
    return out;
}

std::vector<Mod>& All() { return g_all; }

fs::path Into() { return app::ExeDir() / L"mods"; }

fs::path Of(const Mod& mod) { return mod.linked ? paths::From(mod.folder) : Into() / paths::From(mod.folder); }

void Load(const void* settings) {
    g_all.clear();
    const auto* list = (*static_cast<const toml::table*>(settings))["mods"].as_array();
    if (!list) return;
    for (const toml::node& node : *list) {
        const toml::table* t = node.as_table();
        if (!t) continue;
        Mod mod{.folder = (*t)["folder"].value_or(std::string{}),
                .on = (*t)["on"].value_or(true),
                .linked = (*t)["linked"].value_or(false)};
        if (!mod.folder.empty()) g_all.push_back(std::move(mod));
    }
}

void Save(void* settings) {
    toml::array list;
    for (const Mod& mod : g_all) {
        toml::table t{{"folder", mod.folder}, {"on", mod.on}};
        if (mod.linked) t.insert("linked", true);
        list.push_back(std::move(t));
    }
    static_cast<toml::table*>(settings)->insert_or_assign("mods", std::move(list));
}

void Look() {
    std::ranges::for_each(g_all, Read);
    std::erase_if(g_all, [](const Mod& mod) { return !mod.linked && !mod.there; });
    std::vector<Mod> added;
    std::error_code ec;
    for (fs::directory_iterator it(Into(), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code no;
        const std::wstring name = Lower(it->path().filename());
        if (!it->is_directory(no) || name.starts_with(L'.')) continue;
        if (std::ranges::any_of(g_all, [&](const Mod& m) { return !m.linked && Lower(paths::From(m.folder)) == name; }))
            continue;
        Mod mod{.folder = paths::Utf8(it->path().filename())};
        Read(mod);
        added.push_back(std::move(mod));
    }
    g_all.insert(g_all.begin(), added.begin(), added.end());
}

std::vector<fs::path> TextureFolders() {
    std::vector<fs::path> out;
    for (const Mod& mod : g_all)
        if (mod.on && mod.has.textures) out.push_back(Of(mod) / mod.has.pictures);
    return out;
}

void Apply() {
    std::vector<fs::path> roots;
    if (g_joined) roots.push_back(Into() / kConverted / kJoined);
    for (const Mod& mod : g_all) {
        if (!mod.on) continue;
        if (mod.has.files) roots.push_back(Of(mod) / mod.has.root);
        if (!mod.converted.empty()) roots.push_back(mod.converted);
    }
    kernel::SetOverlays(roots);
    texture_packs::Apply();
}

void JoinTexts() {
    std::vector<fs::path> roots;
    for (const Mod& mod : g_all)
        if (mod.on && (mod.has.ps2_texts || mod.has.files)) roots.push_back(Of(mod) / mod.has.root);
    if (std::ranges::none_of(g_all, [](const Mod& mod) { return mod.on && mod.has.ps2_texts; })) return;
    g_joined = mod_texts::Join(roots, Into() / kConverted / kJoined);
    if (g_joined) Apply();
}

void Changed() {
    app::Save();
    Apply();
}

uint32_t Convert(const fs::path& folder) {
    uint64_t bytes = 0;
    return Convert(folder, Wrapping(Files(folder, bytes)));
}

void Forget(const Mod& mod) {
    std::error_code ec;
    fs::remove_all(Converted(Of(mod)), ec);
}

}  // namespace mods
