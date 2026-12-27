#include "common/mods.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <miniz.h>
#include <toml++/toml.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <deque>
#include <fstream>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_set>

#include "app/app.h"
#include "common/paths.h"
#include "common/ps2_mesh_conv.h"
#include "common/texture_packs.h"
#include "core/log.h"
#include "kernel/kernel.h"

namespace fs = std::filesystem;

namespace mods {
namespace {

std::vector<Mod> g_all;

struct Installer {
    std::mutex lock;
    std::deque<fs::path> queue;
    InstallProgress prog;
    bool cancel = false;
    bool has_completed = false;
    std::string completed_folder;
    std::thread worker;
};
Installer g_inst;

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

bool IsAssetDirName(const std::string& low) {
    return low == "resources" || low == "audio" || low == "flash" || low == "media" || low == "video" ||
           low == "anim" || low == "tune" || low == "city" || low == "vehicle";
}

bool IsXboxAssetExt(const std::string& ext) {
    return ext == ".xbpf" || ext == ".xbpmap" || ext == ".xbck" || ext == ".xsb" || ext == ".xwb" || ext == ".dat" ||
           ext == ".bik" || ext == ".csv" || ext == ".tune" || ext == ".race" || ext == ".veh" || ext == ".cfg" ||
           ext == ".xml" || ext == ".skel" || ext == ".anim";
}

bool IsPs2OnlyExt(const std::string& ext) { return ext == ".pck" || ext == ".bnk" || ext == ".td" || ext == ".pnach"; }

bool IsTextureExt(const std::string& ext) { return ext == ".png" || ext == ".dds"; }

void InspectMod(Mod& m) {
    const fs::path root = Of(m);
    std::error_code ec;
    m.there = fs::exists(root, ec) && fs::is_directory(root, ec);
    m.name = paths::Utf8(root.filename());
    m.author.clear();
    m.version.clear();
    m.text.clear();
    m.bytes = 0;
    m.file_count = 0;
    m.has_assets = false;
    m.has_textures = false;
    m.has_ps2_meshes = false;
    m.has_ps2_only = false;
    m.ps2_mesh_count = 0;
    m.assets_rel.clear();
    m.textures_rel.clear();
    if (!m.there) return;

    // Optional mod.toml metadata
    const fs::path toml_path = root / L"mod.toml";
    if (fs::exists(toml_path, ec)) {
        try {
            toml::table t = toml::parse_file(toml_path.string());
            if (auto v = t["name"].value<std::string>()) m.name = *v;
            if (auto v = t["author"].value<std::string>()) m.author = *v;
            if (auto v = t["version"].value<std::string>()) m.version = *v;
            if (auto v = t["description"].value<std::string>()) m.text = *v;
        } catch (...) {}
    }

    // Detect assets subfolder ("assets" / "ASSETS") vs direct game subfolders at root
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string low = Lower(paths::Utf8(entry.path().filename()));
        if (low == ".xbox_cache") continue;
        if (low == "assets") m.assets_rel = paths::Utf8(entry.path().filename());
        if (low == "textures" || low == "replacements" || low == "replacement")
            m.textures_rel = paths::Utf8(entry.path().filename());
    }

    bool root_has_tex = false;
    bool any_xbox_ext = false;
    for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const fs::path rel = entry.path().lexically_relative(root);
        const std::string first = rel.empty() ? "" : Lower(paths::Utf8(rel.begin()->filename()));
        if (first == ".xbox_cache") continue;

        m.file_count++;
        m.bytes += entry.file_size(ec);
        const std::string fname = Lower(paths::Utf8(entry.path().filename()));
        const std::string ext = Lower(paths::Utf8(entry.path().extension()));

