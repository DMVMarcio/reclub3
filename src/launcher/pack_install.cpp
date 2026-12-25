#include "launcher/pack_install.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <miniz.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/texture_packs.h"
#include "core/log.h"
#include "gpu/texturedumper.h"

namespace fs = std::filesystem;

namespace launcher::pack_install {

namespace {

struct Shared {
    std::mutex lock;
    State state;
    std::deque<fs::path> waiting;
    std::string installed;
    bool running = false, cancel = false;
};
Shared g;

std::string Utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

bool Went(uint64_t bytes) {  // false once the player gave up
    std::lock_guard lock(g.lock);
    g.state.done += bytes;
    return !g.cancel;
}

// what a pack is read from: a folder or a .zip
class Source {
public:
    struct File {
        fs::path name;  // with its folders
        uint64_t size = 0;
        uint32_t index = 0;
    };
    virtual ~Source() = default;
    virtual std::vector<File> List() = 0;
    virtual bool Copy(const File& file, const fs::path& to) = 0;
};

// the pieces of a file as they come, into another
struct Output {
    std::ofstream file;
    bool Put(const void* data, size_t size) {
        file.write(static_cast<const char*>(data), std::streamsize(size));
        return file && Went(size);
    }
};

class FolderSource : public Source {
public:
    explicit FolderSource(fs::path root) : root_(std::move(root)) {}
    std::vector<File> List() override {
        std::vector<File> out;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root_, ec); !ec && it != fs::recursive_directory_iterator();
             it.increment(ec))
            if (it->is_regular_file(ec)) out.push_back({it->path().lexically_relative(root_), it->file_size(ec)});
        return out;
    }
    bool Copy(const File& file, const fs::path& to) override {
        std::ifstream in(root_ / file.name, std::ios::binary);
        Output out{std::ofstream(to, std::ios::binary)};
        std::vector<char> piece(1 << 18);
        while (in.read(piece.data(), std::streamsize(piece.size())) || in.gcount())
            if (!out.Put(piece.data(), size_t(in.gcount()))) return false;
        return in.eof();
    }

private:
    fs::path root_;
};

class ZipSource : public Source {
public:
    explicit ZipSource(const fs::path& path) : file_(_wfopen(path.c_str(), L"rb")) {
        open_ = file_ && mz_zip_reader_init_cfile(&zip_, file_, 0, 0);
    }
    ~ZipSource() override {
        if (open_) mz_zip_reader_end(&zip_);
        if (file_) std::fclose(file_);
    }
    ZipSource(const ZipSource&) = delete;
    ZipSource& operator=(const ZipSource&) = delete;
    std::vector<File> List() override {
        std::vector<File> out;
        if (!open_) return out;
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip_); i++) {
            mz_zip_archive_file_stat stat;
            if (!mz_zip_reader_file_stat(&zip_, i, &stat) || stat.m_is_directory || !stat.m_is_supported) continue;
            // a name in another code page than UTF-8 loses only letters that no key has
            std::u8string name;
            for (const char* c = stat.m_filename; *c; c++) name += char8_t(static_cast<signed char>(*c) < 0 ? '_' : *c);
            out.push_back({fs::path(name), stat.m_uncomp_size, i});
        }
        return out;
    }
    bool Copy(const File& file, const fs::path& to) override {
        Output out{std::ofstream(to, std::ios::binary)};
        auto put = [](void* to_file, mz_uint64, const void* data, size_t size) {
            return static_cast<Output*>(to_file)->Put(data, size) ? size : 0;
        };
        return mz_zip_reader_extract_to_callback(&zip_, file.index, put, &out, 0);
    }

private:
    FILE* file_;
    mz_zip_archive zip_{};
    bool open_ = false;
};

