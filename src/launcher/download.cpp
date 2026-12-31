#include "launcher/download.h"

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
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "common/library.h"
#include "core/log.h"
#include "launcher/hardware.h"
#include "upscale/dlss_frames.h"

#ifdef MC3_DLSS
#include <bcrypt.h>
#include <winhttp.h>
#endif
#ifdef MC3_DLSS_FRAMES
#include <miniz.h>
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
    void Add(const void* data, size_t size) {
        BCryptHashData(hash_, static_cast<PUCHAR>(const_cast<void*>(data)), ULONG(size), 0);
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

struct Source {
    const char *host, *path;
    uint64_t from = 0, size = 0;  // the part of the file wanted, all of it when the size is 0
};

// each piece as it comes goes to `take`, which may refuse it
template <class Take>
bool Fetch(const Source& source, Take take) {
    constexpr int kWait = 15000;  // ms
    Closer session{WinHttpOpen(L"launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.handle) return false;
    WinHttpSetTimeouts(session.handle, kWait, kWait, kWait, kWait);
    Closer host{WinHttpConnect(session.handle, Wide(source.host).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!host.handle) return false;
    Closer request{WinHttpOpenRequest(host.handle, L"GET", Wide(source.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    std::wstring range;
    if (source.size)
        range = L"Range: bytes=" + std::to_wstring(source.from) + L"-" + std::to_wstring(source.from + source.size - 1);
    if (!request.handle ||
        !WinHttpSendRequest(request.handle, source.size ? range.c_str() : nullptr, DWORD(range.size()), nullptr, 0, 0,
                            0) ||
        !WinHttpReceiveResponse(request.handle, nullptr))
        return false;
    DWORD status = 0, length = 0, size = sizeof(DWORD);
    WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size,
                        nullptr);
    if (status != (source.size ? 206u : 200u)) {
        LOGR("launcher: DLSS, the server answered %lu", status);
        return false;
    }
    size = sizeof(DWORD);
    if (WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &length,
                            &size, nullptr))
        g_whole = g_done + length;
    g_phase = Phase::Loading;
    std::vector<char> data(1 << 16);
    auto start = std::chrono::steady_clock::now();
    const uint64_t before = g_done;
    for (DWORD got = 0;;) {
        if (g_cancel || !WinHttpReadData(request.handle, data.data(), DWORD(data.size()), &got)) return false;
        if (!got) return true;
        if (!take(data.data(), size_t(got))) return false;
        g_done += got;
        g_speed = float(g_done - before) /
                  std::max(std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count(), 0.1f);
    }
}

bool Expected(Sha256& hash, const char* hex) {
    const bool same = hash.Hex() == hex;
    if (!same) LOGR("launcher: DLSS, not the file expected");
    return same;
}

// `write` fills the file beside its place; it only goes there when that went well
template <class Write>
bool Put(const wchar_t* name, Write write) {
    const std::filesystem::path to = library::Folder() / name, part = to.wstring() + L".part";
    bool ok = false;
    {
        std::ofstream file(part, std::ios::binary);
        ok = write(file);
        file.close();
        ok = ok && file;
    }
    ok = ok && MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
    std::error_code ec;
    if (!ok) std::filesystem::remove(part, ec);
    return ok;
}

bool GetEnlarging() {
    return Put(kLibrary, [](std::ofstream& file) {
        Sha256 hash;
        const bool whole = Fetch({MC3_DLSS_HOST, MC3_DLSS_PATH}, [&](const char* data, size_t size) {
            hash.Add(data, size);
            return bool(file.write(data, std::streamsize(size)));
        });
        g_phase = whole ? Phase::Checking : g_phase.load();
        return whole && Expected(hash, MC3_DLSS_SHA256);
    });
}

#ifdef MC3_DLSS_FRAMES
// Streamline's release is one archive of 276 MB. Its six files of use lie close together in it, each packed by itself:
// that part alone is fetched, and they are unpacked from it. Where each begins and how long it is, packed and not, as
// the archive's own directory has it
constexpr const char* kArchive = "/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip";
struct Packed {
    const wchar_t* name;
    uint64_t at;
    uint32_t size, whole;
    const char* sha256;
};
constexpr Packed kPacked[] = {
    {L"nvngx_dlssg.dll", 54977042, 3740014, 7506544,
     "8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7"},
    {L"sl.common.dll", 58724780, 390611, 843904, "38eea3b4209afc455636ea372b5933d65fcc13becec6c84d101dcfc4d8648f75"},
    {L"sl.dlss_g.dll", 59659917, 291415, 637056, "3ed9538df724993bea8a050195a6a78b9c8c8a566d5b05ade477aab3c390e90f"},
    {L"sl.interposer.dll", 60146399, 284521, 652928,
     "b1d7395aebd7b9722841d64dcf7433680020b6a8e421f851c16d5ba0c2182edf"},
    {L"sl.pcl.dll", 61120315, 167273, 360064, "5698c38e722318681f215c9fe68e45b9bedd51378acc699d8eee26e961e57770"},
    {L"sl.reflex.dll", 61287639, 180986, 388736, "443577e869352436ff7ec8f4d9c90418d3e95368436ce219261e0f4f07a38122"},
};
constexpr uint64_t kFirst = kPacked[0].at, kPart = std::end(kPacked)[-1].at + std::end(kPacked)[-1].size - kFirst;

bool GetFrames() {
    std::vector<char> part;
    part.reserve(size_t(kPart));
    const bool whole = Fetch({"github.com", kArchive, kFirst, kPart}, [&](const char* data, size_t size) {
        part.insert(part.end(), data, data + size);
        return part.size() <= kPart;
    });
    if (!whole || part.size() != kPart) return false;
    g_phase = Phase::Checking;
    return std::ranges::all_of(kPacked, [&](const Packed& p) {
        std::vector<char> file(p.whole);
        Sha256 hash;
        const size_t made =
            tinfl_decompress_mem_to_mem(file.data(), file.size(), part.data() + (p.at - kFirst), p.size, 0);
        if (made != p.whole) return false;
        hash.Add(file.data(), file.size());
        return Expected(hash, p.sha256) && Put(p.name, [&](std::ofstream& to) {
                   return bool(to.write(file.data(), std::streamsize(file.size())));
               });
    });
}
#endif

bool WantsFrames() { return hardware::Get().frames && !dlss_frames::Installed(); }

void Work(bool enlarging_there) {
    bool ok = enlarging_there || GetEnlarging();
#ifdef MC3_DLSS_FRAMES
    if (ok && WantsFrames()) ok = GetFrames();
#endif
    LOGR("launcher: DLSS %s", ok ? "downloaded" : g_cancel ? "given up" : "not downloaded");
    g_phase = ok ? Phase::Done : g_cancel ? Phase::Idle : Phase::Failed;
}

#endif

}  // namespace

bool Complete() {
#ifdef MC3_DLSS_FRAMES
    if (hardware::Get().frames && !dlss_frames::Installed()) return false;
#endif
    return Installed();
}

int Megabytes() { return (Installed() ? 0 : 59) + (Complete() ? 0 : hardware::Get().frames ? 6 : 0); }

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
    std::thread(Work, Installed()).detach();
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
