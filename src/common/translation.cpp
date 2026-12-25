#include "common/translation.h"

#include <cstdint>
#include <unordered_map>

namespace translation {

namespace {

struct Entry {
    uint64_t code;
    const char16_t* text;
};

const Entry kPortuguese[] = {
#include "common/portuguese.inc"
};

// FNV-1a over the text's 16-bit units, as in tools/translation.py
uint64_t Code(std::u16string_view text) {
    uint64_t code = 0xCBF29CE484222325;
    for (char16_t unit : text) code = (code ^ unit) * 0x100000001B3;
    return code;
}

}  // namespace

const char16_t* Find(std::u16string_view english) {
    static const std::unordered_map<uint64_t, const char16_t*> texts = [] {
        std::unordered_map<uint64_t, const char16_t*> all;
        for (const Entry& e : kPortuguese) all.emplace(e.code, e.text);
        return all;
    }();
    auto found = texts.find(Code(english));
    return found == texts.end() ? nullptr : found->second;
}

}  // namespace translation
