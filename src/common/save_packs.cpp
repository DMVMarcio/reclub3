#include "common/save_packs.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <miniz.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <functional>
#include <sstream>
#include <string_view>

#include "app/app.h"
#include "common/paths.h"
#include "core/log.h"

namespace fs = std::filesystem;

namespace save_packs {
namespace {

constexpr wchar_t kTitleId[] = L"54540079";

fs::path UdataDir(const fs::path& pack_root) { return pack_root / L"E" / L"UDATA" / kTitleId; }

std::string Upper(std::string s) {
    for (char& c : s) c = char(std::toupper(uint8_t(c)));
    return s;
}

std::string Trim(std::string s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string SanitizeFolder(const std::string& raw) {
    std::string s = Trim(raw);
    std::string out;
    for (char c : s) {
        if (uint8_t(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
            out += '_';
        else
            out += c;
    }
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    while (!out.empty() && (out.front() == '.' || out.front() == ' ')) out.erase(out.begin());
    if (out.size() > 64) out.resize(64);
    if (out.empty()) out = "SavePack";
    return out;
}

std::string FreePackId(const std::string& wanted) {
    const std::string base = SanitizeFolder(wanted);
    std::error_code ec;
    std::string id = base;
    for (int i = 2; fs::exists(PacksRoot() / paths::From(id), ec); ++i) id = base + " " + std::to_string(i);
    return id;
}

std::string FormatTime(fs::file_time_type ft) {
    using namespace std::chrono;
    const auto sctp =
        time_point_cast<system_clock::duration>(ft - fs::file_time_type::clock::now() + system_clock::now());
    const std::time_t tt = system_clock::to_time_t(sctp);
    std::tm tm{};
    localtime_s(&tm, &tt);
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min);
    return buf;
}

// Parse SaveMeta.xbx (UTF-16LE "Name=...") to get the exact in-game profile name.
std::string ReadSaveName(const fs::path& save_dir) {
    std::error_code ec;
    const fs::path meta = save_dir / L"SaveMeta.xbx";
    if (fs::exists(meta, ec)) {
        std::ifstream f(meta, std::ios::binary);
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), {});
        if (data.size() >= 4) {
            size_t start = (data[0] == 0xFF && data[1] == 0xFE) ? 2 : 0;
            std::wstring wide;
            for (size_t i = start; i + 1 < data.size(); i += 2) {
                wchar_t ch = wchar_t(uint16_t(data[i]) | (uint16_t(data[i + 1]) << 8));
                if (ch == L'\r' || ch == L'\n') break;
                wide += ch;
            }
            const auto eq = wide.find(L'=');
            if (eq != std::wstring::npos) {
                std::string name = Trim(WideToUtf8(wide.substr(eq + 1)));
                if (!name.empty()) return name;
            }
        }
    }
    for (const auto& entry : fs::directory_iterator(save_dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string fn = paths::Utf8(entry.path().filename());
        const auto pos = Upper(fn).find(".MC3");
        if (pos != std::string::npos && pos > 0) return fn.substr(0, pos);
    }
    return paths::Utf8(save_dir.filename());
}

std::vector<SaveEntry> ScanSaves(const fs::path& pack_root, uint64_t& out_bytes) {
    std::vector<SaveEntry> out;
    out_bytes = 0;
    std::error_code ec;
    const fs::path udata = UdataDir(pack_root);
    if (!fs::exists(udata, ec)) return out;
    for (const auto& entry : fs::directory_iterator(udata, ec)) {
        if (!entry.is_directory(ec)) continue;
        SaveEntry se;
        se.id = paths::Utf8(entry.path().filename());
        se.path = entry.path();
        se.name = ReadSaveName(entry.path());
        fs::file_time_type latest{};
        bool has_time = false;
        for (const auto& f : fs::recursive_directory_iterator(entry.path(), ec)) {
            if (!f.is_regular_file(ec)) continue;
            se.bytes += f.file_size(ec);
            const auto t = f.last_write_time(ec);
            if (!ec && (!has_time || t > latest)) {
                latest = t;
                has_time = true;
            }
        }
        if (has_time) se.modified = FormatTime(latest);
        out_bytes += se.bytes;
        out.push_back(std::move(se));
    }
    std::sort(out.begin(), out.end(), [](const SaveEntry& a, const SaveEntry& b) { return a.name < b.name; });
    return out;
}

bool AddFileToZip(mz_zip_archive& zip, const fs::path& src, const std::string& archive_name) {
    std::ifstream in(src, std::ios::binary);
    if (!in) return false;
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), {});
    return mz_zip_writer_add_mem(&zip, archive_name.c_str(), buf.data(), buf.size(), MZ_DEFAULT_COMPRESSION) != 0;
}

bool AddDirToZip(mz_zip_archive& zip, const fs::path& dir, const std::string& prefix) {
    std::error_code ec;
    if (!fs::exists(dir, ec)) return false;
    bool any = false;
    for (const auto& entry : fs::recursive_directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string rel = paths::Utf8(entry.path().lexically_relative(dir));
        std::replace(rel.begin(), rel.end(), '\\', '/');
        if (!AddFileToZip(zip, entry.path(), prefix + rel)) return false;
        any = true;
    }
    return any;
}

bool WriteZipToPath(const fs::path& zip_path, const std::function<bool(mz_zip_archive&)>& fill) {
    mz_zip_archive zip{};
    mz_zip_zero_struct(&zip);
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) return false;
    bool ok = fill(zip);
    void* buf = nullptr;
    size_t sz = 0;
    if (ok) ok = mz_zip_writer_finalize_heap_archive(&zip, &buf, &sz) != 0;
    mz_zip_writer_end(&zip);
    if (ok && buf) {
        std::ofstream out(zip_path, std::ios::binary);
        out.write(static_cast<const char*>(buf), std::streamsize(sz));
        ok = bool(out);
    }
    if (buf) mz_free(buf);
    return ok;
}