std::wstring Lower(std::wstring text) {
    std::ranges::transform(text, text.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return text;
}

// The name a file is kept under, empty for one that is left out. Only its own name counts, never its folders: an
// archive cannot write anywhere else
std::wstring Keeps(const fs::path& file) {
    if (gpu::texturedumper::KeyOf(file)) return file.filename().wstring();
    const std::wstring name = Lower(file.filename().wstring()), ending = Lower(file.extension().wstring());
    if (name == L"pack.toml" || name == L"cover.png" || name == L"cover.jpg") return name;
    return ending == L".txt" || ending == L".md" ? file.filename().wstring() : L"";  // credits, a licence
}

// a folder's name that Windows takes, not there yet
fs::path FreeFolder(const std::wstring& wanted) {
    std::wstring name;
    for (wchar_t c : wanted)
        name += c < 32 || std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos ? L'_' : c;
    name.resize(std::min<size_t>(name.size(), 80));
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back();
    while (!name.empty() && (name.front() == L'.' || name.front() == L' ')) name.erase(0, 1);
    if (name.empty()) name = L"pack";
    std::error_code ec;
    fs::path folder = texture_packs::Root() / name;
    for (int i = 2; fs::exists(folder, ec); i++) folder = texture_packs::Root() / (name + L" " + std::to_wstring(i));
    return folder;
}

Fault Install(Source& source, const fs::path& part) {
    std::vector<Source::File> files = source.List();
    if (files.empty()) return Fault::Unreadable;
    std::vector<std::pair<Source::File, std::wstring>> taken;
    std::unordered_set<std::wstring> names;
    uint64_t whole = 0;
    bool pictures = false;
    for (Source::File& file : files) {
        std::wstring name = Keeps(file.name);
        if (name.empty() || !names.insert(Lower(name)).second) continue;
        pictures |= gpu::texturedumper::KeyOf(file.name) != 0;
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
        if (!source.Copy(file, part / name)) return Fault::Unreadable;
    return Fault::None;
}

fs::path Part() { return texture_packs::Root() / L".installing"; }

void One(const fs::path& from) {
    const fs::path part = Part();
    std::error_code ec;
    std::unique_ptr<Source> source;
    const bool folder = fs::is_directory(from, ec);
    if (folder)
        source = std::make_unique<FolderSource>(from);
    else
        source = std::make_unique<ZipSource>(from);
    Fault fault = Install(*source, part);
    source.reset();
    const fs::path to = FreeFolder(folder ? from.filename().wstring() : from.stem().wstring());
    if (fault == Fault::None && Went(0)) {
        fs::rename(part, to, ec);
        if (ec) fault = Fault::Write;
    }
    const bool given_up = !Went(0);
    if (fault != Fault::None || given_up) fs::remove_all(part, ec);
    LOGR("launcher: texture pack %s: %s", Utf8(from.filename()).c_str(),
         given_up                     ? "given up"
         : fault == Fault::None       ? "installed"
         : fault == Fault::NoPictures ? "no pictures of the game"
                                      : "not installed");
    std::lock_guard lock(g.lock);
    g.state.phase = given_up ? Phase::Idle : fault == Fault::None ? Phase::Done : Phase::Failed;
    g.state.fault = given_up ? Fault::None : fault;
    if (g.state.phase == Phase::Done) g.installed = Utf8(to.filename());
}

void Work() {
    for (;;) {
        fs::path from;
        {
            std::lock_guard lock(g.lock);
            if (g.waiting.empty() || g.cancel || g.state.phase == Phase::Failed) {
                g.waiting.clear();
                g.running = false;
                return;
            }
            from = std::move(g.waiting.front());
            g.waiting.pop_front();
            g.state = {.phase = Phase::Reading, .name = Utf8(from.stem())};
        }
        One(from);
    }
}

}  // namespace

void CleanUp() {
    std::error_code ec;
    if (!Busy()) fs::remove_all(Part(), ec);
}

void Add(const fs::path& from) {
    std::lock_guard lock(g.lock);
    g.waiting.push_back(from);
    if (std::exchange(g.running, true)) return;
    g.cancel = false;
    g.state = {.phase = Phase::Reading, .name = Utf8(from.stem())};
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

std::string TakeInstalled() {
    std::lock_guard lock(g.lock);
    return std::exchange(g.installed, {});
}

}  // namespace launcher::pack_install
