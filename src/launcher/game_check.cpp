#include "launcher/game_check.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>

#include <atomic>
#include <thread>

namespace launcher::game_check {

namespace {

std::atomic<bool> g_known = false, g_looking = false;
std::atomic<app::GameThere> g_there = app::GameThere::No;

}  // namespace

void Look() {
    if (g_looking.exchange(true)) return;
    std::thread([] {
        g_there = app::LookForGame();
        g_known = true;
        g_looking = false;
    }).detach();
}

bool Known() { return g_known; }
app::GameThere Get() { return g_there; }

void OpenFolder() {
    std::filesystem::path folder = app::AssetsFolder();
    if (folder.empty()) {
        folder = app::ExeDir() / L"assets";
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
    }
    ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace launcher::game_check
