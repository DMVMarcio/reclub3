// Mods that change or add parts every vehicle may have: rims, tires, exhausts, brakes, riders, decals. They come made
// from the PS2 version by common/ps2/shared.h, in page files of their own and a list for each of the game's two
// catalogs, which are put together here, before the game loads the catalog.
#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "common/paths.h"
#include "common/ps2/image.h"
#include "common/ps2/shared.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// The page files that the game has open, 512 places. Of one: the size of the room for a page.
constexpr uint32_t kOpenFiles = 0x534E40, kRoom = 4;
constexpr uint32_t kOpenPages = 0x210650;   // cdecl(name, number)
constexpr uint32_t kClosePages = 0x210660;  // cdecl(number)
constexpr uint32_t kLoad = 0x2105F0;        // cdecl(name, version, was, is): a file whole, replaced below
constexpr uint32_t kLevel = 0x53F2D4, kGarage = 5;
constexpr uint32_t kMostName = 260;
constexpr const char* kFolder = "$/resources/vehicle/";  // the name of a file, without what tells its kind

bool InGarage() { return R32(kLevel) == kGarage; }
const ps2::PageFile& DecalFile() { return InGarage() ? ps2::kGarageDecals : ps2::kPageFiles[0]; }

std::string OnDisc(const std::wstring& name) { return "D:\\resources\\vehicle\\" + paths::Utf8(name); }
bool Has(const ps2::PageFile& file) { return HasOverlay(OnDisc(std::wstring(file.name) + ps2::kMore)); }

// A text on the guest's stack, under what the caller has there, for as long as it lives.
class StackText {
public:
    StackText(X86Context& ctx, const std::string& text) : ctx_(ctx), esp_(ctx.esp) {
        at_ = (esp_ - uint32_t(text.size()) - 1) & ~3u;
        std::memcpy(HostPtr(at_), text.c_str(), text.size() + 1);
        ctx.esp = at_;
    }
    ~StackText() { ctx_.esp = esp_; }
    uint32_t At() const { return at_; }

private:
    X86Context& ctx_;
    uint32_t esp_, at_ = 0;
};

// ---- The catalog. Root: a pointer for each table; a table: its rows' pointers and how many, in some of them then a
// bit for each, set for one that an earlier place has too. The game goes through all rows once loaded and moves what
// they point to by where the file went, those with the bit excepted, so no row may be in two places without it.
// A row: class, a place for a pointer, where it is. A texture has more, and a rider's table holds the riders.
constexpr uint32_t kRowSize = 0x10, kTextureSize = 0x90, kRiderSize = 0xB0;
constexpr uint32_t kRowPlace = 0x08, kTexturePlace = 0x10, kRiderOthers = 0x04, kRiderBody = 0x08;
constexpr uint32_t kTextureWidth = 0x08, kTextureName = 0x70;
constexpr uint32_t kCount = 0x04, kTwice = 0x08, kTwiceWords = 0x0C, kRoomFor = 0x0E;

bool OfTextures(uint32_t table) {
    return (table >= ps2::kFirstTextures && table <= ps2::kLastTextures) || table == ps2::kSharedTextures;
}
bool OfDecals(uint32_t table) { return table == ps2::kDecals || table == ps2::kSecondDecals; }
bool HasBits(uint32_t table) { return OfDecals(table) || table == ps2::kLetters || table == ps2::kLargeLetters; }

uint32_t CopyOf(ps2::Image& image, uint32_t from, uint32_t size) {
    const uint32_t to = image.Add(size);
    std::memcpy(image.At(to, size), image.At(from, size), size);
    return to;
}

uint32_t Row(ps2::Image& image, uint32_t like, ps2::Place place) {
    const uint32_t row = CopyOf(image, like, kRowSize);
    image.Set(row + kRowPlace, place);
    return row;
}

uint32_t Texture(ps2::Image& image, uint32_t like, const ps2::MorePart& part) {
    const uint32_t at = CopyOf(image, like, kTextureSize), text = image.Add(sizeof(part.name));
    image.Set(at + kTextureWidth, part.width);
    image.Set(at + kTextureWidth + 2, part.height);
    image.Set(at + kTexturePlace, part.place);
    image.SetPointer(at + kTextureName, text);
    std::memcpy(image.At(text, sizeof(part.name)), part.name, sizeof(part.name));
    return at;
}