        if (IsTextureExt(ext)) {
            if (!m.textures_rel.empty() && Lower(m.textures_rel) == first) {
                m.has_textures = true;
            } else if (first != "assets") {
                root_has_tex = true;
            }
        }
        const bool is_mesh_pck = fname.size() > 9 && fname.compare(fname.size() - 9, 9, ".mesh.pck") == 0;
        if (is_mesh_pck) {
            m.has_ps2_meshes = true;
            m.ps2_mesh_count++;
        } else if (IsPs2OnlyExt(ext)) {
            m.has_ps2_only = true;
        }
        if (IsXboxAssetExt(ext)) any_xbox_ext = true;
        if (IsXboxAssetExt(ext) || IsAssetDirName(first) || first == "assets") m.has_assets = true;
    }
    if (!m.has_textures && root_has_tex && m.textures_rel.empty()) {
        m.has_textures = true;
        m.textures_rel = ".";
    }
    // If the mod has only PS2 files and no native Xbox asset extensions, mark has_assets accurately.
    if ((m.has_ps2_only || m.has_ps2_meshes) && !any_xbox_ext) m.has_assets = false;
}

std::string FreeModFolder(const std::string& wanted) {
    std::string clean;
    for (char c : wanted) {
        if (uint8_t(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
            clean += '_';
        else
            clean += c;
    }
    while (!clean.empty() && (clean.back() == '.' || clean.back() == ' ')) clean.pop_back();
    while (!clean.empty() && (clean.front() == '.' || clean.front() == ' ')) clean.erase(clean.begin());
    if (clean.size() > 64) clean.resize(64);
    if (clean.empty()) clean = "Mod";
    std::error_code ec;
    fs::create_directories(Into(), ec);
    std::string out = clean;
    for (int i = 2; fs::exists(Into() / paths::From(out), ec); ++i) out = clean + " " + std::to_string(i);
    return out;
}

bool InstallOne(const fs::path& src, std::string& out_folder, std::string& out_err) {
    std::error_code ec;
    fs::create_directories(Into(), ec);
    const std::string base_name = paths::Utf8(fs::is_directory(src, ec) ? src.filename() : src.stem());
    const std::string folder = FreeModFolder(base_name);
    const fs::path dst = Into() / paths::From(folder);

    {
        std::lock_guard lock(g_inst.lock);
        g_inst.prog.name = base_name;
        g_inst.prog.done = 0;
        g_inst.prog.total = 0;
    }

    if (fs::is_directory(src, ec)) {
        uint64_t total = 0;
        for (const auto& e : fs::recursive_directory_iterator(src, ec))
            if (e.is_regular_file(ec)) total += e.file_size(ec);
        {
            std::lock_guard lock(g_inst.lock);
            g_inst.prog.total = total;
        }
        fs::create_directories(dst, ec);
        for (const auto& e : fs::recursive_directory_iterator(src, ec)) {
            {
                std::lock_guard lock(g_inst.lock);
                if (g_inst.cancel) {
                    fs::remove_all(dst, ec);
                    return false;
                }
            }
            if (!e.is_regular_file(ec)) continue;
            const fs::path rel = e.path().lexically_relative(src);
            const fs::path target = dst / rel;
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(e.path(), target, fs::copy_options::overwrite_existing, ec);
            if (ec) {
                out_err = "Failed to copy files";
                fs::remove_all(dst, ec);
                return false;
            }
            std::lock_guard lock(g_inst.lock);
            g_inst.prog.done += e.file_size(ec);
        }
        out_folder = folder;
        return true;
    }

    // ZIP extraction using miniz (streaming via FILE* so large 4 GB zips work without loading into RAM).
    mz_zip_archive zip{};
    mz_zip_zero_struct(&zip);
    FILE* fp = _wfopen(src.c_str(), L"rb");
    if (!fp) {
        out_err = "Could not open ZIP file";
        return false;
    }
    if (!mz_zip_reader_init_cfile(&zip, fp, 0, 0)) {
        std::fclose(fp);
        out_err = "Invalid or unsupported ZIP archive";
        return false;
    }

    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    uint64_t total = 0;
    std::set<std::string> top_segments;
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
        total += st.m_uncomp_size;
        std::string n = st.m_filename;
        std::replace(n.begin(), n.end(), '\\', '/');
        while (!n.empty() && n.front() == '/') n.erase(n.begin());
        const auto slash = n.find('/');
        if (slash != std::string::npos)
            top_segments.insert(n.substr(0, slash));
        else if (!n.empty())
            top_segments.insert("");
    }
    // Unwrap a single non-standard top-level wrapper folder (e.g. "SLF450X/" -> strip prefix).
    std::string strip_prefix;
    if (top_segments.size() == 1 && !top_segments.begin()->empty()) {
        const std::string seg_low = Lower(*top_segments.begin());
        if (seg_low != "assets" && seg_low != "textures" && !IsAssetDirName(seg_low))
            strip_prefix = *top_segments.begin() + "/";
    }

    {
        std::lock_guard lock(g_inst.lock);
        g_inst.prog.total = total;
    }

    fs::create_directories(dst, ec);
    bool ok = true;
    for (mz_uint i = 0; i < count; ++i) {
        {
            std::lock_guard lock(g_inst.lock);
            if (g_inst.cancel) {
                ok = false;
                break;
            }
        }
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
        std::string rel = st.m_filename;
        std::replace(rel.begin(), rel.end(), '\\', '/');
        while (!rel.empty() && rel.front() == '/') rel.erase(rel.begin());
        if (!strip_prefix.empty() && rel.rfind(strip_prefix, 0) == 0) rel.erase(0, strip_prefix.size());
        if (rel.empty() || rel.find("..") != std::string::npos) continue;

        const fs::path target = dst / paths::From(rel);
        fs::create_directories(target.parent_path(), ec);
        FILE* out = _wfopen(target.c_str(), L"wb");
        if (!out) {
            out_err = "Failed to write extracted file";
            ok = false;
            break;
        }
        const bool extracted = mz_zip_reader_extract_to_cfile(&zip, i, out, 0) != 0;
        std::fclose(out);
        if (!extracted) {
            out_err = "Failed to extract entry from ZIP";
            ok = false;
            break;
        }
        std::lock_guard lock(g_inst.lock);
        g_inst.prog.done += st.m_uncomp_size;
    }

    mz_zip_reader_end(&zip);
    std::fclose(fp);
    if (!ok) {
        fs::remove_all(dst, ec);
        return false;
    }
    out_folder = folder;
    return true;
}

void WorkerLoop() {
    for (;;) {
        fs::path next;
        {
            std::lock_guard lock(g_inst.lock);
            if (g_inst.queue.empty()) {
                g_inst.prog.running = false;
                g_inst.cancel = false;
                return;
            }
            next = std::move(g_inst.queue.front());
            g_inst.queue.pop_front();
            g_inst.prog.running = true;
            g_inst.prog.last_error.clear();
        }
        std::string folder, err;
        const bool ok = InstallOne(next, folder, err);
        std::lock_guard lock(g_inst.lock);
        if (ok) {
            g_inst.prog.last_installed = folder;
            g_inst.completed_folder = folder;
            g_inst.has_completed = true;
        } else if (!g_inst.cancel && !err.empty()) {
            g_inst.prog.last_error = err;
        }
    }
}

}  // namespace

