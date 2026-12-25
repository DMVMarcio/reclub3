#include "game/made_pictures.h"

#include "game/button_pictures.h"
#include "game/font_pages.h"
#include "gpu/texturedumper.h"
#include "menu/fine_letters.h"

using gpu::texturedumper::Image;
using gpu::texturedumper::Lookup;

namespace {

constexpr uint32_t kLargest = 128;  // side of the fonts' pages

uint32_t Version() {
    const uint32_t what = button_pictures::Version() + 4 * uint32_t(fine_letters::g_on);
    return 1 + what + (what ? 8 * font_pages::Finer() : 0);
}

bool Wants(uint64_t key, const gpu::TextureDesc& d) { return button_pictures::Wants(key) || font_pages::Wants(d); }

Lookup Make(uint64_t key, Image& image) {
    return button_pictures::Wants(key) ? button_pictures::Make(key, image) : font_pages::Make(key, image);
}

}  // namespace

namespace made_pictures {

void Init() { gpu::texturedumper::SetMaker({kLargest, Version, Wants, Make}); }

}  // namespace made_pictures
