#include "launcher/addons/music_install.h"

#include <algorithm>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "common/addon_folders.h"
#include "common/music/library.h"
#include "common/music/song_file.h"
#include "common/paths.h"
#include "core/log.h"
#include "launcher/files.h"

namespace fs = std::filesystem;

namespace launcher::music_install {

namespace {

constexpr const wchar_t* kPart = L".installing";

struct Job {
    fs::path from, root;  // root: the folder of music it goes into
    bool link = false;
};
struct Shared {
    std::mutex lock;
    State state;
    std::deque<Job> waiting;
    std::deque<Came> came;
    bool running = false, cancel = false;
};
Shared g;

bool Went(uint64_t bytes) {  // false once the player gave up
    std::lock_guard lock(g.lock);
    g.state.done += bytes;
    return !g.cancel;
}

// the songs of a folder, of this many files at most
std::vector<fs::path> SongsOf(const fs::path& folder, size_t most, bool first = false) {
    std::vector<fs::path> out;
    std::error_code ec;
    constexpr auto kSkip = fs::directory_options::skip_permission_denied;
    for (fs::recursive_directory_iterator it(folder, kSkip, ec);
         !ec && most && it != fs::recursive_directory_iterator(); it.increment(ec), most--) {
        if (!song_file::IsSong(it->path())) continue;
        out.push_back(it->path());
        if (first) break;
    }
    return out;
}

bool CopyOne(const fs::path& from, const fs::path& to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    std::vector<char> piece(1 << 18);
    while (in.read(piece.data(), std::streamsize(piece.size())) || in.gcount()) {
        out.write(piece.data(), in.gcount());
        if (!out || !Went(uint64_t(in.gcount()))) return false;
    }
    out.close();
    return in.eof() && out;
}

Fault Room(const fs::path& root, uint64_t whole) {
    std::error_code ec;
    fs::create_directories(root, ec);
    if (ec) return Fault::Write;
    {
        std::lock_guard lock(g.lock);
        g.state.whole = whole;
    }
    return fs::space(root, ec).available < whole + (64 << 20) ? Fault::NoRoom : Fault::None;
}

// one song, beside the folders. The same one again is left as it is
Fault CopySong(const Job& job, const fs::path& part) {
    std::error_code ec;
    const uint64_t size = fs::file_size(job.from, ec);
    if (ec) return Fault::Write;
    if (const fs::path there = job.root / job.from.filename();
        fs::exists(there, ec) && fs::file_size(there, ec) == size)
        return Fault::None;
    if (const Fault fault = Room(job.root, size); fault != Fault::None) return fault;
    if (!CopyOne(job.from, part)) return Fault::Write;
    fs::rename(part, files::Free(job.root, job.from.stem().wstring(), job.from.extension().wstring()), ec);
    return ec ? Fault::Write : Fault::None;
}

// a folder's songs, in the folders they are in
Fault CopyFolder(const Job& job, const fs::path& part, fs::path& to) {
    const std::vector<fs::path> songs = SongsOf(job.from, size_t(-1));
    if (songs.empty()) return Fault::NoSongs;
    std::error_code ec;
    uint64_t whole = 0;
    for (const fs::path& song : songs) whole += fs::file_size(song, ec);
    if (const Fault fault = Room(job.root, whole); fault != Fault::None) return fault;
    for (const fs::path& song : songs) {
        const fs::path at = part / song.lexically_relative(job.from);
        fs::create_directories(at.parent_path(), ec);
        if (ec || !CopyOne(song, at)) return Fault::Write;
    }
    to = files::Free(job.root, paths::From(files::NameOf(job.from)).wstring());
    fs::rename(part, to, ec);
    return ec ? Fault::Write : Fault::None;
}

void One(const Job& job) {
    std::error_code ec;
    const bool folder = fs::is_directory(job.from, ec);
    const fs::path part = job.root / kPart;
    fs::path to = folder && job.link ? job.from : job.root;
    Fault fault = Fault::None;
    if (!folder) {
        fault = CopySong(job, part);
    } else if (job.link) {
        if (SongsOf(job.from, size_t(-1), true).empty()) fault = Fault::NoSongs;
    } else {
        fs::remove_all(part, ec);
        fault = CopyFolder(job, part, to);
    }
    fs::remove_all(part, ec);
    const bool given_up = !Went(0);
    LOGR("launcher: music %s: %s", paths::Utf8(job.from.filename()).c_str(),
         given_up                  ? "given up"
         : fault == Fault::None    ? folder && job.link ? "used from where it is" : "copied"
         : fault == Fault::NoSongs ? "no songs"
                                   : "not copied");
    std::lock_guard lock(g.lock);
    g.state = {.fault = given_up ? Fault::None : fault};
    if (!given_up && fault == Fault::None) g.came.push_back({to, folder && job.link});
}

void Work() {
    for (;;) {
        Job job;
        {
            std::lock_guard lock(g.lock);
            if (g.waiting.empty() || g.cancel || g.state.fault != Fault::None) {
                g.waiting.clear();
                g.running = false;
                return;
            }
            job = std::move(g.waiting.front());
            g.waiting.pop_front();
            g.state = {.name = files::NameOf(job.from)};
        }
        One(job);
    }
}

}  // namespace

void CleanUp() {
    std::error_code ec;
    if (Busy()) return;
    for (const addon_folders::Folder& folder : addon_folders::All())
        if (folder.there) fs::remove_all(folder.path / "music" / kPart, ec);
}

void Add(const fs::path& from, bool link) {
    std::lock_guard lock(g.lock);
    g.waiting.push_back({from, music_library::Into(), link});
    if (std::exchange(g.running, true)) return;
    g.cancel = false;
    g.state = {.name = files::NameOf(from)};
    std::thread(Work).detach();
}

bool Holds(const fs::path& folder) {
    constexpr size_t kQuick = 2000;  // files
    return !SongsOf(folder, kQuick, true).empty();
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

Came TakeInstalled() {
    std::lock_guard lock(g.lock);
    if (g.came.empty()) return {};
    Came first = std::move(g.came.front());
    g.came.pop_front();
    return first;
}

}  // namespace launcher::music_install