std::vector<Mod>& All() { return g_all; }

fs::path Into() { return app::ExeDir() / L"mods"; }

fs::path Of(const Mod& mod) {
    if (mod.linked) return paths::From(mod.folder);
    return Into() / paths::From(mod.folder);
}

void Load(const void* settings) {
    g_all.clear();
    const auto* root = static_cast<const toml::table*>(settings);
    if (!root) return;
    const auto* arr = (*root)["mods"].as_array();
    if (!arr) return;
    for (const toml::node& n : *arr) {
        const auto* t = n.as_table();
        if (!t) continue;
        Mod m;
        m.folder = (*t)["folder"].value_or(std::string{});
        m.on = (*t)["on"].value_or(true);
        m.linked = (*t)["linked"].value_or(false);
        if (!m.folder.empty()) g_all.push_back(std::move(m));
    }
}

void Save(void* settings) {
    auto* root = static_cast<toml::table*>(settings);
    if (!root) return;
    toml::array arr;
    for (const Mod& m : g_all) {
        toml::table t;
        t.insert("folder", m.folder);
        t.insert("on", m.on);
        if (m.linked) t.insert("linked", true);
        arr.push_back(std::move(t));
    }
    root->insert_or_assign("mods", std::move(arr));
}

void Look() {
    std::error_code ec;
    const fs::path root = Into();
    fs::create_directories(root, ec);

    // Refresh existing entries; drop deleted non-linked entries.
    std::unordered_set<std::string> known;
    std::vector<Mod> kept;
    for (Mod& m : g_all) {
        InspectMod(m);
        if (!m.linked && !m.there) continue;
        known.insert(Lower(m.folder));
        kept.push_back(std::move(m));
    }
    g_all = std::move(kept);

    // Discover newly added folders in mods\.
    std::vector<Mod> added;
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string folder = paths::Utf8(entry.path().filename());
        if (known.count(Lower(folder))) continue;
        Mod m;
        m.folder = folder;
        m.on = true;
        InspectMod(m);
        added.push_back(std::move(m));
    }
    if (!added.empty()) g_all.insert(g_all.begin(), added.begin(), added.end());
}

