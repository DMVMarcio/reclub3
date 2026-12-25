#include "menu/game_font.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/accents.h"
#include "common/archive.h"
#include "common/language.h"
#include "core/log.h"

namespace game_font {

namespace {

// .fonttex: this header, the glyphs, the number of pages and, for each, the first glyph after it
constexpr size_t kGlyphCount = 44;
struct FileGlyph {
    char code[4];
    uint8_t x, y, w, h;
    int8_t top;      // from the base line
    int8_t narrows;  // the box is this much wider than the letter
};
static_assert(sizeof(FileGlyph) == 10);
constexpr int kSpacing = 3, kSpace = 10;  // the header's third and fourth words

// .tex: width, height, format and four more words of 16 bits, a palette of BGRA, the pixels
constexpr size_t kTexHeader = 14;
constexpr uint16_t kPalette8 = 14, kPalette4 = 16;

struct Page {
    int face, outline;  // rectangles in ImGui's texture
};
struct Glyph {
    FileGlyph file;
    size_t page;
};
struct Loaded {
    std::vector<Page> pages;
    std::unordered_map<char16_t, Glyph> glyphs;
};
Loaded g_faces[2];

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;  // RGBA
};

bool ReadPicture(Archive& archive, const std::string& name, Picture& out) {
    std::vector<uint8_t> data;
    if (!archive.Read(name, data) || data.size() < kTexHeader) return false;
    uint16_t head[3];
    std::memcpy(head, data.data(), sizeof(head));
    size_t colors = head[2] == kPalette8 ? 256 : 16, count = size_t(head[0]) * head[1];
    size_t pixels = kTexHeader + colors * 4;
    if ((head[2] != kPalette8 && head[2] != kPalette4) || data.size() < pixels + count * (colors == 256 ? 2 : 1) / 2)
        return false;
    if (language::Translated()) {
        std::string_view page = std::string_view(name).substr(name.rfind('/') + 1);
        accents::Compose(page.substr(0, page.rfind('.')), {&data[pixels], head[0], head[1], colors == 256 ? 8 : 4});
    }
    out = {head[0], head[1], std::vector<uint32_t>(count)};
    for (size_t i = 0; i < count; i++) {
        uint8_t index = colors == 256 ? data[pixels + i] : data[pixels + i / 2] >> (i % 2 * 4) & 15;
        const uint8_t* bgra = &data[kTexHeader + size_t(index) * 4];
        out.pixels[i] = IM_COL32(bgra[2], bgra[1], bgra[0], bgra[3]);
    }
    return true;
}

struct Pending {
    int rect;
    Picture picture;
};

int AddPicture(Archive& archive, const std::string& name, std::vector<Pending>& pending) {
    Picture picture;
    if (!ReadPicture(archive, name, picture)) {
        LOGE("menu: no font picture %s", name.c_str());
        return -1;
    }
    int rect = ImGui::GetIO().Fonts->AddCustomRectRegular(picture.w, picture.h);
    pending.push_back({rect, std::move(picture)});
    return rect;
}

void LoadFace(Loaded& face, const std::string& name, Archive& fonts, Archive& pictures, std::vector<Pending>& pending) {
    std::vector<uint8_t> data;
    if (!fonts.Read("fonts/" + name + ".fonttex", data) || data.size() < kGlyphCount + 4) {
        LOGE("menu: no font %s", name.c_str());
        return;
    }
    auto word = [&](size_t at) {
        uint32_t value = 0;
        if (at + 4 <= data.size()) std::memcpy(&value, &data[at], 4);
        return value;
    };
    size_t count = word(kGlyphCount), glyphs = kGlyphCount + 4, ends = glyphs + count * sizeof(FileGlyph);
    if (ends + 4 > data.size()) return;
    size_t pages = word(ends);
    for (size_t p = 0, i = 0; p < pages; p++) {
        std::string page = "fonts/texture_x/" + name + "_0" + std::to_string(p);
        face.pages.push_back(
            {AddPicture(pictures, page + ".tex", pending), AddPicture(pictures, page + "s.tex", pending)});
        for (; i < word(ends + 4 + p * 4) && i < count; i++) {
            FileGlyph glyph;
            std::memcpy(&glyph, &data[glyphs + i * sizeof(glyph)], sizeof(glyph));
            char16_t code;
            std::memcpy(&code, glyph.code, sizeof(code));
            if (language::Translated() && name == accents::kFont) {
                for (auto [was, now] : accents::Letters())
                    if (code == was) code = now;
            }
            face.glyphs.try_emplace(code, Glyph{glyph, p});
        }
    }
}

void DrawPart(ImDrawList* list, int rect, const FileGlyph& g, ImVec2 at, float scale, ImU32 color) {
    if (rect < 0) return;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImFontAtlasCustomRect* page = atlas->GetCustomRectByIndex(rect);
    ImVec2 from(at.x, at.y + g.top * scale), to(from.x + g.w * scale, from.y + g.h * scale);
    ImVec2 uv(float(page->X + g.x), float(page->Y + g.y));
    float across = 1.0f / float(atlas->TexWidth), down = 1.0f / float(atlas->TexHeight);
    list->AddImage(atlas->TexID, from, to, {uv.x * across, uv.y * down}, {(uv.x + g.w) * across, (uv.y + g.h) * down},
                   color);
}

// ImGui's texture at a point between its pixels
float AlphaAt(const uint8_t* pixels, int width, float x, float y) {
    float left = std::floor(x), top = std::floor(y), across = x - left, down = y - top;
    auto alpha = [&](int dx, int dy) {
        return float(pixels[(size_t(int(top) + dy) * size_t(width) + size_t(int(left) + dx)) * 4 + 3]) / 255;
    };
    return (alpha(0, 0) * (1 - across) + alpha(1, 0) * across) * (1 - down) +
           (alpha(0, 1) * (1 - across) + alpha(1, 1) * across) * down;
}

}  // namespace

