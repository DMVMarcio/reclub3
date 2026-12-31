#include "common/ps2/pages.h"

#include <algorithm>
#include <bit>
#include <cstring>

#include "common/ps2/blocks.h"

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
    const Packed packed = Pack(picture);
    bytes_.resize((bytes_.size() + 127) & ~size_t(127), 0);
    const uint32_t at = uint32_t(bytes_.size()), data = uint32_t(packed.blocks.size());
    bytes_.resize(at + ((kPixels + data + 127) & ~127u), 0);

    const uint32_t across = uint32_t(std::countr_zero(packed.width)), down = uint32_t(std::countr_zero(packed.height));
    Set(bytes_, at + kPieceSize, uint32_t(bytes_.size()) - at);
    Set(bytes_, at + 0x10, kFill);
    Set(bytes_, at + kPieceKind, (across + down) * 2 + (packed.clear ? 4 : 5));
    Set(bytes_, at + 0x1C, kFill);
    Set(bytes_, at + 0x20, 0x00040001u);  // a texture, used once
    Set(bytes_, at + 0x24, kToolAddress + at);
    Set(bytes_, at + 0x2C, packed.format);
    std::memcpy(bytes_.data() + at + kPixels, packed.blocks.data(), data);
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
