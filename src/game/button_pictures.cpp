#include "game/button_pictures.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

#include "app/app.h"
#include "gpu/texturedumper.h"
#include "input/pad_signs.h"
#include "menu/pad_button.h"

using gpu::texturedumper::Image;

namespace {

// known by the runtime's name for their pixels (texturedumper::Key), so a mod's own are left alone
struct Alone {
    uint64_t key;
    const char* control;
    bool ring;  // around the ball
};
constexpr Alone kAlone[] = {
    {0xCD78E2DE22214CF5, "a", false},           {0xB9E20669B1CE34ED, "a", true},
    {0x4DCA43D0809F7D69, "b", false},           {0x32070BEF298DC9CD, "b", true},
    {0xA994453E6E188BBD, "x", false},           {0xB4DF149634828CB9, "x", true},
    {0x548C14E024AFA643, "y", false},           {0xB63CE8CE884A3BCD, "y", true},
    {0xA43E41925BD3C263, "white", true},        {0x51553FEE7EF85CAA, "black", true},
    {0x293DC9635D217F30, "left_trigger", true}, {0xD791A69C35EF2478, "right_trigger", true},
};
constexpr uint32_t kSide = 32, kLargest = 128;  // the font's pages

// A sign on a page of the menus' font, in the page's pixels. A round one is around x, y with the ring's radius across and
// the ball's down, a trigger is the box from there; both in the glyph's own box on the page.
struct Sign {
    uint64_t page;
    int left, top, w, h;  // the glyph's
    const char* control;
    const char* name;  // of a trigger, in the game's language
    float x, y, across, down;
};
constexpr uint64_t kPage3 = 0xC8A06EDA631FFC5E, kPage4 = 0x2D7077EBC0923C0A, kPage6 = 0xE08575A3E858B438,
                   kPage7 = 0xB34E2234177FF4F1;  // smallspace
constexpr uint64_t kPlain2 = 0x3B3B1542CD0D30D2, kPlain3 = 0xC206C2586992CEC4,
                   kPlain4 = 0xD4BA31CE9AE42EC4;  // smallspacenooutline
constexpr Sign kSigns[] = {
    {kPage6, 0, 28, 30, 31, "x", "", 15, 15.5f, 13.2f, 11.4f},
    {kPage6, 56, 28, 30, 31, "b", "", 15, 15.5f, 13.2f, 11.4f},
    {kPage6, 86, 28, 31, 31, "a", "", 15.5f, 15.5f, 13.2f, 11.4f},
    {kPage7, 0, 35, 30, 31, "y", "", 15, 15.5f, 13.2f, 11.4f},
    {kPage6, 74, 59, 37, 32, "white", "", 20, 16.5f, 13, 10.8f},
    {kPage6, 0, 95, 39, 32, "black", "", 21, 17, 13, 10.8f},
    {kPage6, 0, 59, 37, 35, "left_trigger", "L", 8, 8, 20, 25},
    {kPage6, 37, 59, 37, 36, "right_trigger", "R", 8, 7, 21, 26},
    {kPage7, 0, 0, 51, 35, "left_trigger", "sx", 8, 7, 36, 26},
    {kPage7, 51, 0, 51, 35, "right_trigger", "dx", 7, 7, 36, 26},
    {kPage3, 56, 80, 38, 35, "left_trigger", "I", 9, 7, 21, 26},
    {kPage4, 37, 0, 39, 35, "right_trigger", "D", 9, 7, 21, 26},
    {kPage4, 76, 0, 39, 35, "left_trigger", "G", 9, 8, 20, 25},
    {kPlain3, 18, 78, 26, 27, "x", "", 13, 13.5f, 13.2f, 11.4f},
    {kPlain3, 44, 78, 26, 27, "b", "", 13, 13.5f, 13.2f, 11.4f},
    {kPlain3, 87, 78, 27, 27, "a", "", 13.5f, 13.5f, 13.2f, 11.4f},
    {kPlain4, 0, 63, 26, 27, "y", "", 13, 13.5f, 13.2f, 11.4f},
    {kPlain4, 66, 0, 33, 28, "white", "", 18, 14.5f, 13, 10.8f},
    {kPlain4, 0, 32, 35, 28, "black", "", 19, 15, 13, 10.8f},
    {kPlain4, 0, 0, 33, 31, "left_trigger", "L", 6, 6, 20, 25},
    {kPlain4, 33, 0, 33, 32, "right_trigger", "R", 6, 5, 21, 26},
    {kPlain4, 35, 32, 36, 31, "left_trigger", "sx", 8, 5, 21, 26},
    {kPlain4, 71, 32, 33, 31, "right_trigger", "dx", 6, 5, 21, 26},
    {kPlain2, 76, 17, 34, 31, "left_trigger", "I", 7, 5, 21, 26},
    {kPlain2, 0, 48, 33, 31, "right_trigger", "D", 6, 5, 21, 26},
    {kPlain2, 33, 48, 34, 31, "left_trigger", "G", 7, 6, 20, 25},
};

// The black behind the signs, on pages of its own with the glyphs at the same places. The game's is too large for the
// round ones there, which cut it off straight at their sides
struct Shade {
    uint64_t page, behind;
};
constexpr Shade kShades[] = {{0x454691FCBE29CD7A, kPage6}, {0x3E6952AF89AA8E69, kPage7}};
constexpr float kShade = 14.8f, kSoft = 1;  // radius with its soft edge, which has to end inside the glyph

bool Wanted() { return pad_signs::g_sharp || pad_signs::PlayStation(); }

// Ours have no smaller copies, which the game's draws would not ask for: as fine as the picture shows them, no finer
uint32_t Finer() {
    constexpr uint32_t kGuestHeight = 480;
    return uint32_t(std::clamp(std::ceil(app::RenderScale(kGuestHeight)), 2.0f, 6.0f));
}

uint32_t Version() { return !Wanted() ? 1 : 2 + uint32_t(pad_signs::PlayStation()) + 2 * Finer(); }

const Alone* FindAlone(uint64_t key) {
    auto found = std::ranges::find(kAlone, key, &Alone::key);
    return found == std::end(kAlone) ? nullptr : found;
}

bool Wants(uint64_t key) {
    if (!Wanted()) return false;
    return FindAlone(key) || std::ranges::count(kSigns, key, &Sign::page) ||
           std::ranges::count(kShades, key, &Shade::page);
}

void Keep(Image& image, key_cap::Picture&& picture) {
    image.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    image.width = uint32_t(picture.w), image.height = uint32_t(picture.h);
    const auto* bytes = reinterpret_cast<const uint8_t*>(picture.pixels.data());
    image.levels.resize(1);
    image.levels[0].pitch = image.width * 4;
    image.levels[0].px.assign(bytes, bytes + picture.pixels.size() * 4);
}

std::string NameOf(const Sign& s) {
    const bool left = std::string_view(s.control).starts_with("left");
    return pad_signs::PlayStation() ? left ? "L2" : "R2" : s.name;
}

// the page as a graphics card shows it larger, so its letters stay what they were
key_cap::Picture Enlarged(const Image& page, uint32_t finer) {
    const int w = int(page.width), h = int(page.height), n = int(finer);
    key_cap::Picture out{w * n, h * n, std::vector<uint32_t>(size_t(w * n) * size_t(h * n))};
    const uint8_t* px = page.levels[0].px.data();
    const size_t pitch = page.levels[0].pitch;
    for (int y = 0; y < h * n; y++) {
        float at_y = std::clamp((float(y) + 0.5f) / float(n) - 0.5f, 0.0f, float(h - 1));
        int y0 = int(at_y), y1 = std::min(y0 + 1, h - 1);
        for (int x = 0; x < w * n; x++) {
            float at_x = std::clamp((float(x) + 0.5f) / float(n) - 0.5f, 0.0f, float(w - 1));
            int x0 = int(at_x), x1 = std::min(x0 + 1, w - 1);
            uint32_t color = 0;
            for (size_t c = 0; c < 4; c++) {
                auto get = [&](int gx, int gy) { return float(px[size_t(gy) * pitch + size_t(gx) * 4 + c]); };
                float above = std::lerp(get(x0, y0), get(x1, y0), at_x - float(x0));
                float below = std::lerp(get(x0, y1), get(x1, y1), at_x - float(x0));
                color |= uint32_t(std::lerp(above, below, at_y - float(y0)) + 0.5f) << (8 * c);
            }
            out.pixels[size_t(y) * size_t(out.w) + size_t(x)] = color;
        }
    }
    return out;
}

void Put(key_cap::Picture& page, const Sign& s, uint32_t finer) {
    const float n = float(finer);
    const int k = int(finer);
    key_cap::Picture glyph{s.w * k, s.h * k, std::vector<uint32_t>(size_t(s.w * k) * size_t(s.h * k))};
    if (*s.name)
        pad_button::Trigger(glyph, {s.x * n, s.y * n, (s.x + s.across) * n, (s.y + s.down) * n}, NameOf(s));
    else
        pad_button::Round(glyph, s.control, {s.x * n, s.y * n}, s.down * n, s.across * n);
    for (int y = 0; y < glyph.h; y++)
        std::copy_n(&glyph.pixels[size_t(y) * size_t(glyph.w)], glyph.w,
                    &page.pixels[size_t(s.top * k + y) * size_t(page.w) + size_t(s.left * k)]);
}

void PutShade(key_cap::Picture& page, const Sign& s, uint32_t finer) {
    const float n = float(finer);
    for (int y = s.top * int(finer); y < (s.top + s.h) * int(finer); y++)
        for (int x = s.left * int(finer); x < (s.left + s.w) * int(finer); x++) {
            float across = float(x) + 0.5f - (float(s.left) + s.x) * n,
                  down = float(y) + 0.5f - (float(s.top) + s.y) * n;
            float black = std::clamp((kShade - std::hypot(across, down) / n) / kSoft, 0.0f, 1.0f);
            page.pixels[size_t(y) * size_t(page.w) + size_t(x)] = uint32_t(std::lround(black * 255)) << 24;
        }
}

bool Make(uint64_t key, Image& image) {
    const uint32_t finer = Finer();
    if (const Alone* alone = FindAlone(key)) {
        const float n = float(finer);
        const std::string control = alone->control;
        if (control.ends_with("trigger")) return Keep(image, pad_button::Draw(control, int(kSide * finer))), true;
        const size_t side = kSide * finer;
        key_cap::Picture out{int(side), int(side), std::vector<uint32_t>(side * side)};
        pad_button::Round(out, control, {15 * n, 15.8f * n}, 11.7f * n, alone->ring ? 15 * n : 0);
        Keep(image, std::move(out));
        return true;
    }
    if (image.format != DXGI_FORMAT_B8G8R8A8_UNORM) return false;
    auto shade = std::ranges::find(kShades, key, &Shade::page);
    const bool shades = shade != std::end(kShades);
    std::vector<Sign> signs;
    std::ranges::copy_if(kSigns, std::back_inserter(signs),
                         [&](const Sign& s) { return shades ? s.page == shade->behind && !*s.name : s.page == key; });
    // the old ones go first, or enlarging would spread them around the new
    for (const Sign& s : signs)
        for (int y = 0; y < s.h; y++)
            std::fill_n(&image.levels[0].px[size_t(s.top + y) * image.levels[0].pitch + size_t(s.left) * 4], s.w * 4,
                        uint8_t(0));
    key_cap::Picture page = Enlarged(image, finer);
    for (const Sign& s : signs) shades ? PutShade(page, s, finer) : Put(page, s, finer);
    Keep(image, std::move(page));
    return true;
}

}  // namespace

namespace button_pictures {

void Init() { gpu::texturedumper::SetMaker({kLargest, Version, Wants, Make}); }

}  // namespace button_pictures
