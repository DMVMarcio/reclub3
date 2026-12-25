#include "game/letter_boxes.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>

#include "gpu/texture.h"
#include "menu/fine_letters.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

using Pages = std::vector<std::vector<planes::Box>>;

// by the address of the pixels. The game's threads fill it, the renderer's reads
std::mutex g_lock;
std::unordered_map<uint32_t, std::vector<planes::Box>> g_pages;

// a size of a movie's font: textures of the pages, the glyphs, how many, the page of each if there are several, how many
// pages. A glyph is its box on the page, then left, top, right and bottom from the pen, 16 bits each
constexpr uint32_t kTextures = 0, kGlyphs = 4, kCount = 0xA, kPageOf = 0xC, kPages = 0x10, kGlyphBytes = 12, kPlace = 4;

// of a texture of the game's library
uint32_t DataOf(uint32_t texture) {
    constexpr uint32_t kFirst = 0x14, kHeader = 8;  // its first picture, and the D3DTexture of that
    gpu::TextureDesc d;
    uint32_t first = texture ? R32(texture + kFirst) : 0;
    return first && gpu::Describe(R32(first + kHeader), d) ? d.data : 0;
}

planes::Box BoxAt(uint32_t at) { return {G<uint8_t>(at), G<uint8_t>(at + 1), G<uint8_t>(at + 2), G<uint8_t>(at + 3)}; }

void Keep(uint32_t textures, Pages&& pages) {
    std::lock_guard lock(g_lock);
    for (size_t p = 0; p < pages.size(); p++)
        if (uint32_t data = DataOf(R32(textures + uint32_t(p) * 4))) g_pages[data] = std::move(pages[p]);
}

// whenever it draws
void AddMovie(uint32_t size) {
    // one after the other draws with the same; another movie may be where a closed one was
    static thread_local uint32_t last = 0, last_data = 0;
    const uint32_t data = DataOf(R32(R32(size + kTextures)));
    if (size == last && data == last_data) return;
    last = size, last_data = data;
    Pages pages(R32(size + kPages));
    const uint32_t page_of = R32(size + kPageOf);
    for (uint32_t glyph = 0; glyph < R16(size + kCount); glyph++) {
        const size_t page = page_of ? G<uint8_t>(page_of + glyph) : 0;
        if (page < pages.size()) pages[page].push_back(BoxAt(R32(size + kGlyphs) + glyph * kGlyphBytes));
    }
    Keep(R32(size + kTextures), std::move(pages));
}

// A movie's letter fills its box to the edge, and there the soft edge that a graphics card gives it when it is shown
// larger is cut off in the middle, flat: O and D lose their round sides. The picture drawn is this much wider.
struct Room {
    int left = 0, top = 0, right = 0, bottom = 0;  // in the movie's units
    float across = 0, down = 0;                    // of the texture, for one of them
    int corner = -1;                               // the next to be drawn, below 0 for no letter
};
thread_local Room g_room;

constexpr int kPageSide = 128;

// true when a letter is at the other end of the page's rows or columns, where the texture goes on beyond this end
bool AtOtherEnd(uint32_t size, uint32_t glyph, bool columns, bool far_end) {
    const uint32_t glyphs = R32(size + kGlyphs), page_of = R32(size + kPageOf);
    auto page = [&](uint32_t g) { return page_of ? G<uint8_t>(page_of + g) : 0; };
    const planes::Box box = BoxAt(glyphs + glyph * kGlyphBytes);
    for (uint32_t g = 0; g < R16(size + kCount); g++) {
        const planes::Box b = BoxAt(glyphs + g * kGlyphBytes);
        if (!b.w || !b.h || page(g) != page(glyph)) continue;
        const bool beside =
            columns ? b.x < box.x + box.w && box.x < b.x + b.w : b.y < box.y + box.h && box.y < b.y + b.h;
        const int end = columns ? far_end ? b.y : b.y + b.h - kPageSide : far_end ? b.x : b.x + b.w - kPageSide;
        if (beside && !end) return true;
    }
    return false;
}

Room RoomAround(uint32_t size, uint32_t glyph) {
    const uint32_t at = R32(size + kGlyphs) + glyph * kGlyphBytes;
    const planes::Box box = BoxAt(at);
    if (!box.w || !box.h) return {};
    const auto place = [&](uint32_t i) { return int(G<int16_t>(at + kPlace + i * 2)); };
    const float wide = float(place(2) - place(0)) / float(box.w), high = float(place(3) - place(1)) / float(box.h);
    if (wide <= 0 || high <= 0) return {};
    const int across = int(std::lround(wide / 2)), down = int(std::lround(high / 2));  // half a pixel of the page
    Room room{across, down, across, down, 1 / (wide * kPageSide), 1 / (high * kPageSide), 0};
    if (box.x == 0 && AtOtherEnd(size, glyph, false, false)) room.left = 0;
    if (box.y == 0 && AtOtherEnd(size, glyph, true, false)) room.top = 0;
    if (box.x + box.w == kPageSide && AtOtherEnd(size, glyph, false, true)) room.right = 0;
    if (box.y + box.h == kPageSide && AtOtherEnd(size, glyph, true, true)) room.bottom = 0;
    return room;
}

}  // namespace

// a corner of a letter, cdecl(x, y, scale), with its place on the texture set before: right or left below, then above
X86_EXTERN_FUNC(__imp__sub_00066C10);
X86_FUNC(sub_00066C10) {
    if (g_room.corner >= 0) {
        constexpr uint32_t kAcross = 0x559A64, kDown = 0x559A70;  // on the texture
        const int corner = g_room.corner++;
        const int x = corner % 2 ? -g_room.left : g_room.right, y = corner < 2 ? g_room.bottom : -g_room.top;
        G<int32_t>(ctx.esp + 4) += x;
        G<int32_t>(ctx.esp + 8) += y;
        G<float>(kAcross) += float(x) * g_room.across;
        G<float>(kDown) += float(y) * g_room.down;
    }
    __imp__sub_00066C10(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_00066CA0);

namespace letter_boxes {

void DrawMovieLetter(X86Context& ctx, uint8_t* base) {
    AddMovie(ctx.ecx);
    if (fine_letters::g_on) g_room = RoomAround(ctx.ecx, R32(ctx.esp + 16));
    __imp__sub_00066CA0(ctx, base);
    g_room.corner = -1;
}

void AddFont(uint32_t font) {
    // textures of the pages and how many, the first glyph after each page; the glyphs, their characters first
    constexpr uint32_t kFontTextures = 0, kFontPages = 4, kEnds = 0x20, kFontGlyphs = 0x64, kBox = 4;
    Pages pages(R16(font + kFontPages));
    uint32_t glyph = 0;
    for (size_t p = 0; p < pages.size(); p++)
        for (; glyph < R32(R32(font + kEnds) + uint32_t(p) * 4); glyph++)
            pages[p].push_back(BoxAt(R32(font + kFontGlyphs) + glyph * kGlyphBytes + kBox));
    Keep(R32(font + kFontTextures), std::move(pages));
}

std::vector<planes::Box> Of(uint32_t data) {
    std::lock_guard lock(g_lock);
    auto page = g_pages.find(data);
    return page == g_pages.end() ? std::vector<planes::Box>() : page->second;
}

}  // namespace letter_boxes
