// The game in Portuguese, over the English one: its texts are replaced as it reads them, and its menus' font gets the
// letters it lacks.
#include "common/translation.h"

#include <cstring>
#include <string>

#include "common/accents.h"
#include "common/language.h"
#include "game/letter_boxes.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kAllocate = 0x1B3B90;  // cdecl(bytes)
constexpr uint32_t kFree = 0x1B3C00;      // cdecl(address)

constexpr uint32_t kRecordText = 8;  // of a record of the text table: its characters of 16 bits, allocated

constexpr uint32_t kSubtitleBytes = 0xF0;  // of the reader's buffer for one, on its stack

// a font of the game
constexpr uint32_t kGlyphs = 0x64;   // 12 bytes each, the character first
constexpr uint32_t kGlyphOf = 0x6C;  // the glyph of each character up to 0xFF, a byte each
constexpr uint32_t kGlyphBytes = 12;

// a picture before its upload
constexpr uint32_t kPictureWidth = 0, kPictureHeight = 2, kPictureKind = 6, kPicturePixels = 0xC;
constexpr uint8_t kColors = 1, kPalette8 = 5, kPalette4 = 6;

// a font of a movie
constexpr uint32_t kMovieGlyphs = 8, kMovieCodes = 0x10;       // how many, and the character of each, 16 bits
constexpr uint32_t kMovieAscii = 0x18;                         // the glyph of each character up to 0x7F, a byte each
constexpr uint32_t kMovieSizes = 0x98, kMovieSizeList = 0xA0;  // the font drawn as pictures, one of each size
constexpr uint32_t kSizeBoxes = 4;                             // of such a size: a Box of each glyph
struct Box {
    uint8_t u, v, w, h;                // on the page
    int16_t left, top, right, bottom;  // from the pen, y downwards
};

// The small fonts have the accents alone. In the others they are cut from a letter, above the same one without it.
struct Accent {
    char16_t alone, letter, plain;
};
constexpr Accent kCircumflex{0x2C6, u'ê', u'e'}, kTilde{0x2DC, u'Ñ', u'N'};
// what the movies' fonts lack, and the letters of the same width that stand for them in the text
struct Composed {
    char16_t now, was, letter;
    const Accent& accent;
};
constexpr Composed kMovieLetters[] = {{u'Â', u'À', u'A', kCircumflex}, {u'Ã', u'Ä', u'A', kTilde},
                                      {u'Ê', u'È', u'E', kCircumflex}, {u'Ô', u'Ò', u'O', kCircumflex},
                                      {u'Õ', u'Ö', u'O', kTilde},      {u'ã', u'ä', u'a', kTilde},
                                      {u'ô', u'ò', u'o', kCircumflex}, {u'õ', u'ö', u'o', kTilde}};
uint32_t g_movie_font = 0;  // of the changing text being drawn, in Portuguese

// the number of a character in a movie's font, -1 without it
int MovieGlyph(uint32_t font, char16_t c) {
    int count = G<int16_t>(font + kMovieGlyphs);
    for (int i = 0; i < count; i++)
        if (R16(R32(font + kMovieCodes) + uint32_t(i) * 2) == c) return i;
    return c < 0x80 ? G<uint8_t>(font + kMovieAscii + c) : -1;
}

bool HasSize(uint32_t font, uint32_t size) {
    int count = G<int16_t>(font + kMovieSizes);
    for (int i = 0; i < count; i++)
        if (R32(font + kMovieSizeList + uint32_t(i) * 4) == size) return true;
    return false;
}

// the text for the screen, empty when the game's stays
std::u16string Replacement(std::u16string_view english) {
    if (const char16_t* text = translation::Find(english)) return text;
    std::u16string plain(english);
    for (char16_t& c : plain) c = accents::Plain(c);
    return plain == english ? std::u16string() : plain;
}

void ComposePicture(uint32_t picture, std::string_view name) {
    uint8_t kind = G<uint8_t>(picture + kPictureKind);
    int bits = kind == kColors ? 32 : kind == kPalette8 ? 8 : kind == kPalette4 ? 4 : 0;
    if (!bits) return;
    accents::Compose(name, {static_cast<uint8_t*>(HostPtr(R32(picture + kPicturePixels))), R16(picture + kPictureWidth),
                            R16(picture + kPictureHeight), bits});
}

}  // namespace

// one record of the text table, thiscall(stream, group mask, keep its id); al: the record is of the group
X86_EXTERN_FUNC(__imp__sub_000EA320);
X86_FUNC(sub_000EA320) {
    uint32_t record = ctx.ecx;
    __imp__sub_000EA320(ctx, base);
    if (!language::Translated() || !(ctx.eax & 0xFF)) return;
    uint32_t old = R32(record + kRecordText);
    std::u16string text = Replacement(static_cast<const char16_t*>(HostPtr(old)));
    if (text.empty()) return;
    uint32_t result = ctx.eax, bytes = uint32_t(text.size() + 1) * 2;
    uint32_t copy = CallGuest(ctx, kAllocate, {bytes});
    if (copy) {
        std::memcpy(HostPtr(copy), text.c_str(), bytes);
        W32(record + kRecordText, copy);
        CallGuest(ctx, kFree, {old});
    }
    ctx.eax = result;
}

