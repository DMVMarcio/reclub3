#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// The game's tables of texts (fonts/<name>.strtbl), the same on both consoles: for each language, records that are
// found by a number made of the text's key.
namespace ps2 {

class Texts {
public:
    static constexpr uint32_t kLanguages = 10;

    explicit Texts(const std::vector<uint8_t>& file);  // throws Broken
    std::vector<uint8_t> File() const;

    // What `changed` has other than `original` goes in here, whether this has the text already or not. How many.
    uint32_t Take(const Texts& changed, const Texts& original);

private:
    struct Record {
        uint32_t id = 0;
        uint16_t where = 0;         // bits of the menus that the text is for
        std::vector<uint8_t> rest;  // font, text, sizes: as they are in the file
        bool operator==(const Record&) const = default;
    };
    struct Language {
        std::vector<Record> records;
        std::unordered_map<uint32_t, size_t> places;
        const Record* Find(uint32_t id) const;
    };
    uint32_t kind_ = 0;
    std::vector<std::string> keys_;               // sorted, small letters and capitals alike
    std::array<Language, kLanguages> languages_;  // those that the table lacks have no records
};

}  // namespace ps2