std::vector<fs::path> EnabledTextureFolders() {
    std::vector<fs::path> out;
    for (const Mod& m : g_all) {
        if (!m.on || !m.there || !m.has_textures || m.textures_rel.empty()) continue;
        const fs::path base = Of(m);
        out.push_back(m.textures_rel == "." ? base : (base / paths::From(m.textures_rel)));
    }
    return out;
}

void Apply() {
    std::vector<std::string> overlays;
    for (const Mod& m : g_all) {
        if (!m.on || !m.there) continue;
        const fs::path base = Of(m);
        if (m.has_ps2_meshes) {
            const auto rep = ps2_mesh_conv::ConvertModFolder(base);
            if (!rep.cache_root.empty()) overlays.push_back(rep.cache_root.string());
        }
        if (m.has_assets) {
            const fs::path asset_root = m.assets_rel.empty() ? base : (base / paths::From(m.assets_rel));
            overlays.push_back(asset_root.string());
        }
    }
    kernel::SetModOverlays(std::move(overlays));
    texture_packs::Apply();
}

void Changed() {
    app::Save();
    Apply();
}

std::string Link(const fs::path& folder) {
    const std::string utf8 = paths::Utf8(folder);
    for (const Mod& m : g_all)
        if (m.linked && paths::Same(paths::From(m.folder), folder)) return m.folder;
    Mod m;
    m.folder = utf8;
    m.linked = true;
    m.on = true;
    InspectMod(m);
    g_all.insert(g_all.begin(), std::move(m));
    Changed();
    return utf8;
}

void Install(const fs::path& src) {
    std::lock_guard lock(g_inst.lock);
    g_inst.queue.push_back(src);
    if (!g_inst.prog.running) {
        if (g_inst.worker.joinable()) g_inst.worker.join();
        g_inst.prog.running = true;
        g_inst.cancel = false;
        g_inst.worker = std::thread(WorkerLoop);
    }
}

void CancelInstall() {
    std::lock_guard lock(g_inst.lock);
    g_inst.cancel = true;
    g_inst.queue.clear();
}

InstallProgress Progress() {
    std::lock_guard lock(g_inst.lock);
    return g_inst.prog;
}

bool TakeInstalled(std::string& out_folder) {
    std::lock_guard lock(g_inst.lock);
    if (!g_inst.has_completed) return false;
    out_folder = std::move(g_inst.completed_folder);
    g_inst.has_completed = false;
    return true;
}

}  // namespace mods
