#include "launcher/addons/save_packs.h"

#include <miniz.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <utility>

#include "app/app.h"
#include "common/paths.h"
#include "core/log.h"
#include "launcher/addons/source.h"
#include "launcher/files.h"

namespace fs = std::filesystem;

namespace launcher::save_packs {

namespace {

constexpr const wchar_t *kTitle = L"54540079", *kPart = L".installing";
// what the console's dashboard shows of the game, beside the saves
constexpr const wchar_t* kTitleFiles[] = {L"TitleMeta.xbx", L"TitleImage.xbx", L"SaveImage.xbx"};

fs::path Root() { return app::ExeDir() / L"save_packs"; }
fs::path Inside(const fs::path& pack) { return pack / L"E" / L"UDATA" / kTitle; }
fs::path SavesOf(const std::string& pack) { return Inside(Of(pack)); }

std::wstring Lower(const fs::path& path) {
    std::wstring text = path.wstring();
    std::ranges::transform(text, text.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return text;
}

// a profile's own file: <name>.mc3Remix
bool IsProfile(const fs::path& file) { return Lower(file.extension()).starts_with(L".mc3"); }

std::string When(fs::file_time_type time) {
    using namespace std::chrono;
    const std::time_t seconds = system_clock::to_time_t(
        time_point_cast<system_clock::duration>(time - fs::file_time_type::clock::now() + system_clock::now()));
    std::tm at{};
    localtime_s(&at, &seconds);
    char text[32]{};
    std::snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d", at.tm_year + 1900, at.tm_mon + 1, at.tm_mday,
                  at.tm_hour, at.tm_min);
    return text;
}

// from its SaveMeta.xbx, "Name=..." in UTF-16
std::string NameOf(const fs::path& save) {
    std::ifstream file(save / L"SaveMeta.xbx", std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(file)), {});
    std::wstring line;
    for (size_t i = 0; i + 1 < bytes.size(); i += 2) {
        const wchar_t c = wchar_t(uint8_t(bytes[i]) | uint8_t(bytes[i + 1]) << 8);
        if (c == L'\r' || c == L'\n' || !c) break;
        line += c;
    }
    if (const size_t at = line.find(L'='); at != line.npos && at + 1 < line.size())
        return paths::Utf8(fs::path(line.substr(at + 1)));
    std::error_code ec;
    for (fs::directory_iterator it(save, ec), end; !ec && it != end; it.increment(ec))
        if (IsProfile(it->path())) return paths::Utf8(it->path().stem());
    return paths::Utf8(save.filename());
}

Pack Look(const std::string& id) {
    Pack pack{.id = id};
    std::error_code ec;
    for (fs::directory_iterator it(SavesOf(id), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code no;
        if (!it->is_directory(no)) continue;
        Save save{.id = paths::Utf8(it->path().filename()), .name = NameOf(it->path())};
        fs::file_time_type last{};
        for (fs::recursive_directory_iterator f(it->path(), no), none; !no && f != none; f.increment(no)) {
            std::error_code bad;
            if (!f->is_regular_file(bad)) continue;
            save.bytes += f->file_size(bad);
            last = std::max(last, f->last_write_time(bad));
        }
        if (last != fs::file_time_type{}) save.modified = When(last);
        pack.bytes += save.bytes;
        pack.saves.push_back(std::move(save));
    }
    std::ranges::sort(pack.saves, {}, &Save::name);
    return pack;
}

// where each file of a folder or a .zip goes in a pack: the saves of this game wherever they are in it, and the
// title's files. The rest is left out
std::vector<std::pair<source::Source::File, fs::path>> Places(source::Source& from, const std::string& name) {
    const std::vector<source::Source::File> files = from.List();
    auto other_game = [](const fs::path& path) {
        for (auto part = path.begin(); part != path.end(); ++part)
            if (Lower(*part) == L"udata" && std::next(part) != path.end()) return *std::next(part) != kTitle;
        return false;
    };
    std::set<std::wstring> saves;
    for (const auto& file : files)
        if (IsProfile(file.name) && !other_game(file.name)) saves.insert(Lower(file.name.parent_path()));
    std::vector<std::pair<source::Source::File, fs::path>> out;
    if (saves.empty()) return out;
    std::set<std::wstring> taken;
    for (const auto& file : files) {
        const fs::path parent = file.name.parent_path();
        fs::path to;
        if (saves.contains(Lower(parent)))
            to = (parent.empty() ? paths::From(name) : parent.filename()) / file.name.filename();
        else if (std::ranges::any_of(kTitleFiles,
                                     [&](const wchar_t* name) { return Lower(file.name.filename()) == Lower(name); }) &&
                 !other_game(file.name))
            to = file.name.filename();
        if (!to.empty() && taken.insert(Lower(to)).second) out.emplace_back(file, std::move(to));
    }
    return out;
}

void TitleFiles(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    for (const wchar_t* name : kTitleFiles) fs::copy_file(from / name, to / name, fs::copy_options::skip_existing, ec);
}

// the saves of one folder into a pack's, each whole or not at all
Result Move(const fs::path& from, const fs::path& to) {
    Result out;
    std::error_code ec;
    fs::create_directories(to, ec);
    std::vector<fs::path> saves;
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code no;
        if (it->is_directory(no)) saves.push_back(it->path());
    }
    for (const fs::path& save : saves) {
        const fs::path place = to / save.filename();
        const bool there = fs::exists(place, ec);
        if (there && !files::Recycle(place)) return {Fault::Write, out.saves, out.replaced};
        fs::rename(save, place, ec);
        if (ec) return {Fault::Write, out.saves, out.replaced};
        out.saves++;
        out.replaced += there;
    }
    TitleFiles(from, to);
    TitleFiles(SavesOf(""), to);
    return out;
}

Result Unpack(const fs::path& from, const fs::path& to) {
    const std::unique_ptr<source::Source> source = source::Open(from);
    const auto places = Places(*source, files::NameOf(from));
    if (places.empty()) return {Fault::NoSaves};
    const fs::path part = Root() / kPart;
    std::error_code ec;
    fs::remove_all(part, ec);
    Result out;
    for (const auto& [file, place] : places) {
        fs::create_directories((part / place).parent_path(), ec);
        if (!source->Copy(file, part / place, [](uint64_t) { return true; })) out.fault = Fault::Write;
    }
    if (out.fault == Fault::None) out = Move(part, to);
    fs::remove_all(part, ec);
    LOGR("launcher: saves from %s: %d, %d of them replaced%s", paths::Utf8(from.filename()).c_str(), out.saves,
         out.replaced, out.fault == Fault::None ? "" : ", not all of them");
    return out;
}

fs::path NewFolder(const std::string& wanted) {
    return files::Free(Root(), files::Plain(paths::From(wanted).wstring()));
}

bool Add(mz_zip_archive& zip, const fs::path& file, const fs::path& in) {
    std::ifstream from(file, std::ios::binary);
    if (!from) return false;
    const std::string bytes((std::istreambuf_iterator<char>(from)), {});
    std::string name = "E/UDATA/54540079/" + paths::Utf8(in);
    std::ranges::replace(name, '\\', '/');
    return mz_zip_writer_add_mem(&zip, name.c_str(), bytes.data(), bytes.size(), MZ_DEFAULT_COMPRESSION);
}

}  // namespace

