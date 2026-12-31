#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

#include "common/ps2/picture.h"

// The files of which the game loads one page at a time: the parts that every vehicle may have. A page is a row of
// pieces, each with a header of 0x20 bytes: a picture of memory, as in image.h, or the pixels of a texture.
namespace ps2 {

constexpr uint32_t kPieceHeader = 0x20;

class Pages {
public:
    explicit Pages(const std::filesystem::path& file);  // throws Broken

    // The piece there, its header included, until the next is asked for.
    std::span<const uint8_t> Piece(Place place);
    bool Has(Place place);

private:
    std::ifstream in_;
    std::vector<uint32_t> table_;
    std::vector<uint8_t> page_;
    uint32_t shown_ = 0xFFFFFFFF;
};

// One of the Xbox's, being made.
class NewPage {
public:
    uint32_t Add(uint32_t base, std::span<const uint8_t> memory);  // where it is in the page
    uint32_t AddPixels(const Picture& picture);
    const std::vector<uint8_t>& Bytes() const { return bytes_; }

private:
    std::vector<uint8_t> bytes_;
};

class NewPages {
public:
    // `number`: the file's for the game. `size`: of the room that the game has for a page, which grows when one asks.
    NewPages(uint32_t number, uint32_t size) : number_(number), size_(size) {}

    uint32_t Next() const { return number_ << 23 | uint32_t(pages_.size()); }  // the page that Put will make
    void Put(const NewPage& page);
    bool Empty() const { return pages_.empty(); }
    void Write(const std::filesystem::path& file) const;

private:
    uint32_t number_, size_;
    std::vector<std::vector<uint8_t>> pages_;
};

}  // namespace ps2
