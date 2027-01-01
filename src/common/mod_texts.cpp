#include "common/mod_texts.h"

#include <algorithm>
#include <cwctype>
#include <exception>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

#include "common/archive.h"
#include "common/paths.h"
#include "common/ps2/texts.h"
#include "core/log.h"

namespace fs = std::filesystem;

namespace mod_texts {

namespace {

constexpr const char *kFolder = "fonts/", *kEnding = ".strtbl";
constexpr const char* kStamp = ".stamp";
constexpr const char* kVersion = "1";  // of what is made here: another one makes it again

// The PS2's: for each menu a table, and those for the discs sold in Europe, which the others go before.
struct Table {
    const char* xbox;
    std::vector<const char*> ps2;
};
const Table kTables[] = {
    {"mcstrings_x",
     {"mcstrings01_pal", "mcstrings02_pal", "mcstrings04_pal", "mcstrings08_pal", "mcstrings01", "mcstrings02",
      "mcstrings04", "mcstrings08"}},
    {"mcloadstrings_x", {"mcloadstrings"}},
};

std::optional<std::vector<uint8_t>> Load(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    return std::vector<uint8_t>{std::istreambuf_iterator<char>(in), {}};
}

fs::path In(const fs::path& folder, const char* table) {
    return folder / paths::From(std::string(kFolder) + table + kEnding);
}

class Joiner {
public:
    explicit Joiner(const std::vector<fs::path>& mods) : mods_(mods) {}

    // Empty when no mod changes it.
    std::vector<uint8_t> Joined(const Table& table) {
        std::optional<ps2::Texts> out;
        uint32_t taken = 0;
        for (auto mod = mods_.rbegin(); mod != mods_.rend(); ++mod)  // the first one's go over the others'
            for (const char* name : table.ps2) {
                const auto changed = Load(In(*mod, name));
                std::vector<uint8_t> original;
                if (!changed || !Disc(name, original) || *changed == original) continue;
                if (!out && !(out = Base(table.xbox))) return {};
                taken += out->Take(ps2::Texts(*changed), ps2::Texts(original));
            }
        if (!taken) return {};
        LOGR("mods: texts of theirs go into %s", table.xbox);
        return out->File();
    }

private:
    bool Disc(const char* table, std::vector<uint8_t>& out) {
        if (!open_ && !(open_ = disc_.Open("assets_x.dat"))) return false;
        return disc_.Read(std::string(kFolder) + table + kEnding, out);
    }
    // what a mod for the Xbox version has, else the disc's
    std::optional<ps2::Texts> Base(const char* table) {
        for (const fs::path& mod : mods_)
            if (const auto file = Load(In(mod, table))) return ps2::Texts(*file);
        std::vector<uint8_t> file;
        if (!Disc(table, file)) return std::nullopt;
        return ps2::Texts(file);
    }

    const std::vector<fs::path>& mods_;
    Archive disc_;
    bool open_ = false;
};

// Of all tables that count: another one than the last time's means that they have changed.
std::string StampOf(const std::vector<fs::path>& mods) {
    std::string out = kVersion;
    const auto add = [&](const fs::path& file) {
        std::error_code ec;
        const auto when = fs::last_write_time(file, ec);
        if (ec) return;
        out += '\n' + paths::Utf8(file) + ' ' + std::to_string(int64_t(when.time_since_epoch().count())) + ' ' +
               std::to_string(fs::file_size(file, ec));
    };
    for (const fs::path& mod : mods)
        for (const Table& table : kTables) {
            add(In(mod, table.xbox));
            for (const char* one : table.ps2) add(In(mod, one));
        }
    return out;
}

}  // namespace

bool IsTable(const fs::path& file) {
    std::wstring name = file.filename().wstring();
    std::ranges::transform(name, name.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    for (const Table& table : kTables)
        for (const char* one : table.ps2)
            if (name == paths::From(std::string(one) + kEnding).wstring()) return true;
    return false;
}

bool Join(const std::vector<fs::path>& mods, const fs::path& to) {
    const std::string stamp = StampOf(mods);
    std::error_code ec;
    if (const auto last = Load(to / kStamp); last && std::string(last->begin(), last->end()) == stamp)
        return fs::exists(to / kFolder, ec);
    fs::remove_all(to, ec);
    fs::create_directories(to, ec);
    bool any = false, whole = true;
    Joiner joiner(mods);
    for (const Table& table : kTables) try {
            const std::vector<uint8_t> joined = joiner.Joined(table);
            if (joined.empty()) continue;
            const fs::path file = In(to, table.xbox);
            fs::create_directories(file.parent_path());
            std::ofstream out(file, std::ios::binary);
            out.write(reinterpret_cast<const char*>(joined.data()), std::streamsize(joined.size()));
            any = true;
            whole &= bool(out.flush());
        } catch (const std::exception& e) {
            whole = false;
            LOGW("mods: the texts of %s: %s", table.xbox, e.what());
        }
    if (whole) std::ofstream(to / kStamp, std::ios::binary) << stamp;
    return any;
}

}  // namespace mod_texts
