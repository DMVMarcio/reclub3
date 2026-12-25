#include "common/utf8.h"

#include <cstdint>

namespace utf8 {

std::u16string To16(std::string_view text) {
    std::u16string out;
    for (size_t i = 0; i < text.size();) {
        auto lead = uint8_t(text[i++]);
        int more = lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
        uint32_t c = more == 2 ? lead & 15 : more == 1 ? lead & 31 : lead;
        for (; more && i < text.size(); more--) c = c << 6 | (uint8_t(text[i++]) & 63);
        out += char16_t(c);
    }
    return out;
}

std::string From(std::u16string_view text) {
    std::string out;
    for (char16_t c : text) {
        if (c < 0x80) {
            out += char(c);
            continue;
        }
        if (c < 0x800)
            out += char(0xC0 | c >> 6);
        else
            out += {char(0xE0 | c >> 12), char(0x80 | (c >> 6 & 63))};
        out += char(0x80 | (c & 63));
    }
    return out;
}

}  // namespace utf8