fs::path Of(const std::string& pack) {
    if (!pack.empty()) return Root() / paths::From(pack);
    return app::ExeDir() / (app::kGame.hdd ? app::kGame.hdd : L"hdd");
}

std::vector<Pack> List() {
    std::vector<Pack> out{Look("")};
    std::error_code ec;
    for (fs::directory_iterator it(Root(), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code no;
        const std::string id = paths::Utf8(it->path().filename());
        if (it->is_directory(no) && !id.starts_with('.')) out.push_back(Look(id));
    }
    std::sort(out.begin() + 1, out.end(),
              [](const Pack& a, const Pack& b) { return _stricmp(a.id.c_str(), b.id.c_str()) < 0; });
    return out;
}

std::string InUse() {
    std::error_code ec;
    const std::string id = app::Get().save_pack;
    return fs::is_directory(Of(id), ec) ? id : std::string();
}

void Use(const std::string& pack) {
    app::Get().save_pack = pack;
    app::Save();
}

std::string Create(const std::string& name, bool copy) {
    const fs::path to = NewFolder(name);
    const std::string id = paths::Utf8(to.filename());
    std::error_code ec;
    fs::create_directories(Inside(to), ec);
    if (!ec && copy && fs::exists(SavesOf(InUse()), ec))
        fs::copy(SavesOf(InUse()), Inside(to), fs::copy_options::recursive, ec);
    if (ec) {
        fs::remove_all(to, ec);
        return {};
    }
    TitleFiles(SavesOf(""), Inside(to));
    return id;
}

bool Remove(const std::string& pack) {
    if (pack.empty()) return false;  // the game's own
    if (InUse() == pack) Use("");
    return files::Recycle(Of(pack));
}

bool Holds(const fs::path& from) { return !Places(*source::Open(from), "save").empty(); }

Result Import(const fs::path& from, const std::string& pack) { return Unpack(from, SavesOf(pack)); }

Result ImportPack(const fs::path& from, std::string& created) {
    const fs::path to = NewFolder(files::NameOf(from));
    const Result out = Unpack(from, Inside(to));
    std::error_code ec;
    if (out.fault == Fault::None)
        created = paths::Utf8(to.filename());
    else
        fs::remove_all(to, ec);
    return out;
}

bool Export(const std::string& pack, const std::string& save, const fs::path& path) {
    const fs::path root = SavesOf(pack), from = save.empty() ? root : root / paths::From(save);
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) return false;
    bool good = true;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(from, ec), end; good && !ec && it != end; it.increment(ec)) {
        std::error_code no;
        if (it->is_regular_file(no)) good = Add(zip, it->path(), it->path().lexically_relative(root));
    }
    good &= !ec;
    if (!save.empty())
        for (const wchar_t* name : kTitleFiles)
            if (good && fs::exists(root / name, ec)) good = Add(zip, root / name, name);
    void* bytes = nullptr;
    size_t size = 0;
    good = good && mz_zip_writer_finalize_heap_archive(&zip, &bytes, &size);
    mz_zip_writer_end(&zip);
    if (good) {
        std::ofstream out(path, std::ios::binary);
        out.write(static_cast<const char*>(bytes), std::streamsize(size));
        out.close();
        good = bool(out);
    }
    mz_free(bytes);
    return good;
}

Result Copy(const std::string& pack, const std::string& save, const std::string& to) {
    const fs::path part = Root() / kPart;
    std::error_code ec;
    fs::remove_all(part, ec);
    fs::create_directories(part, ec);
    fs::copy(SavesOf(pack) / paths::From(save), part / paths::From(save), fs::copy_options::recursive, ec);
    const Result out = ec ? Result{Fault::Write} : Move(part, SavesOf(to));
    fs::remove_all(part, ec);
    return out;
}

bool Remove(const std::string& pack, const std::string& save) {
    return !save.empty() && files::Recycle(SavesOf(pack) / paths::From(save));
}

void CleanUp() {
    std::error_code ec;
    fs::remove_all(Root() / kPart, ec);
}

}  // namespace launcher::save_packs
