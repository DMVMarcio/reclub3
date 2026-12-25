#include "game/menu_pictures.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_set>

#include "game/redrawing.h"
#include "menu/fine_pictures.h"

using gpu::texturedumper::Image;
using gpu::texturedumper::Lookup;

namespace {

const std::unordered_set<uint64_t> kPictures = {
#include "game/menu_pictures.inc"
};
const std::unordered_set<uint64_t> kPhotos = {
#include "game/menu_photos.inc"
};

// A photograph takes a second at five times its size, and shows no more there than at four
constexpr uint32_t kFinestPhoto = 4;

using Color = std::array<uint8_t, 4>;  // BGRA

// Most are kept in blocks of 4 x 4 pixels: two colours of 5, 6 and 5 bits and which of the two, or of two between them,
// each pixel takes; before that, for all but BC1, how opaque each is
void Colors(const uint8_t* block, bool may_be_clear, std::array<Color, 16>& out) {
    uint16_t ends[2];
    uint32_t which;
    std::memcpy(ends, block, 4);
    std::memcpy(&which, block + 4, 4);
    std::array<std::array<int, 3>, 4> c;
    for (size_t i = 0; i < 2; i++) {
        const int b = ends[i] & 31, g = ends[i] >> 5 & 63, r = ends[i] >> 11;
        c[i] = {b << 3 | b >> 2, g << 2 | g >> 4, r << 3 | r >> 2};
    }
    const bool clear = may_be_clear && ends[0] <= ends[1];
    for (size_t i = 0; i < 3; i++) {
        c[2][i] = clear ? (c[0][i] + c[1][i]) / 2 : (2 * c[0][i] + c[1][i]) / 3;
        c[3][i] = clear ? 0 : (c[0][i] + 2 * c[1][i]) / 3;
    }
    for (size_t p = 0; p < 16; p++) {
        const size_t at = which >> (2 * p) & 3;
        for (size_t i = 0; i < 3; i++) out[p][i] = uint8_t(c[at][i]);
        out[p][3] = clear && at == 3 ? 0 : 255;
    }
}

void SteppedOpacity(const uint8_t* block, std::array<Color, 16>& out) {  // BC2: 4 bits each
    for (size_t p = 0; p < 16; p++) out[p][3] = uint8_t((block[p / 2] >> (p % 2 * 4) & 15) * 17);
}

void SmoothOpacity(const uint8_t* block, std::array<Color, 16>& out) {  // BC3: two ends and 3 bits each
    const int a = block[0], b = block[1];
    uint64_t which = 0;
    std::memcpy(&which, block + 2, 6);
    for (size_t p = 0; p < 16; p++) {
        const int at = int(which >> (3 * p) & 7), steps = a > b ? 7 : 5;
        int v = at == 0 ? a : at == 1 ? b : ((steps - at + 1) * a + (at - 1) * b) / steps;
        if (a <= b && at >= 6) v = at == 6 ? 0 : 255;
        out[p][3] = uint8_t(v);
    }
}

// false for a format none of the pictures has
bool Unpack(Image& image) {
    if (image.format == DXGI_FORMAT_B8G8R8A8_UNORM) return true;
    const bool plain = image.format == DXGI_FORMAT_BC1_UNORM, stepped = image.format == DXGI_FORMAT_BC2_UNORM;
    if (!plain && !stepped && image.format != DXGI_FORMAT_BC3_UNORM) return false;
    const size_t w = image.width, h = image.height, size = plain ? 8 : 16;
    std::vector<uint8_t> pixels(w * h * 4);
    for (size_t y = 0; y < h; y += 4)
        for (size_t x = 0; x < w; x += 4) {
            const uint8_t* block = &image.levels[0].px[y / 4 * image.levels[0].pitch + x / 4 * size];
            std::array<Color, 16> colors;
            Colors(block + size - 8, plain, colors);
            if (stepped) SteppedOpacity(block, colors);
            if (!stepped && !plain) SmoothOpacity(block, colors);
            for (size_t p = 0; p < 16; p++)
                if (y + p / 4 < h && x + p % 4 < w)
                    std::memcpy(&pixels[((y + p / 4) * w + x + p % 4) * 4], colors[p].data(), 4);
        }
    image.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    image.levels.resize(1);
    image.levels[0].pitch = uint32_t(w * 4);
    image.levels[0].px = std::move(pixels);
    return true;
}

}  // namespace

namespace menu_pictures {

bool Wants(uint64_t key) {
    return (fine_pictures::g_on && kPictures.contains(key)) || (fine_pictures::Photos() && kPhotos.contains(key));
}

Lookup Make(uint64_t key, Image& image) {
    key_cap::Picture picture;
    if (!Unpack(image)) return Lookup::None;
    const uint32_t finer = kPhotos.contains(key) ? std::min(redrawing::Finer(), kFinestPhoto) : redrawing::Finer();
    if (!redrawing::Done(key, image, finer, fine_pictures::Redraw, picture)) return Lookup::Loading;
    redrawing::Keep(image, std::move(picture));
    return Lookup::Ready;
}

}  // namespace menu_pictures
