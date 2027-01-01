#include "launcher/updater.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "launcher/https.h"
#include "launcher/update_package.h"
#include "launcher/window.h"
#include "launcher/words.h"
#include "menu/ui.h"

using namespace ui;

namespace launcher::update_panel {

namespace {

namespace fs = std::filesystem;

enum class Phase { Idle, Checking, Available, Downloading, Extracting, ReadyToRestart, Failed, UpToDate };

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
https::Transfer g_transfer;

std::string Agent() { return std::string("ReClub3/") + kCurrentVersion; }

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

void CheckWork() {
    std::string body;
    uint32_t status = 0;
    if (!https::Get(kRepoApiHost, kRepoApiPath, Agent(), body, status)) {
        if (status == 404)
            LOGR("updater: no GitHub release published yet");
        else if (status)
            LOGR("updater: GitHub API returned HTTP %u", status);
        g_phase = Phase::UpToDate;
        return;
    }
    Info info;
    info.tag = JsonString(body, 0, "tag_name");
    info.version = NormalizeVersion(info.tag);
    info.notes = JsonString(body, 0, "body");
    info.html_url = JsonString(body, 0, "html_url");

    // the file made for this system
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
            if (const auto fit = update_package::FitOf(lower); fit != update_package::Fit::None) {
                info.asset_name = name;
                info.asset_url = JsonString(body, obj, "browser_download_url", limit);
                info.asset_size = JsonUint(body, obj, "size", limit);
                if (fit == update_package::Fit::Yes) break;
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
        g_error = words::Get(words::UpdateNoPackage);
        g_phase = Phase::Failed;
        return;
    }
    g_transfer.done = 0;
    g_transfer.whole = info.asset_size;
    g_transfer.speed = 0;
    g_transfer.cancel = false;

    std::error_code ec;
    const fs::path tmp = app::ExeDir() / L"update_tmp";
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    const fs::path package = tmp / update_package::kFile;
    const fs::path extracted = tmp / L"extracted";

    if (!https::Download(info.asset_url, Agent(), package, g_transfer)) {
        std::lock_guard lock(g_mu);
        g_error = g_transfer.cancel ? "" : words::Get(words::UpdateNoDownload);
        g_phase = g_transfer.cancel ? Phase::Available : Phase::Failed;
        fs::remove_all(tmp, ec);
        return;
    }
    g_phase = Phase::Extracting;
    if (!update_package::Extract(package, extracted, g_transfer.cancel)) {
        std::lock_guard lock(g_mu);
        g_error = words::Get(words::UpdateNoExtract);
        g_phase = Phase::Failed;
        fs::remove_all(tmp, ec);
        return;
    }
    fs::remove(package, ec);

    // If the package wrapped everything inside a single top-level folder, unwrap it.
    fs::path payload = extracted;
    int entries = 0;
    fs::path only;
    for (const auto& e : fs::directory_iterator(extracted, ec)) {
        entries++;
        only = e.path();
    }
    if (entries == 1 && fs::is_directory(only, ec)) payload = only;

    if (!update_package::Apply(payload, tmp)) {
        std::lock_guard lock(g_mu);
        g_error = words::Get(words::UpdateNoStart);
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

void Cancel() { g_transfer.cancel = true; }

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
    const std::string label = words::With(words::UpdateOffer, "v" + info.version);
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

    Write(list, kHeading, {x, from.y + S(24)}, Paint(kText), words::Get(words::UpdateTitle));
    const std::string ver_line = words::With(words::UpdateCurrent, "v" + std::string(kCurrentVersion)) + "   ->   " +
                                 words::With(words::UpdateNew, "v" + info.version);
    Write(list, kStrong, {x, from.y + S(66)}, Paint(kAmber), ver_line);

    // Scrollable/trimmed release notes box
    const ImVec2 box_from{x, from.y + S(98)}, box_to{x + inner, from.y + S(278)};
    list->AddRectFilled(box_from, box_to, Paint({0.03f, 0.033f, 0.042f, 1}), S(8));
    list->AddRect(box_from, box_to, Paint(kLine), S(8));
    std::string notes = info.notes.empty() ? words::Get(words::UpdateNoNotes) : info.notes;
    if (notes.size() > 750) notes = notes.substr(0, 747) + "...";
    Write(list, kSmall, {box_from.x + S(14), box_from.y + S(12)}, Paint(kDim), notes, inner - S(28));

    const float y = from.y + size.y - S(68);
    ImGui::BeginDisabled(!open);
    if (busy) {
        const uint64_t done = g_transfer.done.load(), whole_b = g_transfer.whole.load();
        const float frac = phase == Phase::Extracting ? 1.0f : (whole_b ? float(double(done) / double(whole_b)) : 0.0f);
        std::string status;
        if (phase == Phase::Extracting) {
            status = words::Get(words::UpdateExtracting);
        } else {
            char buf[96];
            constexpr double kMb = 1 << 20;
            std::snprintf(buf, sizeof(buf), "%.1f / %.1f MB  (%.1f MB/s)", double(done) / kMb, double(whole_b) / kMb,
                          double(g_transfer.speed.load()) / kMb);
            status = buf;
        }
        Write(list, kSmall, {x, from.y + S(292)}, Paint(kText), status);
        Progress(list, {x, from.y + S(316)}, {inner, S(8)}, Ease("##upd_prog", frac, 8));
        if (ui::Button("##upd_cancel", {x, y}, S(160, 42), words::Get(words::Cancel), Look::Quiet)) {
            g_transfer.cancel = true;
        }
    } else if (phase == Phase::Failed) {
        WriteLine(list, kSmall, {x, from.y + S(300)}, Paint(kRed), err, inner);
        if (ui::Button("##upd_retry", {x, y}, S(190, 42), words::Get(words::TryAgain), Look::Main)) {
            StartDownload();
        }
        if (!info.html_url.empty() &&
            ui::Button("##upd_web", {x + S(202), y}, S(180, 42), words::Get(words::UpdateWeb), Look::Plain)) {
            ShellExecuteW(nullptr, L"open", Utf8ToWide(info.html_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (ui::Button("##upd_later", {x + S(394), y}, S(182, 42), words::Get(words::UpdateLater), Look::Quiet)) {
            g_open = false;
        }
    } else {
        if (ui::Button("##upd_now", {x, y}, S(210, 42), words::Get(words::UpdateNow), Look::Main)) {
            StartDownload();
        }
        if (!info.html_url.empty() &&
            ui::Button("##upd_notes", {x + S(222), y}, S(170, 42), words::Get(words::UpdateNotes), Look::Plain)) {
            ShellExecuteW(nullptr, L"open", Utf8ToWide(info.html_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (ui::Button("##upd_later", {x + S(404), y}, S(172, 42), words::Get(words::UpdateLater), Look::Quiet)) {
            g_open = false;
        }
    }
    ImGui::EndDisabled();
    ImGui::End();
    ImGui::PopStyleVar();
}

}  // namespace launcher::update_panel
