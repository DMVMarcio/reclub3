#include "common/ps2/pages.h"

// a copy of its own, as the SDK's pack_memory.cpp has
#define STB_DXT_IMPLEMENTATION
#define STB_DXT_STATIC
#include <stb_dxt.h>

#include <algorithm>
#include <bit>
#include <cstring>

namespace ps2 {
namespace {

// The file: what it is, how many pages, the most bytes of one, then for each page its sector in the lower 19 bits and
// its sectors in the upper 12.
constexpr uint32_t kMagic = 0x35306670;  // "pf05"
constexpr uint32_t kTable = 12, kSector = 0x800, kSectorBits = 19, kLengthShift = 20;
constexpr uint32_t kFirstPage = 0x10000, kMostPages = (kFirstPage - kTable) / 4;  // the game reads no more at once
// In a page
constexpr uint32_t kPieceSize = 0x0C, kPieceKind = 0x14, kMemory = 0xFFFF0000;
constexpr uint32_t kFill = 0xCDCDCDCD;
// Of the Xbox's pixels: Direct3D's header after the piece's, whose address the tools of the discs' makers left there,
// and the pixels at a multiple of 128.
constexpr uint32_t kPixels = 0x80, kToolAddress = 0x02A6BF00;
constexpr uint32_t kDxt1 = 0x0C, kDxt5 = 0x0F;

void Set(std::vector<uint8_t>& bytes, size_t at, uint32_t value) { std::memcpy(bytes.data() + at, &value, 4); }

}  // namespace

Pages::Pages(const std::filesystem::path& file) : in_(file, std::ios::binary) {
    uint32_t head[3] = {};
    in_.read(reinterpret_cast<char*>(head), sizeof(head));
    if (!in_ || head[0] != kMagic || head[1] > kMostPages) throw Broken("not a file of pages");
    table_.resize(head[1]);
    in_.read(reinterpret_cast<char*>(table_.data()), std::streamsize(table_.size() * 4));
    if (!in_) throw Broken("cut short");
}

std::span<const uint8_t> Pages::Piece(Place place) {
    const uint32_t page = place.page & 0x7FFFFF;
    if (page >= table_.size()) throw Broken("a page that is not there");
    if (page != shown_) {
        const uint32_t entry = table_[page];
        shown_ = page;
        page_.assign(size_t(entry >> kLengthShift) * kSector, 0);
        in_.clear();
        in_.seekg(std::streamoff(entry & ((1u << kSectorBits) - 1)) * kSector);
        in_.read(reinterpret_cast<char*>(page_.data()), std::streamsize(page_.size()));  // the last one may be short
    }
    if (place.offset + uint64_t(kPieceHeader) > page_.size()) throw Broken("a piece outside of its page");
    uint32_t size;
    std::memcpy(&size, page_.data() + place.offset + kPieceSize, 4);
    if (size < kPieceHeader || size > page_.size() - place.offset) throw Broken("a piece outside of its page");
    return {page_.data() + place.offset, size};
}

bool Pages::Has(Place place) {
    try {
        Piece(place);
        return true;
    } catch (const Broken&) {
        return false;
    }
}

uint32_t NewPage::Add(uint32_t base, std::span<const uint8_t> memory) {
    const uint32_t at = uint32_t(bytes_.size()), size = (kPieceHeader + uint32_t(memory.size()) + 15) & ~15u;
    bytes_.resize(at + size, 0);
    const uint32_t head[8] = {base, 0, 0, size, kFill, kMemory, 0, kFill};
    std::memcpy(bytes_.data() + at, head, sizeof(head));
    std::memcpy(bytes_.data() + at + kPieceHeader, memory.data(), memory.size());
    return at;
}

uint32_t NewPage::AddPixels(const Picture& picture) {
    const uint32_t width = std::max(picture.width, 4u), height = std::max(picture.height, 4u);
    const bool clear = std::ranges::any_of(picture.pixels, [](uint32_t pixel) { return pixel >> 24 != 255; });
    const uint32_t block = clear ? 16 : 8, data = width / 4 * (height / 4) * block;
    bytes_.resize((bytes_.size() + 127) & ~size_t(127), 0);
    const uint32_t at = uint32_t(bytes_.size());
    bytes_.resize(at + ((kPixels + data + 127) & ~127u), 0);

    const uint32_t across = uint32_t(std::countr_zero(width)), down = uint32_t(std::countr_zero(height));
    Set(bytes_, at + kPieceSize, uint32_t(bytes_.size()) - at);
    Set(bytes_, at + 0x10, kFill);
    Set(bytes_, at + kPieceKind, (across + down) * 2 + (clear ? 4 : 5));
    Set(bytes_, at + 0x1C, kFill);
    Set(bytes_, at + 0x20, 0x00040001u);  // a texture, used once
    Set(bytes_, at + 0x24, kToolAddress + at);
    Set(bytes_, at + 0x2C, 0x00010029u | (clear ? kDxt5 : kDxt1) << 8 | across << 20 | down << 24);

    for (uint32_t y = 0, to = at + kPixels; y < height; y += 4)
        for (uint32_t x = 0; x < width; x += 4, to += block) {
            uint8_t rgba[64];
            for (uint32_t i = 0; i < 16; ++i) {
                const uint32_t px = std::min(x + i % 4, picture.width - 1),
                               py = std::min(y + i / 4, picture.height - 1);
                const uint32_t pixel = picture.pixels[py * picture.width + px];
                const uint8_t four[4] = {uint8_t(pixel >> 16), uint8_t(pixel >> 8), uint8_t(pixel),
                                         uint8_t(pixel >> 24)};
                std::memcpy(rgba + i * 4, four, 4);
            }
            stb_compress_dxt_block(bytes_.data() + to, rgba, clear, STB_DXT_HIGHQUAL);
        }
    return at;
}

void NewPages::Put(const NewPage& page) {
    std::vector<uint8_t> bytes = page.Bytes();
    bytes.resize((bytes.size() + kPieceHeader + kSector - 1) / kSector * kSector, 0);  // an empty piece ends it
    if (pages_.size() >= kMostPages) throw Broken("too many pages");
    size_ = std::max(size_, uint32_t(bytes.size()));
    pages_.push_back(std::move(bytes));
}

void NewPages::Write(const std::filesystem::path& file) const {
    std::vector<uint8_t> head(kFirstPage, 0);
    Set(head, 0, kMagic);
    Set(head, 4, uint32_t(pages_.size()));
    Set(head, 8, size_);
    uint32_t sector = kFirstPage / kSector;
    for (size_t i = 0; i < pages_.size(); ++i) {
        const uint32_t sectors = uint32_t(pages_[i].size() / kSector);
        Set(head, kTable + i * 4, sector | sectors << kLengthShift);
        sector += sectors;
    }
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(head.data()), std::streamsize(head.size()));
    for (const auto& page : pages_) out.write(reinterpret_cast<const char*>(page.data()), std::streamsize(page.size()));
    if (!out) throw Broken("it cannot be written");
}

}  // namespace ps2
