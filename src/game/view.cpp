#include "game/view.h"

#include <algorithm>
#include <cmath>

namespace {

float g_moved[2] = {};

}  // namespace

namespace view {

void Move(const float pixels[2]) { std::copy_n(pixels, 2, g_moved); }

View Of(const scene::Camera& c) {
    return {.wide = c.wide,
            .high = c.high,
            .depth_scale = c.depth_scale,
            .depth_offset = c.depth_offset,
            .middle = {c.middle[0], c.middle[1]},
            .scale = {c.scale[0], c.scale[1]}};
}

bool Fit(View& v, const gpu::TargetBase& target, int32_t rect[4]) {
    float size[2] = {float(target.w), float(target.h)};
    float texels[2] = {size[0] / float(target.gw), size[1] / float(target.gh)};
    for (int i = 0; i < 2; i++) {
        v.middle[i] *= texels[i];
        v.scale[i] *= texels[i];
        float half = std::abs(v.scale[i]);
        rect[i] = int32_t(std::clamp(v.middle[i] - half, 0.0f, size[i]));
        rect[i + 2] = int32_t(std::clamp(v.middle[i] + half, 0.0f, size[i]));
        if (rect[i] >= rect[i + 2]) return false;
        v.first[i] = float(rect[i]) + 0.5f;
        v.last[i] = float(rect[i + 2]) - 0.5f;
        v.middle[i] += g_moved[i];
    }
    return true;
}

gpu::Picture* Ensure(gpu::RenderContext& context, gpu::Picture*& kept, uint32_t w, uint32_t h, DXGI_FORMAT format) {
    if (kept && (kept->w != w || kept->h != h || kept->fmt != format)) {
        context.ReleasePicture(kept);
        kept = nullptr;
    }
    if (!kept) kept = context.MakePicture(w, h, format);
    return kept;
}

}  // namespace view