// Normalize a zip entry path to a relative path under E/UDATA/54540079/ (returns empty if unrelated).
std::string NormalizeSaveRelPath(std::string raw) {
    std::replace(raw.begin(), raw.end(), '\\', '/');
    while (!raw.empty() && raw.front() == '/') raw.erase(raw.begin());
    if (raw.empty() || raw.back() == '/' || raw.find("..") != std::string::npos) return {};

    const std::string up = Upper(raw);
    const auto tid = up.find("54540079/");
    if (tid != std::string::npos) return raw.substr(tid + 9);

    // Also allow zips that contain directly <save_id>/SaveMeta.xbx or <save_id>/*.mc3R*
    const auto slash = raw.find('/');
    if (slash != std::string::npos) {
        const std::string sub = up.substr(slash + 1);
        if (sub == "SAVEMETA.XBX" || sub.find(".MC3") != std::string::npos || sub == "SAVEIMAGE.XBX") return raw;
    }
    // Title metadata files at zip root
    if (up == "TITLEMETA.XBX" || up == "TITLEIMAGE.XBX" || up == "SAVEIMAGE.XBX") return raw;
    return {};
}

bool ExtractSavesFromZip(const fs::path& zip_path, const fs::path& dst_pack_root, int& imported_saves) {
    imported_saves = 0;
    std::ifstream in(zip_path, std::ios::binary);
    if (!in) return false;
    std::vector<uint8_t> raw_zip((std::istreambuf_iterator<char>(in)), {});
    if (raw_zip.empty()) return false;

    mz_zip_archive zip{};
    mz_zip_zero_struct(&zip);
    if (!mz_zip_reader_init_mem(&zip, raw_zip.data(), raw_zip.size(), 0)) return false;

    const fs::path dst_udata = UdataDir(dst_pack_root);
    std::error_code ec;
    fs::create_directories(dst_udata, ec);

    std::vector<std::string> seen_dirs;
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    bool any = false;
    for (mz_uint i = 0; i < count; ++i) {
        if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
        char name_buf[512]{};
        mz_zip_reader_get_filename(&zip, i, name_buf, sizeof(name_buf));
        const std::string rel = NormalizeSaveRelPath(name_buf);
        if (rel.empty()) continue;

        size_t sz = 0;
        void* data = mz_zip_reader_extract_to_heap(&zip, i, &sz, 0);
        if (!data) continue;

        const fs::path target = dst_udata / paths::From(rel);
        fs::create_directories(target.parent_path(), ec);
        std::ofstream out(target, std::ios::binary);
        out.write(static_cast<const char*>(data), std::streamsize(sz));
        mz_free(data);
        if (!out) continue;
        any = true;

        const auto slash = rel.find('/');
        if (slash != std::string::npos) {
            const std::string dir_id = Upper(rel.substr(0, slash));
            if (std::find(seen_dirs.begin(), seen_dirs.end(), dir_id) == seen_dirs.end()) seen_dirs.push_back(dir_id);
        }
    }
    mz_zip_reader_end(&zip);
    imported_saves = int(seen_dirs.size());
    return any;
}

