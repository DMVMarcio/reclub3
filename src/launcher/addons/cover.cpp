#include "launcher/addons/cover.h"

#include "launcher/canvas.h"
#include "launcher/logo_data.h"
#include "launcher/picture_file.h"

namespace launcher::cover {

namespace {

constexpr uint32_t kWidest = 1024;  // no panel ever shows one larger

std::filesystem::path g_file;
canvas::Picture g_view, g_logo;
bool g_logo_tried = false;
float g_shape = 0;

canvas::Picture Shown(const picture_file::Pixels& from) {
    if (from.bgra.empty()) return {};
    return canvas::Upload(from.bgra.data(), from.width, from.height, false);
}

}  // namespace

Picture Get(const std::filesystem::path& file) {
    if (file != g_file) {
        g_file = file;
        std::error_code ec;
        g_view = {};
        if (std::filesystem::exists(file, ec)) g_view = Shown(picture_file::Load(file, kWidest, g_shape));
    }
    if (!g_view) return {};
    return {g_view.id, g_shape};
}

Picture Logo() {
    if (!g_logo_tried) {
        g_logo_tried = true;
        g_logo = Shown(picture_file::Read(kReclub3LogoPng, sizeof(kReclub3LogoPng)));
    }
    if (!g_logo) return {};
    return {g_logo.id, 1.0f};
}

void Forget() {
    g_view = {};
    g_logo = {};
    g_logo_tried = false;
    g_file.clear();
}

}  // namespace launcher::cover
