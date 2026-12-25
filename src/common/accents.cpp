#include "common/accents.h"

#include <cstring>

namespace accents {

namespace {

constexpr Letter kLetters[] = {{u'À', u'Â'}, {u'Ä', u'Ã'}, {u'È', u'Ê'}, {u'Ö', u'Õ'}, {u'ä', u'ã'}, {u'ö', u'õ'}};
constexpr int kSize = 128;

// top left corners of the letters on their pages
struct Point {
    int x, y;
};
constexpr Point kGraveA{22, 35}, kDotsA{70, 35}, kGraveE{0, 69}, kTildeN{63, 69};              // page 4
constexpr Point kDotsO{46, 0}, kSmallDotsA{0, 69}, kSmallDotsO{91, 97}, kSmallTildeN{12, 97};  // page 5

uint32_t Get(const Page& page, int x, int y) {
    size_t at = size_t(y) * size_t(page.width) + size_t(x);
    if (page.bits == 4) return page.pixels[at / 2] >> (at % 2 * 4) & 15;
    if (page.bits == 8) return page.pixels[at];
    uint32_t color;
    std::memcpy(&color, page.pixels + at * 4, sizeof(color));
    return color;
}

void Set(const Page& page, int x, int y, uint32_t value) {
    size_t at = size_t(y) * size_t(page.width) + size_t(x);
    if (page.bits == 4) {
        uint8_t& pair = page.pixels[at / 2];
        pair = uint8_t(at % 2 ? (pair & 0x0F) | value << 4 : (pair & 0xF0) | value);
    } else if (page.bits == 8) {
        page.pixels[at] = uint8_t(value);
    } else {
        std::memcpy(page.pixels + at * 4, &value, sizeof(value));
    }
}

void Copy(const Page& page, Point from, Point to, int w, int h) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) Set(page, to.x + x, to.y + y, Get(page, from.x + x, from.y + y));
}

// the accent's rows of a letter, without it; the corner of every box is empty
void Clear(const Page& page, Point letter, int w, int from, int to) {
    uint32_t empty = Get(page, letter.x, letter.y);
    for (int y = from; y <= to; y++)
        for (int x = 0; x < w; x++) Set(page, letter.x + x, letter.y + y, empty);
}

// Page 4 has no circumflex: its shape is that of page 5, its shades are pixels of Ñ's tilde.
void Circumflex(const Page& page, Point at) {
    static constexpr const char* kShape[] = {"  a3  ", " 5dd1 ", " addd ", "5dddd1", "dd8add"};
    auto shade = [&](char c) {
        Point from = c == 'd'   ? Point{8, 3}
                     : c == 'a' ? Point{7, 3}
                     : c == '8' ? Point{9, 2}
                     : c == '5' ? Point{8, 2}
                     : c == '3' ? Point{6, 7}
                                : Point{11, 2};
        return Get(page, kTildeN.x + from.x, kTildeN.y + from.y);
    };
    for (int y = 0; y < int(std::size(kShape)); y++)
        for (int x = 0; kShape[y][x]; x++)
            if (kShape[y][x] != ' ') Set(page, at.x + x, at.y + y, shade(kShape[y][x]));
}

void ComposeCapitals(const Page& page) {
    Clear(page, kDotsA, 24, 2, 7);
    Copy(page, {kTildeN.x + 6, kTildeN.y + 2}, {kDotsA.x + 6, kDotsA.y + 2}, 10, 6);
    Clear(page, kGraveA, 24, 2, 9);
    Circumflex(page, {kGraveA.x + 9, kGraveA.y + 3});
    Clear(page, kGraveE, 20, 2, 9);
    Circumflex(page, {kGraveE.x + 7, kGraveE.y + 4});
}

// The black around the letters. The tilde fits in that of the dots, the circumflex leaves that of the grave accent.
void ComposeCapitalsOutline(const Page& page) {
    Copy(page, {kDotsA.x + 4, kDotsA.y}, {kGraveA.x + 5, kGraveA.y}, 15, 9);
    Copy(page, {kDotsA.x + 4, kDotsA.y}, {kGraveE.x + 3, kGraveE.y + 1}, 15, 8);
}

void ComposeSmall(const Page& page) {
    constexpr Point kTilde{kSmallTildeN.x + 5, kSmallTildeN.y + 2};
    Clear(page, kDotsO, 24, 2, 7);
    Copy(page, kTilde, {kDotsO.x + 8, kDotsO.y + 3}, 9, 5);
    for (Point letter : {kSmallDotsA, kSmallDotsO}) {
        Clear(page, letter, 20, 2, 6);
        Copy(page, kTilde, {letter.x + 5, letter.y + 2}, 9, 5);
    }
}

}  // namespace

std::span<const Letter> Letters() { return kLetters; }

char16_t Plain(char16_t c) {
    switch (c) {
        case u'À':
        case u'Ä':
            return u'A';
        case u'È':
            return u'E';
        case u'Ö':
            return u'O';
        case u'ä':
            return u'a';
        case u'ö':
            return u'o';
        default:
            return c;
    }
}

void Compose(std::string_view name, const Page& page) {
    if (page.width != kSize || page.height != kSize || !name.starts_with(kFont)) return;
    name.remove_prefix(kFont.size());
    if (name == "_04") ComposeCapitals(page);
    if (name == "_04s") ComposeCapitalsOutline(page);
    if (name == "_05") ComposeSmall(page);
}

}  // namespace accents
