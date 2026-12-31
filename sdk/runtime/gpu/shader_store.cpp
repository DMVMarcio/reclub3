#include "gpu/shader_store.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <share.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "gpu/shaders.h"

namespace gpu::shader_store {

namespace {

constexpr uint64_t kMagic = 0x3130524448534258ull;  // "XBSHDR01": a new number when the records change
constexpr uint64_t kMost = 128ull << 20;            // a file past this is started again

struct Record {
    uint64_t key;
    uint64_t check;  // of the code, so that a run killed while it wrote leaves nothing that a driver would read
    uint64_t size;
};

struct File {
    std::vector<uint8_t> bytes;
    size_t good = 0;      // the end of the last whole record
    FILE* out = nullptr;  // null when it is only read, or another copy of the port writes it
};

struct Store {
    std::mutex lock;
    File own, passes;
    std::deque<std::vector<uint8_t>> fresh;  // this run's
    std::unordered_map<uint64_t, std::span<const uint8_t>> codes;

    Store() {
        std::error_code ec;
        const bool keep_passes = std::getenv("XBE_KEEP_PASSES") != nullptr;
        const std::filesystem::path beside = app::ExeDir(), dir = beside / "shadercache";
        Open(passes, beside / "shaders.bin", keep_passes);
        if (keep_passes) return;  // all of the others are made, to be told apart
        std::filesystem::create_directories(dir, ec);
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        Open(own, dir / (std::filesystem::path(exe).stem().wstring() + L"_shaders.bin"), true);
        LOGI("shader store: %zu kept, %.1f MB", codes.size(), double(own.good + passes.good) / 1048576.0);
    }

    void Open(File& f, const std::filesystem::path& path, bool write) {
        std::error_code ec;
        if (FILE* in = _wfsopen(path.c_str(), L"rb", _SH_DENYNO)) {
            const auto size = std::filesystem::file_size(path, ec);
            if (!ec && size <= kMost) f.bytes.resize(size_t(size));
            if (std::fread(f.bytes.data(), 1, f.bytes.size(), in) != f.bytes.size()) f.bytes.clear();
            std::fclose(in);
            f.good = Read(f.bytes);
        }
        if (!write) return;
        // what follows the last whole record goes
        if (f.good && f.good < f.bytes.size()) std::filesystem::resize_file(path, f.good, ec);
        f.out = _wfsopen(path.c_str(), f.good ? L"ab" : L"wb", _SH_DENYWR);
        if (f.out && !f.good) std::fwrite(&kMagic, sizeof(kMagic), 1, f.out);
    }

    // the end of the last whole record, 0 without any use
    size_t Read(const std::vector<uint8_t>& file) {
        uint64_t magic = 0;
        if (file.size() < sizeof(magic)) return 0;
        std::memcpy(&magic, file.data(), sizeof(magic));
        if (magic != kMagic) return 0;
        size_t at = sizeof(magic);
        for (Record r; file.size() - at >= sizeof(r);) {
            std::memcpy(&r, file.data() + at, sizeof(r));
            if (r.size > file.size() - at - sizeof(r)) break;
            std::span<const uint8_t> code(file.data() + at + sizeof(r), size_t(r.size));
            if (Hash(code.data(), code.size()) != r.check) break;
            codes[r.key] = code;
            at += sizeof(r) + size_t(r.size);
        }
        return at;
    }
};

// never freed: build threads may still run when the process exits
Store& Get() {
    static Store* s = new Store;
    return *s;
}

}  // namespace

uint64_t Key(uint64_t source, std::string_view compiler) { return Hash(compiler.data(), compiler.size(), source); }

std::span<const uint8_t> Find(uint64_t key) {
    Store& s = Get();
    std::lock_guard lock(s.lock);
    auto it = s.codes.find(key);
    return it == s.codes.end() ? std::span<const uint8_t>() : it->second;
}

void Keep(uint64_t key, std::span<const uint8_t> code, bool pass) {
    if (code.empty()) return;
    Store& s = Get();
    std::lock_guard lock(s.lock);
    if (s.codes.contains(key)) return;
    s.codes[key] = s.fresh.emplace_back(code.begin(), code.end());
    FILE* out = s.own.out ? s.own.out : pass ? s.passes.out : nullptr;
    if (!out) return;
    const Record r{key, Hash(code.data(), code.size()), code.size()};
    std::fwrite(&r, sizeof(r), 1, out);
    std::fwrite(code.data(), 1, code.size(), out);
    std::fflush(out);
}

}  // namespace gpu::shader_store
