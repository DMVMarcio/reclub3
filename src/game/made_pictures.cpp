#include "game/made_pictures.h"

#include "game/button_pictures.h"
#include "game/font_pages.h"
#include "game/redrawing.h"
#include "gpu/texturedumper.h"
#include "menu/fine_letters.h"

using gpu::texturedumper::Image;
using gpu::texturedumper::Lookup;

namespace {

constexpr uint32_t kLargest = 128;  // side of the fonts' pages

uint32_t Version() {
    const uint32_t what =
        button_pictures::Version() + 4 * uint32_t(fine_letters::g_on);
    return 1 + what + (what ? 8 * redrawing::Finer() : 0);
}

bool Wants(uint64_t key, const gpu::TextureDesc& d) {
    const bool letters = font_pages::Wants(key, d);  // asked first: the buttons are on pages of letters too
    return letters || button_pictures::Wants(key);
}

Lookup Make(uint64_t key, Image& image) {
    if (button_pictures::Wants(key)) return button_pictures::Make(key, image);
    return font_pages::Make(key, image);
}

}  // namespace

namespace made_pictures {

void Init() { gpu::texturedumper::SetMaker({kLargest, Version, Wants, Make}); }

}  // namespace made_pictures
