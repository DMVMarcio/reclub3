#include "launcher/files.h"

#include <windows.h>

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>

#include "core/log.h"
#include "launcher/window.h"

namespace fs = std::filesystem;

namespace launcher::files {

namespace {

struct Answer {
    std::vector<fs::path> files;
    std::atomic<bool> there = false;
};

// SDL asks the desktop (its portal, or zenity) and tells later, at the next events
std::vector<fs::path> Ask(const std::function<void(SDL_DialogFileCallback, void*, SDL_Window*)>& show) {
    Answer answer;
    show(
        [](void* to, const char* const* list, int) {
            auto& a = *static_cast<Answer*>(to);
            if (!list) LOGR("launcher: no window for files: %s", SDL_GetError());
            for (; list && *list; list++) a.files.emplace_back(*list);
            a.there = true;
        },
        &answer, static_cast<SDL_Window*>(SdlWindow(static_cast<HWND>(window::Handle()))));
    while (!answer.there) {
        SDL_PumpEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return std::move(answer.files);
}

fs::path TrashFolder() {
    const char* data = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    return (data && *data ? fs::path(data) : fs::path(home ? home : "/") / ".local/share") / "Trash";
}

std::string Encoded(const std::string& path) {  // as an address, which the trash's notes have it in
    std::string out;
    for (const unsigned char c : path) {
        if (std::isalnum(c) || std::string_view("-_.~/").find(char(c)) != std::string_view::npos) {
            out += char(c);
        } else {
            char code[4];
            std::snprintf(code, sizeof(code), "%%%02X", c);
            out += code;
        }
    }
    return out;
}

}  // namespace

std::vector<fs::path> Choose(Kind kind) {
    return Ask([kind](SDL_DialogFileCallback done, void* to, SDL_Window* over) {
        static constexpr SDL_DialogFileFilter kZip{"ZIP", "zip"}, kMusic{"MP3, OGG, WAV, FLAC", "mp3;ogg;wav;flac"};
        if (kind == Kind::Folder)
            SDL_ShowOpenFolderDialog(done, to, over, nullptr, true);
        else
            SDL_ShowOpenFileDialog(done, to, over, kind == Kind::Zip ? &kZip : &kMusic, 1, nullptr, true);
    });
}

fs::path SaveZip(const std::wstring& default_name) {
    const std::string name = fs::path(default_name).string();
    std::vector<fs::path> files = Ask([&name](SDL_DialogFileCallback done, void* to, SDL_Window* over) {
        static constexpr SDL_DialogFileFilter kZip{"ZIP", "zip"};
        SDL_ShowSaveFileDialog(done, to, over, &kZip, 1, name.empty() ? nullptr : name.c_str());
    });
    if (files.empty()) return {};
    if (!files[0].has_extension()) files[0] += ".zip";
    return files[0];
}

// The trash of the desktops, as freedesktop.org has it: the thing in files/, and in info/ where it came from
bool Recycle(const fs::path& folder) {
    std::error_code ec;
    const fs::path trash = TrashFolder(), from = fs::absolute(folder, ec).lexically_normal();
    fs::create_directories(trash / "files", ec);
    fs::create_directories(trash / "info", ec);
    std::string name = from.filename().string();
    if (name.empty()) name = from.parent_path().filename().string();
    std::string free = name;
    for (int i = 2; fs::exists(trash / "files" / free, ec) || fs::exists(trash / "info" / (free + ".trashinfo"), ec);
         i++)
        free = name + "." + std::to_string(i);
    const fs::path to = trash / "files" / free, note = trash / "info" / (free + ".trashinfo");
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char when[32];
    std::strftime(when, sizeof(when), "%Y-%m-%dT%H:%M:%S", &local);
    std::ofstream(note) << "[Trash Info]\nPath=" << Encoded(from.string()) << "\nDeletionDate=" << when << "\n";
    fs::rename(from, to, ec);
    if (ec) {  // on another disk
        ec.clear();
        fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
        if (ec) {
            std::error_code no;
            fs::remove_all(to, no);
            fs::remove(note, no);
            return false;
        }
        fs::remove_all(from, ec);
    }
    return !fs::exists(from, ec);
}

}  // namespace launcher::files