void Load() {
    Archive fonts, pictures;
    if (!fonts.Open("assets_x.dat") || !pictures.Open("assets_x.dat_1")) {
        LOGE("menu: the game's archives cannot be read, its fonts are missing");
        return;
    }
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    ImGui::GetIO().FontDefault = atlas->AddFontDefault();  // the settings panel's
    std::vector<Pending> pending;
    LoadFace(g_faces[size_t(Face::Menu)], "smallspace", fonts, pictures, pending);
    LoadFace(g_faces[size_t(Face::Title)], "bigstencil", fonts, pictures, pending);
    uint8_t* texture = nullptr;
    int width = 0, height = 0;
    atlas->GetTexDataAsRGBA32(&texture, &width, &height);
    for (const Pending& p : pending) {
        const ImFontAtlasCustomRect* to = atlas->GetCustomRectByIndex(p.rect);
        for (int y = 0; y < p.picture.h; y++)
            std::memcpy(texture + (size_t(to->Y + y) * size_t(width) + to->X) * 4,
                        &p.picture.pixels[size_t(y) * size_t(p.picture.w)], size_t(p.picture.w) * 4);
    }
}

float Width(Face face, std::u16string_view text, float scale) {
    const auto& glyphs = g_faces[size_t(face)].glyphs;
    int width = 0;
    for (char16_t c : text) {
        auto found = glyphs.find(c);
        width += found == glyphs.end() ? kSpace : found->second.file.w + found->second.file.narrows + kSpacing;
    }
    return float(width) * scale;
}

bool IsButton(char16_t c) {
    switch (c) {
        case kButtonA:
        case kButtonB:
        case kButtonX:
        case kButtonY:
        case kButtonWhite:
        case kButtonBlack:
        case kTriggerLeft:
        case kTriggerRight:
            return true;
        default:
            return false;
    }
}

void Draw(ImDrawList* list, Face face, ImVec2 at, float scale, ImU32 color, std::u16string_view text) {
    const Loaded& loaded = g_faces[size_t(face)];
    ImU32 alpha = color & IM_COL32_A_MASK;
    // every outline first, or one would cover the letter before
    for (bool outline : {true, false}) {
        float x = at.x;
        for (char16_t c : text) {
            auto found = loaded.glyphs.find(c);
            if (found == loaded.glyphs.end()) {
                x += kSpace * scale;
                continue;
            }
            const auto& [glyph, page] = found->second;
            ImU32 tint = outline || IsButton(c) ? alpha | IM_COL32(255, 255, 255, 0) : color;
            DrawPart(list, outline ? loaded.pages[page].outline : loaded.pages[page].face, glyph, {x, at.y}, scale,
                     tint);
            x += float(glyph.w + glyph.narrows + kSpacing) * scale;
        }
    }
}

void DrawCentered(ImDrawList* list, Face face, ImVec2 middle, float scale, ImU32 color, char16_t sign) {
    const auto& glyphs = g_faces[size_t(face)].glyphs;
    auto found = glyphs.find(sign);
    if (found == glyphs.end()) return;
    const FileGlyph& g = found->second.file;
    // the boxes of the signs leave their outline's margin below and on the right
    constexpr float kMargin = 2.0f;
    ImVec2 at(middle.x - (g.w - kMargin) / 2 * scale, middle.y - (g.top + (g.h - kMargin) / 2.0f) * scale);
    Draw(list, face, at, scale, color, {&sign, 1});
}

void Print(Coverage& to, Face face, ImVec2 at, float scale, std::u16string_view text) {
    const Loaded& loaded = g_faces[size_t(face)];
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    uint8_t* pixels = nullptr;
    int width = 0, height = 0;
    atlas->GetTexDataAsRGBA32(&pixels, &width, &height);
    for (char16_t c : text) {
        auto found = loaded.glyphs.find(c);
        if (found == loaded.glyphs.end()) {
            at.x += kSpace * scale;
            continue;
        }
        const auto& [glyph, page] = found->second;
        if (int rect = loaded.pages[page].face; rect >= 0) {
            const ImFontAtlasCustomRect* from = atlas->GetCustomRectByIndex(rect);
            float top = at.y + glyph.top * scale;
            for (int y = std::max(0, int(top)); y < std::min(to.h, int(std::ceil(top + glyph.h * scale))); y++) {
                for (int x = std::max(0, int(at.x)); x < std::min(to.w, int(std::ceil(at.x + glyph.w * scale))); x++) {
                    ImVec2 in((float(x) + 0.5f - at.x) / scale - 0.5f, (float(y) + 0.5f - top) / scale - 0.5f);
                    if (in.x < 0 || in.y < 0 || in.x > float(glyph.w - 1) || in.y > float(glyph.h - 1)) continue;
                    float& amount = to.amount[size_t(y) * size_t(to.w) + size_t(x)];
                    amount = std::max(amount, AlphaAt(pixels, width, float(from->X + glyph.x) + in.x,
                                                      float(from->Y + glyph.y) + in.y));
                }
            }
        }
        at.x += float(glyph.w + glyph.narrows + kSpacing) * scale;
    }
}

}  // namespace game_font