// Gives the rider at `at` rows of its own, of the part if there is one.
void Rider(ps2::Image& image, uint32_t at, const ps2::MorePart* part) {
    constexpr uint32_t kOthers = uint32_t(std::size(ps2::MorePart{}.others));
    const auto mine = [&](uint32_t pointer, const ps2::Place* place) {
        const uint32_t row = image.Follow(pointer);
        return Row(image, row, place ? *place : image.Get<ps2::Place>(row + kRowPlace));
    };
    const uint32_t others = image.Follow(at + kRiderOthers), now = image.Add(kOthers * 4);
    image.SetPointer(at, mine(at, part ? &part->place : nullptr));
    for (uint32_t i = 0; i < kOthers; ++i)
        image.SetPointer(now + i * 4, mine(others + i * 4, part ? &part->others[i] : nullptr));
    image.SetPointer(at + kRiderOthers, now);
    if (part) std::memcpy(image.At(at + kRiderBody, sizeof(part->body)), part->body, sizeof(part->body));
}

// `parts`: of one table, by their places in it
void AddTo(ps2::Image& image, uint32_t table, const std::map<uint32_t, const ps2::MorePart*>& parts) {
    constexpr uint32_t kMost = 0x7FFF;
    const uint32_t kind = parts.begin()->second->table;
    const uint32_t old = image.Follow(table), had = image.Get(table + kCount);
    const uint32_t count = std::max(had, parts.rbegin()->first + 1);
    if (!had || count > kMost) throw ps2::Broken("a table of no known kind");
    const bool riders = kind == ps2::kRiders, bits = HasBits(kind);
    const uint32_t step = riders ? kRiderSize : 4u, row_size = OfTextures(kind) ? kTextureSize : kRowSize;
    const uint32_t twice = bits ? image.Follow(table + kTwice) : 0;
    const uint32_t rows = image.Add(count * step);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t at = rows + i * step, like = old + (i < had ? i : 0) * step;  // the first for one not there
        const auto found = parts.find(i);
        const ps2::MorePart* part = found == parts.end() ? nullptr : found->second;
        if (part && !part->place.page && !OfDecals(kind)) part = nullptr;  // it could not be made
        if (riders) {
            std::memcpy(image.At(at, step), image.At(like, step), step);
            if (part || i >= had) Rider(image, at, part);
            continue;
        }
        const uint32_t row = image.Follow(like);
        const bool shared = i >= had || (bits && (image.Get(twice + i / 32 * 4) >> (i % 32) & 1));
        image.SetPointer(at, part && OfTextures(kind) ? Texture(image, image.Follow(old), *part)
                             : part                   ? Row(image, image.Follow(old), part->place)
                             : shared                 ? CopyOf(image, row, row_size)
                                                      : row);
    }
    image.SetPointer(table, rows);
    image.Set(table + kCount, count);
    if (!bits) return;
    const uint32_t words = (count + 31) / 32;
    image.SetPointer(table + kTwice, image.Add(words * 4));
    image.Set(table + kTwiceWords, uint16_t(words));
    image.Set(table + kRoomFor, uint16_t(count));
}

std::vector<ps2::MorePart> ReadList(const std::string& host) {
    std::ifstream in(paths::From(host), std::ios::binary);
    uint32_t head[2] = {};
    in.read(reinterpret_cast<char*>(head), sizeof(head));
    constexpr uint32_t kMost = 1u << 16;
    if (!in || head[0] != ps2::kMorePartsMagic || head[1] > kMost) throw ps2::Broken("a list of no known kind");
    std::vector<ps2::MorePart> out(head[1]);
    in.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size() * sizeof(ps2::MorePart)));
    if (!in) throw ps2::Broken("a list cut short");
    return out;
}

