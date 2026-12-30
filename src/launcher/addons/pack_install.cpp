#include "launcher/addons/pack_install.h"

#include <algorithm>
#include <cwctype>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/addon_folders.h"
#include "common/paths.h"
#include "common/texture_packs.h"
#include "core/log.h"
#include "gpu/texturedumper.h"
#include "launcher/addons/source.h"
#include "launcher/files.h"

namespace fs = std::filesystem;

namespace launcher::pack_install {

namespace {

using File = source::Source::File;

struct Job {
    fs::path from, root;  // root: the folder of packs it goes into
    Way way = Way::Copy;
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

std::wstring Lower(std::wstring text) {
    std::ranges::transform(text, text.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return text;
}

bool IsPicture(const fs::path& file) { return !gpu::texturedumper::UsesOf(file).empty(); }

// The name a file is kept under, empty for one that is left out. Only its own name counts, never its folders: an
// archive cannot write anywhere else
std::wstring Keeps(const fs::path& file) {
    if (IsPicture(file)) return file.filename().wstring();
    const std::wstring name = Lower(file.filename().wstring()), ending = Lower(file.extension().wstring());
    if (name == L"pack.toml" || name == L"cover.png" || name == L"cover.jpg") return name;
    return ending == L".txt" || ending == L".md" ? file.filename().wstring() : L"";  // credits, a licence
}

Fault Install(source::Source& from, const fs::path& part) {
    std::vector<File> files = from.List();
    if (files.empty()) return Fault::Unreadable;
    // PCSX2's packs keep other choices beside this folder, under the same names: the first one is taken
    std::ranges::stable_partition(files, [](const File& f) {
        return std::ranges::any_of(f.name, [](const auto& part) { return Lower(part.wstring()) == L"replacements"; });
    });
    std::vector<std::pair<File, std::wstring>> taken;
    std::unordered_set<std::wstring> names;
    uint64_t whole = 0;
    bool pictures = false;
    for (File& file : files) {
        std::wstring name = Keeps(file.name);
        if (name.empty() || !names.insert(Lower(name)).second) continue;
        pictures |= IsPicture(file.name);
        whole += file.size;
        taken.emplace_back(std::move(file), std::move(name));
    }
    if (!pictures) return Fault::NoPictures;
    std::error_code ec;
    fs::remove_all(part, ec);
    fs::create_directories(part, ec);
    if (ec) return Fault::Write;
    if (fs::space(part, ec).available < whole + (64 << 20)) return Fault::NoRoom;
    {
        std::lock_guard lock(g.lock);
        g.state.whole = whole;
        g.state.phase = Phase::Copying;
    }
    for (const auto& [file, name] : taken)
        if (!from.Copy(file, part / name, Went)) return Fault::Unreadable;
    return Fault::None;
}

// one used where it is only has to be a pack
Fault Check(const fs::path& folder) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
        if (!Went(0) || IsPicture(it->path())) return Fault::None;
    return ec ? Fault::Unreadable : Fault::NoPictures;
}

constexpr const wchar_t* kPart = L".installing";

// a copy of the pack in a folder of its own, `to`
Fault Copy(const Job& job, fs::path& to) {
    const fs::path part = job.root / kPart, &from = job.from;
    std::error_code ec;
    const bool folder = fs::is_directory(from, ec);
    Fault fault = Install(*source::Open(from), part);
    to = files::Free(job.root, folder ? texture_packs::NameOf(from) : from.stem().wstring());
    if (fault == Fault::None && Went(0)) {
        fs::rename(part, to, ec);
        if (ec) fault = Fault::Write;
    }
    if (fault != Fault::None || !Went(0)) fs::remove_all(part, ec);
    return fault;
}

void One(const Job& job) {
    fs::path to = job.from;
    const Fault fault = job.way == Way::Link ? Check(job.from) : Copy(job, to);
    const bool given_up = !Went(0);
    LOGR("launcher: texture pack %s: %s", paths::Utf8(job.from.filename()).c_str(),
         given_up                     ? "given up"
         : fault == Fault::None       ? job.way == Way::Link ? "used from where it is" : "installed"
         : fault == Fault::NoPictures ? "no pictures of the game"
                                      : "not installed");
    std::lock_guard lock(g.lock);
    g.state.phase = given_up ? Phase::Idle : fault == Fault::None ? Phase::Done : Phase::Failed;
    g.state.fault = given_up ? Fault::None : fault;
    if (g.state.phase == Phase::Done) g.came.push_back({to, job.way});
}

std::string NameOf(const fs::path& from) {
    std::error_code ec;
    return paths::Utf8(fs::is_directory(from, ec) ? fs::path(texture_packs::NameOf(from)) : from.stem());
}

void Work() {
    for (;;) {
        Job job;
        {
            std::lock_guard lock(g.lock);
            if (g.waiting.empty() || g.cancel || g.state.phase == Phase::Failed) {
                g.waiting.clear();
                g.running = false;
                return;
            }
            job = std::move(g.waiting.front());
            g.waiting.pop_front();
            g.state = {.phase = Phase::Reading, .name = NameOf(job.from)};
        }
        One(job);
    }
}

}  // namespace

void CleanUp() {
    std::error_code ec;
    if (Busy()) return;
    for (const addon_folders::Folder& folder : addon_folders::All())
        if (folder.there) fs::remove_all(folder.path / "textures" / kPart, ec);
}

void Add(const fs::path& from, Way way) {
    std::lock_guard lock(g.lock);
    g.waiting.push_back({from, texture_packs::Into(), way});
    if (std::exchange(g.running, true)) return;
    g.cancel = false;
    g.state = {.phase = Phase::Reading, .name = NameOf(from)};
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

Came TakeInstalled() {
    std::lock_guard lock(g.lock);
    if (g.came.empty()) return {};
    Came first = std::move(g.came.front());
    g.came.pop_front();
    return first;
}

}  // namespace launcher::pack_install
