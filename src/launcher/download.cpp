#include "launcher/download.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>

#include <filesystem>
#include <thread>

#include "common/library.h"
#include "core/log.h"
#include "launcher/dlss_files.h"
#include "launcher/hardware.h"
#include "upscale/dlss.h"

namespace launcher::download {

namespace {

dlss_files::Work g_work;

#ifdef MC3_DLSS
bool WantsFrames() { return hardware::Get().frames && !dlss_files::FramesThere(); }

void Run(bool enlarging_there) {
    bool ok = enlarging_there || dlss_files::GetEnlarging(g_work);
    if (ok && WantsFrames()) ok = dlss_files::GetFrames(g_work);
    LOGR("launcher: DLSS %s", ok ? "downloaded" : g_work.cancel ? "given up" : "not downloaded");
    g_work.phase = ok ? Phase::Done : g_work.cancel ? Phase::Idle : Phase::Failed;
}
#else
bool WantsFrames() { return false; }
#endif

}  // namespace

bool Complete() { return Installed() && !WantsFrames(); }

int Megabytes() { return (Installed() ? 0 : 59) + (Complete() ? 0 : hardware::Get().frames ? 6 : 0); }

bool Installed() {
    static ULONGLONG next = 0;
    static bool there = false;
    if (ULONGLONG now = GetTickCount64(); now >= next || (!there && g_work.phase == Phase::Done)) {
        next = now + 1000;
        std::error_code ec;
        there = std::filesystem::exists(library::Folder() / dlss::kLibrary, ec);
    }
    return there;
}

void Start() {
#ifdef MC3_DLSS
    Phase phase = g_work.phase;
    if (phase == Phase::Connecting || phase == Phase::Loading || phase == Phase::Checking) return;
    g_work.done = g_work.whole = 0;
    g_work.speed = 0;
    g_work.cancel = false;
    g_work.phase = Phase::Connecting;
    std::thread(Run, Installed()).detach();
#endif
}

void Cancel() { g_work.cancel = true; }

Progress Now() { return {g_work.phase, g_work.done, g_work.whole, g_work.speed}; }

void ShowLicense() {
#ifdef MC3_DLSS
    ShellExecuteW(nullptr, L"open", L"https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt", nullptr, nullptr,
                  SW_SHOWNORMAL);
#endif
}

}  // namespace launcher::download
