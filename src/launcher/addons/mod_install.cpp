#include "launcher/addons/mod_install.h"

#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "common/mods.h"
#include "common/paths.h"
#include "core/log.h"
#include "launcher/addons/source.h"
#include "launcher/files.h"

namespace fs = std::filesystem;

namespace launcher::mod_install {

namespace {

using File = source::Source::File;

struct Shared {
    std::mutex lock;
    State state;
    std::deque<fs::path> waiting, came;
    bool running = false, cancel = false;
};
Shared g;

bool Went(uint64_t bytes) {  // false once the player gave up
    std::lock_guard lock(g.lock);
    g.state.done += bytes;
    return !g.cancel;
}

fs::path Part() { return mods::Into() / L".installing"; }

// the paths of its files in the mod, without the folders an archive has around it
std::vector<fs::path> Names(const std::vector<File>& files) {
    std::vector<fs::path> names;
    for (const File& file : files) names.push_back(file.name);
    if (const fs::path around = mods::Wrapping(names); !around.empty())
        for (fs::path& name : names) name = name.lexically_relative(around);
    return names;
}

Fault Copy(source::Source& from) {
    const std::vector<File> files = from.List();
    if (files.empty()) return Fault::Unreadable;
    const std::vector<fs::path> names = Names(files);
    if (!mods::Judge(names).Any()) return Fault::Nothing;
    uint64_t whole = 0;
    for (const File& file : files) whole += file.size;
    const fs::path part = Part();
    std::error_code ec;
    fs::remove_all(part, ec);
    fs::create_directories(part, ec);
    if (ec) return Fault::Write;
    if (fs::space(part, ec).available < whole + (64 << 20)) return Fault::NoRoom;
    {
        std::lock_guard lock(g.lock);
        g.state.whole = whole;
    }
    for (size_t i = 0; i < files.size(); i++) {
        fs::create_directories((part / names[i]).parent_path(), ec);
        if (ec) return Fault::Write;
        if (!from.Copy(files[i], part / names[i], Went)) return Fault::Unreadable;
    }
    return Fault::None;
}

void One(const fs::path& from) {
    Fault fault = Copy(*source::Open(from));
    std::error_code ec;
    const fs::path to = files::Free(mods::Into(), files::Plain(paths::From(files::NameOf(from)).wstring()));
    if (fault == Fault::None && Went(0)) {
        fs::rename(Part(), to, ec);
        if (ec) fault = Fault::Write;
        mods::Convert(to);  // here, or the list would stop the window for it
    }
    const bool given_up = !Went(0);
    if (fault != Fault::None || given_up) fs::remove_all(Part(), ec);
    LOGR("launcher: mod %s: %s", paths::Utf8(from.filename()).c_str(),
         fault == Fault::None      ? given_up ? "given up" : "installed"
         : fault == Fault::Nothing ? "nothing of the game"
                                   : "not installed");
    std::lock_guard lock(g.lock);
    g.state = {.fault = given_up ? Fault::None : fault, .name = g.state.name};
    if (fault == Fault::None && !given_up) g.came.push_back(to);
}

void Work() {
    for (;;) {
        fs::path from;
        {
            std::lock_guard lock(g.lock);
            if (g.waiting.empty() || g.cancel || g.state.fault != Fault::None) {
                g.waiting.clear();
                g.running = false;
                return;
            }
            from = std::move(g.waiting.front());
            g.waiting.pop_front();
            g.state = {.name = files::NameOf(from)};
        }
        One(from);
    }
}

}  // namespace

bool Holds(const fs::path& from) {
    const mods::Contents has = mods::Judge(Names(source::Open(from)->List()));
    return has.files || has.ps2_models || has.ps2_texts;
}

void CleanUp() {
    std::error_code ec;
    if (!Busy()) fs::remove_all(Part(), ec);
}

void Add(const fs::path& from) {
    std::lock_guard lock(g.lock);
    g.waiting.push_back(from);
    if (std::exchange(g.running, true)) return;
    g.cancel = false;
    g.state = {.name = files::NameOf(from)};
    std::thread(Work).detach();
}

void Cancel() {
    std::lock_guard lock(g.lock);
    g.cancel = g.running;
}

void Dismiss() {
    std::lock_guard lock(g.lock);
    if (!g.running) g.state = {};
}

State Now() {
    std::lock_guard lock(g.lock);
    return g.state;
}

bool Busy() {
    std::lock_guard lock(g.lock);
    return g.running;
}

fs::path TakeInstalled() {
    std::lock_guard lock(g.lock);
    if (g.came.empty()) return {};
    fs::path first = std::move(g.came.front());
    g.came.pop_front();
    return first;
}

}  // namespace launcher::mod_install
