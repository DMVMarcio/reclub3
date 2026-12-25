#include "launcher/download.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "common/library.h"
#include "core/log.h"

#ifdef MC3_DLSS
#include <bcrypt.h>
#include <winhttp.h>
#endif

namespace launcher::download {

namespace {

std::atomic<Phase> g_phase = Phase::Idle;
std::atomic<uint64_t> g_done = 0, g_whole = 0;
std::atomic<float> g_speed = 0;
std::atomic<bool> g_cancel = false;

#ifdef MC3_DLSS

struct Closer {
    HINTERNET handle = nullptr;
    ~Closer() {
        if (handle) WinHttpCloseHandle(handle);
    }
};

class Sha256 {
public:
    Sha256() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash_, nullptr, 0, nullptr, 0, 0); }
    ~Sha256() { BCryptDestroyHash(hash_); }
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    void Add(std::vector<char>& data, DWORD size) {
        BCryptHashData(hash_, reinterpret_cast<PUCHAR>(data.data()), size, 0);
    }
    std::string Hex() {
        UCHAR digest[32] = {};
        BCryptFinishHash(hash_, digest, sizeof(digest), 0);
        std::string hex;
        for (UCHAR b : digest) hex += {"0123456789abcdef"[b >> 4], "0123456789abcdef"[b & 15]};
        return hex;
    }

private:
    BCRYPT_HASH_HANDLE hash_ = nullptr;
};

std::wstring Wide(const char* text) { return {text, text + std::strlen(text)}; }

bool Fetch(const std::filesystem::path& to) {
    constexpr int kWait = 15000;  // ms
    Closer session{WinHttpOpen(L"launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.handle) return false;
    WinHttpSetTimeouts(session.handle, kWait, kWait, kWait, kWait);
    Closer host{WinHttpConnect(session.handle, Wide(MC3_DLSS_HOST).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!host.handle) return false;
    Closer request{WinHttpOpenRequest(host.handle, L"GET", Wide(MC3_DLSS_PATH).c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.handle || !WinHttpSendRequest(request.handle, nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.handle, nullptr))
        return false;
    DWORD status = 0, length = 0, size = sizeof(DWORD);
    WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size,
                        nullptr);
    if (status != 200) {
        LOGR("launcher: DLSS, the server answered %lu", status);
        return false;
    }
    size = sizeof(DWORD);
    if (WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &length,
                            &size, nullptr))
        g_whole = length;
    g_phase = Phase::Loading;
    std::ofstream file(to, std::ios::binary);
    Sha256 hash;
    std::vector<char> data(1 << 16);
    auto start = std::chrono::steady_clock::now();
    for (DWORD got = 0;;) {
        if (g_cancel || !WinHttpReadData(request.handle, data.data(), DWORD(data.size()), &got)) return false;
        if (!got) break;
        hash.Add(data, got);
        if (!file.write(data.data(), got)) return false;
        g_done += got;
        g_speed = float(g_done) /
                  std::max(std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count(), 0.1f);
    }
    g_phase = Phase::Checking;
    file.close();
    if (!file) return false;
    bool same = hash.Hex() == MC3_DLSS_SHA256;
    if (!same) LOGR("launcher: DLSS, not the file expected");
    return same;
}

void Work() {
    std::filesystem::path to = library::Folder() / kLibrary, part = to;
    part += L".part";
    bool ok = Fetch(part) && MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
    std::error_code ec;
    if (!ok) std::filesystem::remove(part, ec);
    LOGR("launcher: DLSS %s", ok ? "downloaded" : g_cancel ? "given up" : "not downloaded");
    g_phase = ok ? Phase::Done : g_cancel ? Phase::Idle : Phase::Failed;
}

#endif

}  // namespace

bool Installed() {
    static ULONGLONG next = 0;
    static bool there = false;
    if (ULONGLONG now = GetTickCount64(); now >= next || (!there && g_phase == Phase::Done)) {
        next = now + 1000;
        std::error_code ec;
        there = std::filesystem::exists(library::Folder() / kLibrary, ec);
    }
    return there;
}

void Start() {
#ifdef MC3_DLSS
    Phase phase = g_phase;
    if (phase == Phase::Connecting || phase == Phase::Loading || phase == Phase::Checking) return;
    g_done = g_whole = 0;
    g_speed = 0;
    g_cancel = false;
    g_phase = Phase::Connecting;
    std::thread(Work).detach();
#endif
}

void Cancel() { g_cancel = true; }

Progress Now() { return {g_phase, g_done, g_whole, g_speed}; }

void ShowLicense() {
#ifdef MC3_DLSS
    ShellExecuteW(nullptr, L"open", Wide(MC3_DLSS_LICENSE).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
}

}  // namespace launcher::download
