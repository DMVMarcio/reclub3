#include "launcher/addons/source.h"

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
#include <fstream>
#include <string>
#include <utility>

namespace fs = std::filesystem;

namespace launcher::source {

namespace {

constexpr mz_uint kNameIsUtf8 = 1 << 11;  // of a file's flags

// a name from an archive, which may have been made to write outside of where it is unpacked: empty for such a one
fs::path Inside(std::wstring name) {
    std::ranges::replace(name, L'/', L'\\');
    // also a drive, or a stream hidden behind a file
    if (name.find(L':') != name.npos) return {};
    fs::path out = fs::path(name).lexically_normal();
    if (out.has_root_path() || out.empty() || !out.has_filename()) return {};
    for (const fs::path& part : out)
        if (part == L".." || part == L".") return {};
    return out;
}

// the pieces of a file as they come, into another
struct Output {
    std::ofstream file;
    const Went& went;
    bool Put(const void* data, size_t size) {
        file.write(static_cast<const char*>(data), std::streamsize(size));
        return file && went(size);
    }
};

class Folder : public Source {
public:
    explicit Folder(fs::path root) : root_(std::move(root)) {}
    std::vector<File> List() override {
        std::vector<File> out;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root_, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code no;
            if (it->is_regular_file(no)) out.push_back({it->path().lexically_relative(root_), it->file_size(no)});
        }
        return out;
    }
    bool Copy(const File& file, const fs::path& to, const Went& went) override {
        std::ifstream in(root_ / file.name, std::ios::binary);
        Output out{std::ofstream(to, std::ios::binary), went};
        std::vector<char> piece(1 << 18);
        while (in.read(piece.data(), std::streamsize(piece.size())) || in.gcount())
            if (!out.Put(piece.data(), size_t(in.gcount()))) return false;
        return in.eof() && out.file;
    }

private:
    fs::path root_;
};

class Zip : public Source {
public:
    explicit Zip(const fs::path& path) : file_(_wfopen(path.c_str(), L"rb")) {
        open_ = file_ && mz_zip_reader_init_cfile(&zip_, file_, 0, 0);
    }
    ~Zip() override {
        if (open_) mz_zip_reader_end(&zip_);
        if (file_) std::fclose(file_);
    }
    Zip(const Zip&) = delete;
    Zip& operator=(const Zip&) = delete;
    std::vector<File> List() override {
        std::vector<File> out;
        if (!open_) return out;
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip_); i++) {
            mz_zip_archive_file_stat stat;
            if (!mz_zip_reader_file_stat(&zip_, i, &stat) || stat.m_is_directory || !stat.m_is_supported) continue;
            fs::path name = Inside(Wide(stat.m_filename, stat.m_bit_flag & kNameIsUtf8 ? CP_UTF8 : CP_OEMCP));
            if (!name.empty()) out.push_back({std::move(name), stat.m_uncomp_size, i});
        }
        return out;
    }
    bool Copy(const File& file, const fs::path& to, const Went& went) override {
        Output out{std::ofstream(to, std::ios::binary), went};
        auto put = [](void* to_file, mz_uint64, const void* data, size_t size) {
            return static_cast<Output*>(to_file)->Put(data, size) ? size : 0;
        };
        return out.file && mz_zip_reader_extract_to_callback(&zip_, file.index, put, &out, 0);
    }

private:
    static std::wstring Wide(const char* text, UINT page) {
        std::wstring out(size_t(MultiByteToWideChar(page, 0, text, -1, nullptr, 0)), L'\0');
        MultiByteToWideChar(page, 0, text, -1, out.data(), int(out.size()));
        out.resize(out.empty() ? 0 : out.size() - 1);
        return out;
    }

    FILE* file_;
    mz_zip_archive zip_{};
    bool open_ = false;
};

}  // namespace

std::unique_ptr<Source> Open(const fs::path& path) {
    std::error_code ec;
    if (fs::is_directory(path, ec)) return std::make_unique<Folder>(path);
    return std::make_unique<Zip>(path);
}

bool IsZip(const fs::path& path) { return !_wcsicmp(path.extension().c_str(), L".zip"); }

}  // namespace launcher::source
