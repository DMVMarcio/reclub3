#include "launcher/update_package.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <miniz.h>
#include <shellapi.h>

#include <algorithm>
#include <fstream>
#include <string>

#include "app/app.h"

namespace fs = std::filesystem;

namespace launcher::update_package {

namespace {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

}  // namespace

const wchar_t* const kFile = L"update.zip";

Fit FitOf(const std::string& name) {
    const auto has = [&](const char* part) { return name.find(part) != std::string::npos; };
    if (!name.ends_with(".zip") || has("linux")) return Fit::None;
    if (has("windows") && has("x64")) return Fit::Yes;
    return has("win") || has("reclub3") || has("mc3") ? Fit::Maybe : Fit::None;
}

bool Extract(const fs::path& zip_path, const fs::path& out_dir, const std::atomic<bool>& cancel) {
    mz_zip_archive zip{};
    const auto u8 = zip_path.u8string();
    const std::string path_str(reinterpret_cast<const char*>(u8.data()), u8.size());
    if (!mz_zip_reader_init_file(&zip, path_str.c_str(), 0)) return false;
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    std::error_code ec;
    for (mz_uint i = 0; i < count; i++) {
        if (cancel) {
            mz_zip_reader_end(&zip);
            return false;
        }
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;
        std::string rel = st.m_filename;
        std::replace(rel.begin(), rel.end(), '/', '\\');
        if (rel.empty() || rel.find("..") != std::string::npos) continue;
        fs::path target = out_dir / fs::path(Utf8ToWide(rel));
        if (mz_zip_reader_is_file_a_directory(&zip, i)) {
            fs::create_directories(target, ec);
            continue;
        }
        fs::create_directories(target.parent_path(), ec);
        const auto tu8 = target.u8string();
        const std::string tstr(reinterpret_cast<const char*>(tu8.data()), tu8.size());
        if (!mz_zip_reader_extract_to_file(&zip, i, tstr.c_str(), 0)) {
            mz_zip_reader_end(&zip);
            return false;
        }
    }
    mz_zip_reader_end(&zip);
    return true;
}

bool Apply(const fs::path& extracted_dir, const fs::path& tmp_dir) {
    const fs::path exe_dir = app::ExeDir();
    wchar_t exe_buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    const fs::path exe_path(exe_buf);
    const DWORD pid = GetCurrentProcessId();

    const fs::path cmd_path = tmp_dir / L"apply_update.cmd";
    // Preserve user data: only overwrite program files shipped in the zip (never assets/hdd/saves/settings/mods).
    std::ofstream f(cmd_path);
    if (!f) return false;
    auto esc = [](const std::wstring& w) {
        int n = WideCharToMultiByte(CP_ACP, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
        std::string s(size_t(std::max(0, n)), '\0');
        if (n > 0) WideCharToMultiByte(CP_ACP, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
        return s;
    };
    const std::string src = esc(extracted_dir.wstring());
    const std::string dst = esc(exe_dir.wstring());
    const std::string exe = esc(exe_path.wstring());
    const std::string tmp = esc(tmp_dir.wstring());
    f << "@echo off\n";
    f << ":waitloop\n";
    f << "tasklist /FI \"PID eq " << pid << "\" 2>nul | find \"" << pid << "\" >nul\n";
    f << "if not errorlevel 1 (\n";
    f << "  timeout /t 1 /nobreak >nul\n";
    f << "  goto waitloop\n";
    f << ")\n";
    f << "robocopy \"" << src << "\" \"" << dst
      << "\" /E /IS /IT /R:5 /W:1 /XD assets hdd save_packs addons mods textures logs CrashDumps /XF settings.toml "
         ">nul\n";
    f << "start \"\" \"" << exe << "\"\n";
    f << "rmdir /s /q \"" << tmp << "\" 2>nul\n";
    f.close();
    if (!f) return false;

    const std::wstring params = L"/C \"" + cmd_path.wstring() + L"\"";
    HINSTANCE res = ShellExecuteW(nullptr, L"open", L"cmd.exe", params.c_str(), exe_dir.c_str(), SW_HIDE);
    return reinterpret_cast<intptr_t>(res) > 32;
}

}  // namespace launcher::update_package
