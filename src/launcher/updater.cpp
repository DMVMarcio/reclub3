#include "launcher/updater.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <miniz.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "app/app.h"
#include "common/language.h"
#include "core/log.h"
#include "menu/ui.h"
#include "launcher/window.h"

using namespace ui;

namespace launcher::update_panel {

namespace {

namespace fs = std::filesystem;

enum class Phase { Idle, Checking, Available, Downloading, Extracting, ReadyToRestart, Failed, UpToDate };

struct Closer {
    HINTERNET h = nullptr;
    ~Closer() {
        if (h) WinHttpCloseHandle(h);
    }
};

struct Info {
    std::string version;
    std::string tag;
    std::string notes;
    std::string html_url;
    std::string asset_url;
    std::string asset_name;
    uint64_t asset_size = 0;
};

std::mutex g_mu;
Info g_info;
std::string g_error;
std::atomic<Phase> g_phase = Phase::Idle;
std::atomic<bool> g_started = false;
std::atomic<bool> g_open = false;
std::atomic<bool> g_cancel = false;
std::atomic<uint64_t> g_done = 0, g_whole = 0;
std::atomic<float> g_speed = 0;

bool IsPt() { return language::g_setting == 9; }

bool ManagedByRecompLauncher() {
    const char* env = std::getenv("RECOMPLAUNCHER");
    return env && env[0] == '1';
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string NormalizeVersion(std::string v) {
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(v.begin());
    return v;
}

std::vector<int> ParseSemver(const std::string& raw) {
    std::string v = NormalizeVersion(raw);
    std::vector<int> parts;
    size_t i = 0;
    while (i < v.size() && parts.size() < 4) {
        if (!std::isdigit(static_cast<unsigned char>(v[i]))) break;
        int val = 0;
        while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) {
            val = val * 10 + (v[i] - '0');
            i++;
        }
        parts.push_back(val);
        if (i < v.size() && v[i] == '.')
            i++;
        else
            break;
    }
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

bool IsNewer(const std::string& remote, const std::string& current) {
    const auto a = ParseSemver(remote);
    const auto b = ParseSemver(current);
    for (size_t i = 0; i < 3; i++) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return false;
}

// Minimal JSON string extractor sufficient for GitHub's /releases/latest response.
std::string JsonString(const std::string& json, size_t start, const std::string& key,
                       size_t limit = std::string::npos) {
    const std::string pat = "\"" + key + "\"";
    const size_t end_lim = limit == std::string::npos ? json.size() : std::min(limit, json.size());
    size_t pos = json.find(pat, start);
    if (pos == std::string::npos || pos >= end_lim) return {};
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos || pos >= end_lim) return {};
    pos++;
    while (pos < end_lim && std::isspace(static_cast<unsigned char>(json[pos]))) pos++;
    if (pos >= end_lim || json[pos] != '"') return {};
    pos++;
    std::string out;
    while (pos < end_lim) {
        char c = json[pos++];
        if (c == '\\' && pos < end_lim) {
            char e = json[pos++];
            switch (e) {
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case '"':
                    out.push_back('"');
                    break;
                case '\\':
                    out.push_back('\\');
                    break;
                case '/':
                    out.push_back('/');
                    break;
                default:
                    out.push_back(e);
                    break;
            }
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

uint64_t JsonUint(const std::string& json, size_t start, const std::string& key, size_t limit = std::string::npos) {
    const std::string pat = "\"" + key + "\"";
    const size_t end_lim = limit == std::string::npos ? json.size() : std::min(limit, json.size());
    size_t pos = json.find(pat, start);
    if (pos == std::string::npos || pos >= end_lim) return 0;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos || pos >= end_lim) return 0;
    pos++;
    while (pos < end_lim && std::isspace(static_cast<unsigned char>(json[pos]))) pos++;
    uint64_t val = 0;
    while (pos < end_lim && std::isdigit(static_cast<unsigned char>(json[pos]))) {
        val = val * 10 + uint64_t(json[pos++] - '0');
    }
    return val;
}

bool SplitUrl(const std::string& url, std::wstring& host, std::wstring& path, INTERNET_PORT& port, bool& secure) {
    std::wstring wurl = Utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host_buf[512] = {};
    wchar_t path_buf[2048] = {};
    uc.lpszHostName = host_buf;
    uc.dwHostNameLength = DWORD(std::size(host_buf));
    uc.lpszUrlPath = path_buf;
    uc.dwUrlPathLength = DWORD(std::size(path_buf));
    if (!WinHttpCrackUrl(wurl.c_str(), DWORD(wurl.size()), 0, &uc)) return false;
    host = host_buf;
    path = path_buf;
    if (uc.lpszExtraInfo && uc.dwExtraInfoLength) path += uc.lpszExtraInfo;
    port = uc.nPort;
    secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    return true;
}

bool HttpGetString(const std::wstring& host, const std::wstring& path, std::string& out, DWORD& status_out) {
    constexpr int kTimeout = 8000;
    const std::wstring ua = L"ReClub3/" + Utf8ToWide(kCurrentVersion);
    Closer session{WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.h) return false;
    WinHttpSetTimeouts(session.h, kTimeout, kTimeout, kTimeout, kTimeout);
    Closer conn{WinHttpConnect(session.h, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!conn.h) return false;
    Closer req{WinHttpOpenRequest(conn.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!req.h) return false;
    const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
    if (!WinHttpSendRequest(req.h, headers, DWORD(-1), nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.h, nullptr))
        return false;
    DWORD sz = sizeof(DWORD);
    status_out = 0;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status_out, &sz,
                        nullptr);
    if (status_out != 200) return false;
    out.clear();
    std::vector<char> buf(1 << 14);
    for (DWORD got = 0;;) {
        if (!WinHttpReadData(req.h, buf.data(), DWORD(buf.size()), &got)) return false;
        if (!got) break;
        out.append(buf.data(), got);
        if (out.size() > (2u << 20)) return false;
    }
    return true;
}

bool HttpDownloadFile(const std::string& start_url, const fs::path& dest) {
    std::string url = start_url;
    constexpr int kTimeout = 20000;
    const std::wstring ua = L"ReClub3/" + Utf8ToWide(kCurrentVersion);
    for (int hops = 0; hops < 6; hops++) {
        std::wstring host, path;
        INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
        bool secure = true;
        if (!SplitUrl(url, host, path, port, secure)) return false;
        Closer session{WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
        if (!session.h) return false;
        WinHttpSetTimeouts(session.h, kTimeout, kTimeout, kTimeout, kTimeout);
        Closer conn{WinHttpConnect(session.h, host.c_str(), port, 0)};
        if (!conn.h) return false;
        DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
        Closer req{WinHttpOpenRequest(conn.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
        if (!req.h) return false;
        DWORD opt = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(req.h, WINHTTP_OPTION_DISABLE_FEATURE, &opt, sizeof(opt));
        if (!WinHttpSendRequest(req.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.h, nullptr))
            return false;
        DWORD status = 0, sz = sizeof(DWORD);
        WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz,
                            nullptr);
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            DWORD len = 0;
            WinHttpQueryHeaders(req.h, WINHTTP_QUERY_LOCATION, nullptr, nullptr, &len, nullptr);
            if (!len) return false;
            std::wstring loc(len / sizeof(wchar_t), L'\0');
            if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_LOCATION, nullptr, loc.data(), &len, nullptr)) return false;
            while (!loc.empty() && loc.back() == L'\0') loc.pop_back();
            int n = WideCharToMultiByte(CP_UTF8, 0, loc.data(), int(loc.size()), nullptr, 0, nullptr, nullptr);
            url.assign(size_t(n), '\0');
            WideCharToMultiByte(CP_UTF8, 0, loc.data(), int(loc.size()), url.data(), n, nullptr, nullptr);
            continue;
        }
        if (status != 200) return false;
        DWORD content_len = 0;
        sz = sizeof(DWORD);
        if (WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &content_len,
                                &sz, nullptr) &&
            content_len > 0) {
            g_whole = content_len;
        }
        std::ofstream file(dest, std::ios::binary);
        if (!file) return false;
        std::vector<char> buf(1 << 16);
        auto t0 = std::chrono::steady_clock::now();
        for (DWORD got = 0;;) {
            if (g_cancel || !WinHttpReadData(req.h, buf.data(), DWORD(buf.size()), &got)) return false;
            if (!got) break;
            if (!file.write(buf.data(), got)) return false;
            g_done += got;
            float elapsed = std::max(std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count(), 0.1f);
            g_speed = float(g_done) / elapsed;
        }
        file.close();
        return bool(file);
    }
    return false;
}

bool ExtractZip(const fs::path& zip_path, const fs::path& out_dir) {
    mz_zip_archive zip{};
    const auto u8 = zip_path.u8string();
    const std::string path_str(reinterpret_cast<const char*>(u8.data()), u8.size());
    if (!mz_zip_reader_init_file(&zip, path_str.c_str(), 0)) return false;
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    std::error_code ec;
    for (mz_uint i = 0; i < count; i++) {
        if (g_cancel) {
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

bool LaunchApplyScript(const fs::path& extracted_dir, const fs::path& tmp_dir) {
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

void CheckWork() {
    std::string body;
    DWORD status = 0;
    if (!HttpGetString(kRepoApiHost, kRepoApiPath, body, status)) {
        if (status == 404)
            LOGR("updater: no GitHub release published yet");
        else if (status)
            LOGR("updater: GitHub API returned HTTP %lu", status);
        g_phase = Phase::UpToDate;
        return;
    }
    Info info;
    info.tag = JsonString(body, 0, "tag_name");
    info.version = NormalizeVersion(info.tag);
    info.notes = JsonString(body, 0, "body");
    info.html_url = JsonString(body, 0, "html_url");

    // Pick Windows x64 zip asset
    const size_t assets_pos = body.find("\"assets\"");
    if (assets_pos != std::string::npos) {
        size_t cursor = assets_pos;
        while (true) {
            const size_t obj = body.find("\"name\"", cursor);
            if (obj == std::string::npos) break;
            const size_t next_obj = body.find("\"name\"", obj + 6);
            const size_t limit = next_obj == std::string::npos ? body.size() : next_obj;
            std::string name = JsonString(body, obj, "name", limit);
            std::string lower = name;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
            if (lower.ends_with(".zip") &&
                (lower.find("windows") != std::string::npos || lower.find("win") != std::string::npos ||
                 lower.find("reclub3") != std::string::npos || lower.find("mc3") != std::string::npos)) {
                info.asset_name = name;
                info.asset_url = JsonString(body, obj, "browser_download_url", limit);
                info.asset_size = JsonUint(body, obj, "size", limit);
                if (lower.find("windows") != std::string::npos && lower.find("x64") != std::string::npos) break;
            }
            cursor = obj + 6;
        }
    }

    if (info.version.empty() || !IsNewer(info.version, kCurrentVersion)) {
        g_phase = Phase::UpToDate;
        return;
    }
    {
        std::lock_guard lock(g_mu);
        g_info = std::move(info);
    }
    LOGR("updater: update available %s -> %s", kCurrentVersion, g_info.version.c_str());
    g_phase = Phase::Available;
    g_open = true;  // Show popup automatically once when a newer release is detected
}

void DownloadWork() {
    Info info;
    {
        std::lock_guard lock(g_mu);
        info = g_info;
    }
    if (info.asset_url.empty()) {
        std::lock_guard lock(g_mu);
        g_error = IsPt() ? "Pacote Windows nao encontrado na release." : "Windows package not found in release.";
        g_phase = Phase::Failed;
        return;
    }
    g_done = 0;
    g_whole = info.asset_size;
    g_speed = 0;
    g_cancel = false;

    std::error_code ec;
    const fs::path tmp = app::ExeDir() / L"update_tmp";
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    const fs::path zip_path = tmp / L"update.zip";
    const fs::path extracted = tmp / L"extracted";

    if (!HttpDownloadFile(info.asset_url, zip_path)) {
        std::lock_guard lock(g_mu);
        g_error = g_cancel ? "" : (IsPt() ? "Falha ao baixar a atualizacao." : "Failed to download the update.");
        g_phase = g_cancel ? Phase::Available : Phase::Failed;
        fs::remove_all(tmp, ec);
        return;
    }
    g_phase = Phase::Extracting;
    if (!ExtractZip(zip_path, extracted)) {
        std::lock_guard lock(g_mu);
        g_error = IsPt() ? "Falha ao extrair a atualizacao." : "Failed to extract the update.";
        g_phase = Phase::Failed;
        fs::remove_all(tmp, ec);
        return;
    }
    fs::remove(zip_path, ec);

    // If zip wrapped everything inside a single top-level folder, unwrap it.
    fs::path payload = extracted;
    int entries = 0;
    fs::path only;
    for (const auto& e : fs::directory_iterator(extracted, ec)) {
        entries++;
        only = e.path();
    }
    if (entries == 1 && fs::is_directory(only, ec)) payload = only;

    if (!LaunchApplyScript(payload, tmp)) {
        std::lock_guard lock(g_mu);
        g_error = IsPt() ? "Nao foi possivel iniciar o aplicador da atualizacao."
                         : "Could not start the update installer script.";
        g_phase = Phase::Failed;
        return;
    }
    g_phase = Phase::ReadyToRestart;
    window::Leave();
}

void StartDownload() {
    if (g_phase == Phase::Downloading || g_phase == Phase::Extracting) return;
    g_phase = Phase::Downloading;
    std::thread(DownloadWork).detach();
}

}  // namespace

void Start() {
    if (ManagedByRecompLauncher()) {
        LOGR("updater: managed by RecompLauncher, skipping self-update check");
        return;
    }
    if (g_started.exchange(true)) return;
    g_phase = Phase::Checking;
    std::thread(CheckWork).detach();
}

void Cancel() { g_cancel = true; }

bool Open() { return g_open.load(); }

bool Available() {
    const Phase p = g_phase.load();
    return p == Phase::Available || p == Phase::Downloading || p == Phase::Extracting || p == Phase::Failed;
}

void Ask() {
    if (Available()) g_open = true;
}

void Button(float x, float y) {
    if (!Available()) return;
    Info info;
    {
        std::lock_guard lock(g_mu);
        info = g_info;
    }
    const bool pt = IsPt();
    const std::string label = (pt ? "ATUALIZAR v" : "UPDATE v") + info.version;
    if (ui::Button("##update_btn", {x, y}, S(178, 38), label, Look::Main)) Ask();
}

void Dialog() {
    static float shown = 0;
    const float step = ImGui::GetIO().DeltaTime * 7.0f;
    const bool open = g_open.load();
    shown = std::clamp(shown + (open ? step : -step), 0.0f, 1.0f);
    if (shown <= 0.0f) return;

    const Phase phase = g_phase.load();
    const bool busy = (phase == Phase::Downloading || phase == Phase::Extracting);
    if (!busy && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)))
        g_open = false;

    Info info;
    std::string err;
    {
        std::lock_guard lock(g_mu);
        info = g_info;
        err = g_error;
    }
    const bool pt = IsPt();
    const ImVec2 whole = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(whole);
    if (shown < 0.2f && open) ImGui::SetNextWindowFocus();
    const float ease = 1.0f - (1.0f - shown) * (1.0f - shown) * (1.0f - shown);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::Begin("##update_dialog", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, 0.74f}));
    const ImVec2 size = S(640, 410);
    const ImVec2 from{(whole.x - size.x) / 2, (whole.y - size.y) / 2 + S(24) * (1 - ease)};
    list->AddRectFilled(from, from + size, Paint({0.055f, 0.057f, 0.068f, 1}), S(12));
    list->AddRect(from, from + size, Paint(kAmber), S(12), 0, S(1.5f));
    const float x = from.x + S(32), inner = size.x - S(64);

    Write(list, kHeading, {x, from.y + S(24)}, Paint(kText), pt ? "Atualizacao disponivel" : "Update Available");
    const std::string ver_line = (pt ? "Versao atual: v" : "Current: v") + std::string(kCurrentVersion) +
                                 (pt ? "   ->   Nova versao: v" : "   ->   New: v") + info.version;
    Write(list, kStrong, {x, from.y + S(66)}, Paint(kAmber), ver_line);

    // Scrollable/trimmed release notes box
    const ImVec2 box_from{x, from.y + S(98)}, box_to{x + inner, from.y + S(278)};
    list->AddRectFilled(box_from, box_to, Paint({0.03f, 0.033f, 0.042f, 1}), S(8));
    list->AddRect(box_from, box_to, Paint(kLine), S(8));
    std::string notes =
        info.notes.empty() ? (pt ? "Melhorias e correcoes." : "Improvements and bug fixes.") : info.notes;
    if (notes.size() > 750) notes = notes.substr(0, 747) + "...";
    Write(list, kSmall, {box_from.x + S(14), box_from.y + S(12)}, Paint(kDim), notes, inner - S(28));

    const float y = from.y + size.y - S(68);
    ImGui::BeginDisabled(!open);
    if (busy) {
        const uint64_t done = g_done.load(), whole_b = g_whole.load();
        const float frac = phase == Phase::Extracting ? 1.0f : (whole_b ? float(double(done) / double(whole_b)) : 0.0f);
        std::string status;
        if (phase == Phase::Extracting) {
            status = pt ? "Extraindo atualizacao..." : "Extracting update...";
        } else {
            char buf[96];
            constexpr double kMb = 1 << 20;
            std::snprintf(buf, sizeof(buf), "%.1f / %.1f MB  (%.1f MB/s)", double(done) / kMb, double(whole_b) / kMb,
                          double(g_speed.load()) / kMb);
            status = buf;
        }
        Write(list, kSmall, {x, from.y + S(292)}, Paint(kText), status);
        Progress(list, {x, from.y + S(316)}, {inner, S(8)}, Ease("##upd_prog", frac, 8));
        if (ui::Button("##upd_cancel", {x, y}, S(160, 42), pt ? "Cancelar" : "Cancel", Look::Quiet)) {
            g_cancel = true;
        }
    } else if (phase == Phase::Failed) {
        WriteLine(list, kSmall, {x, from.y + S(300)}, Paint(kRed), err, inner);
        if (ui::Button("##upd_retry", {x, y}, S(190, 42), pt ? "Tentar novamente" : "Try Again", Look::Main)) {
            StartDownload();
        }
        if (!info.html_url.empty() &&
            ui::Button("##upd_web", {x + S(202), y}, S(180, 42), pt ? "Abrir GitHub" : "Open GitHub", Look::Plain)) {
            ShellExecuteW(nullptr, L"open", Utf8ToWide(info.html_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (ui::Button("##upd_later", {x + S(394), y}, S(182, 42), pt ? "Agora nao" : "Not Now", Look::Quiet)) {
            g_open = false;
        }
    } else {
        if (ui::Button("##upd_now", {x, y}, S(210, 42), pt ? "Atualizar agora" : "Update Now", Look::Main)) {
            StartDownload();
        }
        if (!info.html_url.empty() &&
            ui::Button("##upd_notes", {x + S(222), y}, S(170, 42), pt ? "Ver release" : "View Release", Look::Plain)) {
            ShellExecuteW(nullptr, L"open", Utf8ToWide(info.html_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (ui::Button("##upd_later", {x + S(404), y}, S(172, 42), pt ? "Agora nao" : "Not Now", Look::Quiet)) {
            g_open = false;
        }
    }
    ImGui::EndDisabled();
    ImGui::End();
    ImGui::PopStyleVar();
}

}  // namespace launcher::update_panel