// Writes the disc's catalog with what the list adds; false when there is nothing of the kind.
bool PutTogether(const std::wstring& catalog, const wchar_t* list, const wchar_t* both) try {
    if (!HasOverlay(OnDisc(list))) return false;
    std::vector<uint8_t> file;
    if (!ReadGameFile(OnDisc(catalog + L".xbck"), file)) return false;
    ps2::Image image(file);
    const std::vector<ps2::MorePart> parts = ReadList(ResolvePath(OnDisc(list), 0));
    std::map<uint32_t, std::map<uint32_t, const ps2::MorePart*>> tables;
    for (const ps2::MorePart& part : parts) {
        if (part.table < ps2::kSecondDecals || part.table > ps2::kRiders) throw ps2::Broken("a list of no known kind");
        uint32_t at = image.Follow(part.table * 4u);
        if (part.table == ps2::kTires) at = image.Follow(at + part.sub * 4u);
        tables[at].emplace(part.index, &part);
    }
    for (const auto& [at, rows] : tables) AddTo(image, at, rows);
    const std::vector<uint8_t> made = image.File(image.Version());
    std::ofstream out(paths::From(ResolvePath(OnDisc(both), 0)), std::ios::binary);
    out.write(reinterpret_cast<const char*>(made.data()), std::streamsize(made.size()));
    out.close();
    if (!out) throw ps2::Broken("it cannot be written");
    LOGR("mods: %zu parts for every vehicle", parts.size());
    return true;
} catch (const std::exception& e) {
    LOGW("mods: the parts for every vehicle are left out: %s", e.what());
    return false;
}

}  // namespace

// Opens the files with the parts and loads the catalog
X86_EXTERN_FUNC(__imp__sub_000F5E70);
X86_FUNC(sub_000F5E70) {
    for (const ps2::PageFile& kind : ps2::kPageFiles) {
        const ps2::PageFile& file = kind.number == ps2::kGarageDecals.number ? DecalFile() : kind;
        if (!Has(file)) continue;
        const StackText name(ctx, kFolder + paths::Utf8(file.name) + "_more");
        CallGuest(ctx, kOpenPages, {name.At(), file.number + ps2::kMoreNumber});
    }
    __imp__sub_000F5E70(ctx, base);
    // a page goes to the memory made for the size its file tells, so both files of a kind must tell the same
    for (const ps2::PageFile& kind : ps2::kPageFiles) {
        const uint32_t disc = R32(kOpenFiles + kind.number * 4);
        const uint32_t more = R32(kOpenFiles + (kind.number + ps2::kMoreNumber) * 4);
        if (!disc || !more) continue;
        const uint32_t room = std::max(R32(disc + kRoom), R32(more + kRoom));
        W32(disc + kRoom, room);
        W32(more + kRoom, room);
    }
}

// ... and closes them
X86_EXTERN_FUNC(__imp__sub_000F5270);
X86_FUNC(sub_000F5270) {
    __imp__sub_000F5270(ctx, base);
    for (const ps2::PageFile& kind : ps2::kPageFiles)
        if (R32(kOpenFiles + (kind.number + ps2::kMoreNumber) * 4))
            CallGuest(ctx, kClosePages, {kind.number + ps2::kMoreNumber});
}

// Loads a file whole: name, version, two places for where it was and is; cdecl. The other name comes through here too.
X86_EXTERN_FUNC(__imp__sub_002105F0);
X86_FUNC(sub_002105F0) {
    const std::string name = ReadCString(R32(ctx.esp + 4), kMostName);
    const std::string file = name.substr(name.find_last_of("/\\") + 1);
    const bool garage = file == "decal_g";
    if ((!garage && file != "decal") ||
        !PutTogether(garage ? L"decal_g" : L"decal", garage ? ps2::kGarageList : ps2::kList,
                     garage ? ps2::kGarageBoth : ps2::kBoth))
        return __imp__sub_002105F0(ctx, base);
    const uint32_t version = R32(ctx.esp + 8), was = R32(ctx.esp + 12), is = R32(ctx.esp + 16);
    uint32_t loaded;
    {
        const StackText both(ctx, kFolder + file + "_more");
        loaded = CallGuest(ctx, kLoad, {both.At(), version, was, is});
    }
    Return(ctx, loaded, 0);
}

// Memory for some pages of a size: size, how many, of what; cdecl
X86_EXTERN_FUNC(__imp__sub_00210690);
X86_FUNC(sub_00210690) {
    const uint32_t size = R32(ctx.esp + 4);
    for (const ps2::PageFile& kind : ps2::kPageFiles) {
        const ps2::PageFile& file = kind.number == ps2::kGarageDecals.number ? DecalFile() : kind;
        const uint32_t open = R32(kOpenFiles + file.number * 4);
        if (file.room == size && open) W32(ctx.esp + 4, std::max(size, R32(open + kRoom)));
    }
    __imp__sub_00210690(ctx, base);
}
