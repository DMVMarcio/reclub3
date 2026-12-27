#include "game/menu_pictures.h"

#include <algorithm>
#include <unordered_set>

#include "game/redrawing.h"
#include "game/texture_pixels.h"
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

}  // namespace

namespace menu_pictures {

bool Wants(uint64_t key) {
    return (fine_pictures::g_on && kPictures.contains(key)) || (fine_pictures::Photos() && kPhotos.contains(key));
}

Lookup Make(uint64_t key, Image& image) {
    key_cap::Picture picture;
    if (!texture_pixels::UnpackBgra(image)) return Lookup::None;
    const uint32_t finer = kPhotos.contains(key) ? std::min(redrawing::Finer(), kFinestPhoto) : redrawing::Finer();
    if (!redrawing::Done(key, image, finer, fine_pictures::Redraw, picture)) return Lookup::Loading;
    redrawing::Keep(image, std::move(picture));
    return Lookup::Ready;
}

}  // namespace menu_pictures
