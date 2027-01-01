#include "game/made_pictures.h"

#include "game/button_pictures.h"
#include "game/font_pages.h"
#include "game/menu_pictures.h"
#include "game/mod_objects.h"
#include "game/redrawing.h"
#include "gpu/texturedumper.h"
#include "menu/fine_letters.h"
#include "menu/fine_pictures.h"

using gpu::texturedumper::Image;
using gpu::texturedumper::Lookup;

namespace {

constexpr uint32_t kLargest = 512;  // side of the largest of the menus' pictures, the logo

uint32_t Version() {
    const uint32_t what = button_pictures::Version() + 4 * uint32_t(fine_letters::g_on) +
                          8 * uint32_t(fine_pictures::g_on) + 16 * uint32_t(fine_pictures::Photos());
    return 1 + what + (what ? 32 * redrawing::Finer() : 0) + 1024 * mod_objects::PicturesVersion();
}

bool Wants(uint64_t key, const gpu::TextureDesc& d) {
    if (mod_objects::WantsPicture(key, d)) return true;
    const bool letters = font_pages::Wants(key, d);  // asked first: the buttons are on pages of letters too
    return letters || button_pictures::Wants(key) || menu_pictures::Wants(key);
}

Lookup Make(uint64_t key, Image& image) {
    if (mod_objects::MakesPicture(key)) return mod_objects::MakePicture(key, image);
    if (button_pictures::Wants(key)) return button_pictures::Make(key, image);
    return menu_pictures::Wants(key) ? menu_pictures::Make(key, image) : font_pages::Make(key, image);
}

}  // namespace

namespace made_pictures {

void Init() { gpu::texturedumper::SetMaker({kLargest, Version, Wants, Make}); }

}  // namespace made_pictures