// A line of a movie's subtitles, one byte a character, about to be copied out of the reader's buffer: the address of its
// English text is the argument just pushed (hook in config/game.toml).
void TranslateSubtitle(X86Context& ctx, uint8_t*) {
    if (!language::Translated()) return;
    char* line = static_cast<char*>(HostPtr(R32(ctx.esp)));
    std::u16string english;
    for (const char* c = line; *c; c++) english += char16_t(uint8_t(*c));
    const char16_t* text = translation::Find(english);
    if (!text) return;
    uint32_t size = 0;
    for (; text[size] && size < kSubtitleBytes; size++) line[size] = char(text[size]);
    line[size] = 0;
}

// The game's settings go back to their defaults, eax: the movies have subtitles, as in any language but English (hook in
// config/game.toml).
void SubtitlesByDefault(X86Context& ctx, uint8_t*) {
    if (language::Translated()) ctx.eax = 1;
}

// a font's file and pages, thiscall(name, .)
X86_EXTERN_FUNC(__imp__sub_000EBDA0);
X86_FUNC(sub_000EBDA0) {
    uint32_t font = ctx.ecx, name = R32(ctx.esp + 4);
    bool lacks = language::Translated() && ReadCString(name) == accents::kFont;
    __imp__sub_000EBDA0(ctx, base);
    if (!(ctx.eax & 0xFF)) return;
    letter_boxes::AddFont(font);
    if (!lacks) return;
    for (auto [was, now] : accents::Letters()) {
        uint8_t glyph = G<uint8_t>(font + kGlyphOf + was);
        W32(R32(font + kGlyphs) + glyph * kGlyphBytes, now);
        G<uint8_t>(font + kGlyphOf + now) = glyph;
    }
}

// a .tex of the game, cdecl(name, .): the picture, 0 without one
X86_EXTERN_FUNC(__imp__sub_002D7710);
X86_FUNC(sub_002D7710) {
    std::string name;
    if (language::Translated()) name = ReadCString(R32(ctx.esp + 4));
    __imp__sub_002D7710(ctx, base);
    if (name.empty() || !ctx.eax) return;
    ComposePicture(ctx.eax, std::string_view(name).substr(name.find_last_of("/\\") + 1));
}

// A changing text of a movie, about to be measured and drawn: esi its font, edi the text in UTF-8, a copy when the game
// set it (hook in config/game.toml). The letters that the font lacks go as others, to be drawn below.
void MovieLetters(X86Context& ctx, uint8_t*) {
    g_movie_font = 0;
    if (!language::Translated()) return;
    g_movie_font = R32(ctx.esp + 0x14);
    char* text = static_cast<char*>(HostPtr(ctx.edi));
    for (; *text; text++) {
        if (uint8_t(text[0]) != 0xC3) continue;  // U+00C0 to U+00FF
        char16_t c = char16_t(0xC0 | (text[1] & 0x3F));
        for (const Composed& letter : kMovieLetters)
            if (letter.now == c) text[1] = char(0x80 | (letter.was & 0x3F));
    }
}

// one letter of a movie's text, thiscall(x, y, scale, number) on the font's size
X86_FUNC(sub_00066CA0) {
    uint32_t size = ctx.ecx, font = g_movie_font;
    int glyph = int(R32(ctx.esp + 16));
    const Composed* letter = nullptr;
    if (font && HasSize(font, size))
        for (const Composed& l : kMovieLetters)
            if (R16(R32(font + kMovieCodes) + uint32_t(glyph) * 2) == l.was) letter = &l;
    if (!letter) return letter_boxes::DrawMovieLetter(ctx, base);
    int plain = MovieGlyph(font, letter->letter), alone = MovieGlyph(font, letter->accent.alone),
        whole = MovieGlyph(font, letter->accent.letter), bare = MovieGlyph(font, letter->accent.plain);
    int accent = alone < 0 ? whole : alone;
    if (plain < 0 || accent < 0 || bare < 0) return letter_boxes::DrawMovieLetter(ctx, base);
    auto* boxes = static_cast<Box*>(HostPtr(R32(size + kSizeBoxes)));
    uint32_t x = R32(ctx.esp + 4), y = R32(ctx.esp + 8), scale = R32(ctx.esp + 12);
    Box kept = boxes[accent], &box = boxes[accent];
    if (alone < 0 && box.bottom > box.top) {  // the call below writes its corners at once, the box can go back after it
        box.h = uint8_t(kept.h * (boxes[bare].top - kept.top) / (kept.bottom - kept.top));
        box.bottom = boxes[bare].top;
    }
    // over the middle of the letter, as high as the accent of the one in its place
    int across = (boxes[plain].left + boxes[plain].right - box.left - box.right) / 2;
    int down = boxes[glyph].top - box.top;
    CallGuest(ctx, 0x66CA0, {x + uint32_t(across), y + uint32_t(down), scale, uint32_t(accent)});
    box = kept;
    ctx.ecx = size;
    W32(ctx.esp + 16, uint32_t(plain));
    letter_boxes::DrawMovieLetter(ctx, base);
}
