#include "common/ps2/shared.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>

#include "common/ps2/image.h"
#include "common/ps2/pages.h"
#include "common/ps2/vehicle.h"
#include "core/log.h"

namespace fs = std::filesystem;

namespace ps2 {
namespace {

// What the parts of the PS2 version's own disc are like, by their fingerprints: a mod repeats almost all of them, and
// for those the Xbox's disc has better ones already.
struct Originals {
    uint8_t table, sub;
    uint16_t count;
};
#include "common/ps2/shared_originals.inc"

// In a catalog, a row: class, a place for a pointer, where it is.
constexpr uint32_t kRowPlace = 0x08;
constexpr uint32_t kTireKinds = 0x44;  // in the root: how many tables of tires there are
constexpr uint32_t kMostRows = 0x7FFF, kMostTireKinds = 64;
// A rider: the row, three more behind a pointer, and what his body is like.
constexpr uint32_t kRiderSize = 0xC0, kRiderOthers = 0x04, kRiderBody = 0x10;

struct Part {
    uint32_t table = 0, sub = 0, index = 0;
    uint32_t at = 0;  // in the catalog
    auto Key() const { return std::tuple(table, sub, index); }
};

bool IsModel(uint32_t table) { return table >= kRims && table <= kRiders; }
bool IsTextureTable(uint32_t table) {
    return (table >= kFirstTextures && table <= kLastTextures) || table == kSharedTextures;
}

std::vector<uint8_t> Load(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// `at`: a pointer to the rows, then how many
void AddRows(const Image& image, std::vector<Part>& out, uint32_t table, uint32_t sub, uint32_t at) {
    const uint32_t count = image.Get<uint16_t>(at + 4);
    if (!count) return;
    if (count > kMostRows) throw Broken("a catalog of no known kind");
    const uint32_t rows = image.Follow(at);
    for (uint32_t i = 0; i < count; ++i)
        out.push_back({table, sub, i, table == kRiders ? rows + i * kRiderSize : image.Follow(rows + i * 4)});
}

std::vector<Part> PartsOf(const Image& image) {
    std::vector<Part> out;
    for (uint32_t table = kSecondDecals; table <= kRiders; ++table) {
        const uint32_t at = image.Follow(table * 4);
        if (table != kTires) {
            AddRows(image, out, table, 0, at);
            continue;
        }
        const uint32_t kinds = image.Get(kTireKinds);
        if (kinds > kMostTireKinds) throw Broken("a catalog of no known kind");
        for (uint32_t i = 0; i < kinds; ++i) AddRows(image, out, table, i, image.Follow(at + i * 4));
    }
    return out;
}

struct Source {
    Image catalog;
    fs::path folder;
    bool garage;
    std::map<uint32_t, std::unique_ptr<Pages>> files;

    Pages* File(uint32_t page) {
        const uint32_t number = page >> 23;
        auto& file = files[number];
        const auto kind = std::ranges::find(kPageFiles, number, &PageFile::number);
        if (!file && kind != std::end(kPageFiles)) {
            const std::wstring name = garage && number == kGarageDecals.number ? kGarageDecals.name : kind->name;
            file = std::make_unique<Pages>(folder / (name + L".ppf"));
        }
        return file.get();
    }
    std::vector<uint8_t> Piece(Place place) {
        Pages* file = File(place.page);
        if (!file) throw Broken("a page of no known file");
        const auto piece = file->Piece(place);
        return {piece.begin(), piece.end()};
    }
    bool Has(Place place) {
        Pages* file = File(place.page);
        return file && file->Has(place);
    }
    Place PlaceOfRow(uint32_t row) const { return catalog.Get<Place>(row + kRowPlace); }
    uint32_t RowOf(const Part& part) const { return part.table == kRiders ? catalog.Follow(part.at) : part.at; }
};

Image Memory(const std::vector<uint8_t>& piece) {
    uint32_t base;
    std::memcpy(&base, piece.data(), 4);
    if (!base) throw Broken("pixels where a part should be");
    return Image(base, {piece.begin() + kPieceHeader, piece.end()});
}

Indexed ReadPaged(Source& source, const Image& image, uint32_t at) {
    return ReadPagedTexture(image, at, source.Piece(PlaceOf(image, at)),
                            source.Piece(PlaceOf(image, at, LevelsOf(image, at) - 1)));
}

std::vector<uint32_t> PagedTextures(Source& source, const Image& image) {
    std::vector<uint32_t> out;
    for (uint32_t at = 0; at < image.Size(); at += 4)
        if (IsPagedTexture(image, at) && source.Has(PlaceOf(image, at))) out.push_back(at);
    return out;
}

// FNV-1a
struct Print {
    uint32_t value = 0x811C9DC5;
    void Add(const uint8_t* data, size_t size) {
        for (size_t i = 0; i < size; ++i) value = (value ^ data[i]) * 0x01000193;
    }
    void Add(const std::vector<uint8_t>& data) { Add(data.data(), data.size()); }
};

uint32_t PrintOf(Source& source, const Part& part) {
    Print print;
    if (IsTextureTable(part.table)) {
        if (!source.catalog.Get(part.at)) return 0;
        print.Add(source.Piece(PlaceOf(source.catalog, part.at)));
        return print.value;
    }
    const uint32_t row = source.RowOf(part);
    const Place place = source.PlaceOfRow(row);
    if (!place.page) return 0;
    const std::vector<uint8_t> piece = source.Piece(place);
    print.Add(piece);
    if (part.table == kRiders)
        print.Add(source.catalog.At(part.at + kRiderBody, MorePart::kBodySize), MorePart::kBodySize);
    if (IsModel(part.table) || part.table == kLetters || part.table == kLargeLetters) {
        const Image image = Memory(piece);
        for (const uint32_t at : PagedTextures(source, image)) print.Add(source.Piece(PlaceOf(image, at)));
    }
    return print.value;
}

std::optional<uint32_t> Original(const Part& part) {
    const uint32_t* prints = kOriginalPrints;
    for (const Originals& table : kOriginals) {
        if (table.table == part.table && table.sub == part.sub)
            return part.index < table.count ? std::optional(prints[part.index]) : std::nullopt;
        prints += table.count;
    }
    return std::nullopt;
}

constexpr float kRimScale = 0.25f;  // of the PS2's, which are larger for more exact numbers

// A model and what it draws with, all in one page, as on the Xbox's disc.
void MakeModel(Source& source, NewPages& pages, const Part& part, MorePart& out) {
    Image image = Memory(source.Piece(source.PlaceOfRow(source.RowOf(part))));
    NewPage page;
    const std::vector<uint32_t> textures = PagedTextures(source, image);
    std::map<Place, Place> moved;
    for (const uint32_t at : textures) {
        const Place old = PlaceOf(image, at);
        const Picture picture = ReadPaged(source, image, at).Coloured();
        const auto [now, fresh] = moved.try_emplace(old);
        if (fresh) now->second = {page.AddPixels(picture), pages.Next()};
        ConvertPagedTexture(image, at, picture.width, picture.height, now->second);
    }
    if (part.table == kRiders) {
        const uint32_t others = source.catalog.Follow(part.at + kRiderOthers);
        for (uint32_t i = 0; i < std::size(out.others); ++i) {
            const std::vector<uint8_t> bones = source.Piece(source.PlaceOfRow(source.catalog.Follow(others + i * 4)));
            uint32_t base;
            std::memcpy(&base, bones.data(), 4);
            out.others[i] = {page.Add(base, std::span(bones).subspan(kPieceHeader)), pages.Next()};
        }
        std::memcpy(out.body, source.catalog.At(part.at + kRiderBody, sizeof(out.body)), sizeof(out.body));
    }
    ConvertModel(image, 0, part.table == kRims ? kRimScale : 1.0f);
    out.place = {page.Add(image.Base(), image.Bytes()), pages.Next()};
    pages.Put(page);
}

// The Xbox's pictures with a palette: sides, bytes in a row, what kind; the pixels from top to bottom, the palette.
constexpr uint32_t kPictureHeader = 0x20, kPaletteSize = 256 * 4;
void AddIndexed(Image& image, uint32_t at, const Indexed& picture) {
    const uint32_t size = picture.width * picture.height;
    const uint32_t pixels = image.AddPlain(size), palette = image.AddPlain(kPaletteSize);
    image.Set(at, uint16_t(picture.width));
    image.Set(at + 0x02, uint16_t(picture.height));
    image.Set(at + 0x04, uint16_t(picture.width));
    image.Set(at + 0x06, uint16_t(0x0105));
    image.SetPointer(at + 0x0C, pixels);
    image.SetPointer(at + 0x10, palette);
    image.Set(at + 0x14, 1u);
    std::memcpy(image.At(pixels, size), picture.indices.data(), size);
    std::memcpy(image.At(palette, kPaletteSize), picture.palette.data(),
                std::min<size_t>(kPaletteSize, picture.palette.size() * 4));
}

uint32_t Doubled(uint32_t argb) { return std::min((argb >> 24) * 255 / 128, 255u) << 24 | (argb & 0xFFFFFF); }

// The PS2's decals: sides, the palette, a pointer to the pixels, of which each run of the most common colour is that
// colour and how many more follow. The first two bytes are 1 and that colour. The tool that wrote them left the last
// run out when it was short.
constexpr uint32_t kDecalPalette = 0x08, kDecalPixels = 0x408, kMostDecal = 512;
Indexed ReadDecal(const Image& image, uint32_t at) {
    Indexed out{image.Get<uint16_t>(at + 4), image.Get<uint16_t>(at + 6), {}, {}};
    if (out.width > kMostDecal || out.height > kMostDecal) throw Broken("a decal of no known kind");
    for (uint32_t i = 0; i < 256; ++i) out.palette.push_back(Doubled(image.Get(at + kDecalPalette + i * 4)));
    const size_t size = size_t(out.width) * out.height;
    if (!size) return out;
    uint32_t from = image.Follow(at + kDecalPixels);
    const uint8_t common = image.Get<uint8_t>(from + 1);
    for (from += 2; out.indices.size() < size && from < image.Size();) {
        const uint8_t index = image.Get<uint8_t>(from++);
        size_t count = 1;
        if (index == common && from < image.Size()) count += image.Get<uint8_t>(from++);
        out.indices.insert(out.indices.end(), std::min(count, size - out.indices.size()), index);
    }
    out.indices.resize(size, common);
    return out;
}

// One with its palette as on the Xbox, but for the alpha.
Indexed ReadPlain(const Image& image) {
    Indexed out{image.Get<uint16_t>(0), image.Get<uint16_t>(2), {}, {}};
    if (out.width > kMostDecal || out.height > kMostDecal) throw Broken("a decal of no known kind");
    const uint32_t size = out.width * out.height;
    if (size) out.indices.assign(image.At(image.Follow(0x0C), size), image.At(image.Follow(0x0C), size) + size);
    for (uint32_t i = 0; i < 256; ++i) out.palette.push_back(Doubled(image.Get(image.Follow(0x10) + i * 4)));
    return out;
}

constexpr uint32_t kXboxPictureBase = 0x82A00000;
void PutImage(NewPages& pages, Image& image, MorePart& out) {
    NewPage page;
    out.place = {page.Add(image.Base(), image.Bytes()), pages.Next()};
    pages.Put(page);
}

// A decal: a pointer to its picture, one to where it starts out on the car, then both.
void MakeDecal(Source& source, NewPages& pages, const Part& part, MorePart& out) {
    constexpr uint32_t kPicture = 0x10, kStart = 0x30, kStartClass = 0x005E1474;
    const Image old = Memory(source.Piece(source.PlaceOfRow(part.at)));
    const Indexed picture = ReadDecal(old, old.Follow(0x04));
    const uint32_t start = old.Follow(0x08);

    Image image(kXboxPictureBase);
    image.Add(kPicture + kPictureHeader);
    image.SetPointer(0x04, kPicture);
    AddIndexed(image, kPicture, picture);
    const uint32_t to = image.Add(kStart);
    std::memcpy(image.At(to, kStart), old.At(start, kStart), kStart);
    image.Set(to, kStartClass);
    image.SetPointer(0x08, to);
    PutImage(pages, image, out);
}

void MakePicture(Source& source, NewPages& pages, const Part& part, MorePart& out) {
    const Image old = Memory(source.Piece(source.PlaceOfRow(part.at)));
    Indexed picture;
    if (part.table == kSecondDecals) {
        picture = ReadPlain(old);
    } else {
        const std::vector<uint32_t> textures = PagedTextures(source, old);
        if (textures.empty()) throw Broken("letters of no known kind");
        picture = ReadPaged(source, old, textures[0]);
    }
    Image image(kXboxPictureBase);
    image.Add(kPictureHeader);
    AddIndexed(image, 0, picture);
    PutImage(pages, image, out);
}

void MakeTexture(Source& source, NewPages& pages, const Part& part, MorePart& out) {
    const Picture picture = ReadPaged(source, source.catalog, part.at).Coloured();
    NewPage page;
    out.place = {page.AddPixels(picture), pages.Next()};
    pages.Put(page);
    out.width = uint16_t(picture.width);
    out.height = uint16_t(picture.height);
    const std::string name = source.catalog.Text(source.catalog.Follow(part.at + 0x78));
    std::memcpy(out.name, name.data(), std::min(name.size(), sizeof(out.name) - 1));
}

void WriteList(const fs::path& path, const std::vector<MorePart>& parts) {
    const uint32_t head[2] = {kMorePartsMagic, uint32_t(parts.size())};
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(head), sizeof(head));
    out.write(reinterpret_cast<const char*>(parts.data()), std::streamsize(parts.size() * sizeof(MorePart)));
    if (!out) throw Broken("it cannot be written");
}

std::optional<Source> Open(const fs::path& from, bool garage) {
    const fs::path file = from / (garage ? L"decal_g.pck" : L"decal.pck");
    if (std::error_code ec; !fs::is_regular_file(file, ec)) return std::nullopt;
    return Source{Image(Load(file)), from, garage, {}};
}

}  // namespace

void Fingerprints(const fs::path& from, const std::function<void(uint32_t, uint32_t, uint32_t, uint32_t)>& each) {
    std::optional<Source> source = Open(from, false);
    if (!source) return;
    for (const Part& part : PartsOf(source->catalog)) each(part.table, part.sub, part.index, PrintOf(*source, part));
}

SharedReport ConvertShared(const fs::path& from, const fs::path& to) {
    SharedReport report;
    fs::create_directories(to);
    std::map<uint32_t, NewPages> files;
    for (const PageFile& file : kPageFiles) files.emplace(file.number, NewPages(file.number + kMoreNumber, file.room));

    using Key = decltype(Part{}.Key());
    std::map<Key, MorePart> known;  // of the first catalog: whatever is not in the decals' file is the same in both
    for (const bool garage : {false, true}) {
        std::optional<Source> source = Open(from, garage);
        if (!source) continue;
        NewPages decals = garage ? NewPages(kGarageDecals.number + kMoreNumber, kGarageDecals.room) : files.at(1);
        std::vector<MorePart> parts;
        for (const Part& part : PartsOf(source->catalog)) {
            const bool own = part.table < kSharedTextures;  // in the decals' file
            const auto before = known.find(part.Key());
            if (garage && before == known.end()) continue;
            if (garage && !own) {
                parts.push_back(before->second);
                continue;
            }
            MorePart out;
            out.table = uint16_t(part.table);
            out.sub = uint16_t(part.sub);
            out.index = part.index;
            const std::optional<uint32_t> original = Original(part);
            try {
                if (!garage && original == PrintOf(*source, part)) continue;
                const Place place = IsTextureTable(part.table) ? PlaceOf(source->catalog, part.at)
                                                               : source->PlaceOfRow(source->RowOf(part));
                NewPages& pages = own ? decals : files.at(place.page ? place.page >> 23 : 1);
                if (!place.page) {
                    if (part.table != kSecondDecals && part.table != kDecals) throw Broken("a part without a place");
                } else if (IsModel(part.table)) {
                    MakeModel(*source, pages, part, out);
                } else if (IsTextureTable(part.table)) {
                    MakeTexture(*source, pages, part, out);
                } else if (part.table == kDecals) {
                    MakeDecal(*source, pages, part, out);
                } else {
                    MakePicture(*source, pages, part, out);
                }
                report.made++;
            } catch (const std::exception& e) {
                report.failed++;
                LOGW("mods: part %u of table %u.%u cannot be made the Xbox's: %s", part.index, part.table, part.sub,
                     e.what());
                if (original) continue;  // the disc's stays
                out.place = {};
            }
            parts.push_back(out);
            if (!garage) known.emplace(part.Key(), out);
        }
        if (parts.empty()) continue;
        const PageFile& kind = garage ? kGarageDecals : kPageFiles[0];
        if (!decals.Empty()) decals.Write(to / (std::wstring(kind.name) + kMore));
        std::ofstream(to / (garage ? kGarageBoth : kBoth), std::ios::binary) << "none yet";
        WriteList(to / (garage ? kGarageList : kList), parts);
    }
    for (const PageFile& file : kPageFiles)
        if (file.number != kGarageDecals.number && !files.at(file.number).Empty())
            files.at(file.number).Write(to / (std::wstring(file.name) + kMore));
    return report;
}

}  // namespace ps2