void CopyTitleMetaIfMissing(const fs::path& src_pack_root, const fs::path& dst_pack_root) {
    std::error_code ec;
    const fs::path src = UdataDir(src_pack_root);
    const fs::path dst = UdataDir(dst_pack_root);
    fs::create_directories(dst, ec);
    for (const wchar_t* meta : {L"TitleMeta.xbx", L"TitleImage.xbx", L"SaveImage.xbx"}) {
        if (fs::exists(src / meta, ec) && !fs::exists(dst / meta, ec))
            fs::copy_file(src / meta, dst / meta, fs::copy_options::overwrite_existing, ec);
    }
}

}  // namespace

fs::path PacksRoot() { return app::ExeDir() / L"save_packs"; }

fs::path PackPath(const std::string& id) {
    if (id.empty()) return app::ExeDir() / (app::kGame.hdd ? app::kGame.hdd : L"hdd");
    return PacksRoot() / paths::From(id);
}

std::vector<Pack> List() {
    std::vector<Pack> out;
    {
        Pack def;
        def.id = "";
        def.name = "Default (hdd)";
        def.root = PackPath("");
        def.saves = ScanSaves(def.root, def.total_bytes);
        out.push_back(std::move(def));
    }
    std::error_code ec;
    const fs::path root = PacksRoot();
    if (fs::exists(root, ec)) {
        std::vector<Pack> extras;
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (!entry.is_directory(ec)) continue;
            Pack p;
            p.id = paths::Utf8(entry.path().filename());
            p.name = p.id;
            p.root = entry.path();
            p.saves = ScanSaves(p.root, p.total_bytes);
            extras.push_back(std::move(p));
        }
        std::sort(extras.begin(), extras.end(), [](const Pack& a, const Pack& b) { return a.name < b.name; });
        for (auto& p : extras) out.push_back(std::move(p));
    }
    return out;
}

std::string ActiveId() {
    std::error_code ec;
    const std::string id = app::Get().save_pack;
    if (!id.empty() && !fs::exists(PackPath(id), ec)) return {};
    return id;
}

void SetActive(const std::string& id) {
    std::error_code ec;
    if (!id.empty() && !fs::exists(PackPath(id), ec)) return;
    app::Get().save_pack = id;
    app::Save();
    LOGI("save_packs: active pack -> %s", id.empty() ? "default (hdd)" : id.c_str());
}

bool CreatePack(const std::string& name, bool clone_active, std::string& out_id) {
    const std::string id = FreePackId(name);
    const fs::path dst = PackPath(id);
    std::error_code ec;
    fs::create_directories(UdataDir(dst), ec);
    if (ec) return false;
    const fs::path src = PackPath(ActiveId());
    if (clone_active && fs::exists(UdataDir(src), ec)) {
        fs::copy(UdataDir(src), UdataDir(dst), fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    } else {
        CopyTitleMetaIfMissing(PackPath(""), dst);
    }
    out_id = id;
    LOGI("save_packs: created pack '%s' (clone=%d)", id.c_str(), int(clone_active));
    return true;
}

bool DeletePack(const std::string& id) {
    if (id.empty()) return false;
    if (ActiveId() == id) SetActive("");
    std::error_code ec;
    fs::remove_all(PackPath(id), ec);
    return !fs::exists(PackPath(id), ec);
}

bool ExportPackZip(const std::string& pack_id, const fs::path& zip_path) {
    const fs::path udata = UdataDir(PackPath(pack_id));
    return WriteZipToPath(zip_path, [&](mz_zip_archive& zip) { return AddDirToZip(zip, udata, "E/UDATA/54540079/"); });
}

bool ImportPackZip(const fs::path& zip_path, const std::string& pack_name, std::string& out_id) {
    const std::string id = FreePackId(pack_name.empty() ? paths::Utf8(zip_path.stem()) : pack_name);
    const fs::path dst = PackPath(id);
    int imported = 0;
    if (!ExtractSavesFromZip(zip_path, dst, imported)) {
        std::error_code ec;
        fs::remove_all(dst, ec);
        return false;
    }
    CopyTitleMetaIfMissing(PackPath(""), dst);
    out_id = id;
    LOGI("save_packs: imported pack '%s' (%d save(s))", id.c_str(), imported);
    return true;
}

bool ExportSaveZip(const std::string& pack_id, const std::string& save_id, const fs::path& zip_path) {
    const fs::path udata = UdataDir(PackPath(pack_id));
    const fs::path save_dir = udata / paths::From(save_id);
    std::error_code ec;
    if (!fs::exists(save_dir, ec)) return false;
    return WriteZipToPath(zip_path, [&](mz_zip_archive& zip) {
        if (!AddDirToZip(zip, save_dir, "E/UDATA/54540079/" + save_id + "/")) return false;
        for (const wchar_t* meta : {L"TitleMeta.xbx", L"TitleImage.xbx", L"SaveImage.xbx"}) {
            if (fs::exists(udata / meta, ec)) AddFileToZip(zip, udata / meta, "E/UDATA/54540079/" + paths::Utf8(meta));
        }
        return true;
    });
}

bool ImportSaveIntoPack(const std::string& pack_id, const fs::path& src_zip_or_dir, int& imported_count) {
    imported_count = 0;
    const fs::path dst = PackPath(pack_id);
    std::error_code ec;
    if (fs::is_regular_file(src_zip_or_dir, ec)) {
        const bool ok = ExtractSavesFromZip(src_zip_or_dir, dst, imported_count);
        if (ok) CopyTitleMetaIfMissing(PackPath(""), dst);
        return ok;
    }
    if (!fs::is_directory(src_zip_or_dir, ec)) return false;

    const fs::path dst_udata = UdataDir(dst);
    fs::create_directories(dst_udata, ec);

    // Case 1: folder itself is a save directory (has SaveMeta.xbx or *.mc3R*).
    if (fs::exists(src_zip_or_dir / L"SaveMeta.xbx", ec)) {
        const fs::path target = dst_udata / src_zip_or_dir.filename();
        fs::copy(src_zip_or_dir, target, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        if (!ec) {
            imported_count = 1;
            CopyTitleMetaIfMissing(PackPath(""), dst);
            return true;
        }
        return false;
    }

    // Case 2: folder contains E/UDATA/54540079 or direct save subdirectories.
    fs::path scan = src_zip_or_dir;
    if (fs::exists(scan / L"E" / L"UDATA" / kTitleId, ec))
        scan = scan / L"E" / L"UDATA" / kTitleId;
    else if (fs::exists(scan / L"UDATA" / kTitleId, ec))
        scan = scan / L"UDATA" / kTitleId;
    else if (fs::exists(scan / kTitleId, ec))
        scan = scan / kTitleId;

    for (const auto& entry : fs::directory_iterator(scan, ec)) {
        if (!entry.is_directory(ec)) continue;
        if (!fs::exists(entry.path() / L"SaveMeta.xbx", ec)) continue;
        fs::copy(entry.path(), dst_udata / entry.path().filename(),
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        if (!ec) imported_count++;
    }
    if (imported_count > 0) CopyTitleMetaIfMissing(PackPath(""), dst);
    return imported_count > 0;
}

bool CopySaveToPack(const std::string& from_pack, const std::string& save_id, const std::string& to_pack) {
    if (from_pack == to_pack) return false;
    const fs::path src = UdataDir(PackPath(from_pack)) / paths::From(save_id);
    const fs::path dst_root = PackPath(to_pack);
    const fs::path dst = UdataDir(dst_root) / paths::From(save_id);
    std::error_code ec;
    if (!fs::exists(src, ec)) return false;
    fs::create_directories(dst.parent_path(), ec);
    fs::copy(src, dst, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) return false;
    CopyTitleMetaIfMissing(PackPath(from_pack), dst_root);
    return true;
}

bool DeleteSave(const std::string& pack_id, const std::string& save_id) {
    const fs::path dir = UdataDir(PackPath(pack_id)) / paths::From(save_id);
    std::error_code ec;
    if (!fs::exists(dir, ec)) return false;
    fs::remove_all(dir, ec);
    return !fs::exists(dir, ec);
}

bool LooksLikeSaveZip(const fs::path& zip_path) {
    std::ifstream in(zip_path, std::ios::binary);
    if (!in) return false;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(in)), {});
    mz_zip_archive zip{};
    mz_zip_zero_struct(&zip);
    if (!mz_zip_reader_init_mem(&zip, raw.data(), raw.size(), 0)) return false;
    bool found = false;
    const mz_uint n = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < n && !found; ++i) {
        char buf[512]{};
        mz_zip_reader_get_filename(&zip, i, buf, sizeof(buf));
        if (!NormalizeSaveRelPath(buf).empty()) found = true;
    }
    mz_zip_reader_end(&zip);
    return found;
}

}  // namespace save_packs
