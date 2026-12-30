#include "game/air.h"

#include <algorithm>

#include "game/weather.h"

namespace air {

Air Of(const scene::Camera& c, const std::vector<light_sources::Light>& lights) {
    Air out{.view = view::Of(c), .up = {c.right[1], c.up[1], c.back[1]}, .seconds = weather::Seconds()};
    std::ranges::copy(c.right, out.right);
    std::ranges::copy(c.up, out.over);
    std::ranges::copy(c.back, out.back);
    std::ranges::copy(c.place, out.place);
    size_t count = 0;
    for (const light_sources::Light& light : lights) {
        if (light.casts == light_sources::kLow) continue;
        if (count == kLights) break;
        out.light[count++] = light_sources::SeenBy(c, light);
    }
    out.lights = float(count);
    return out;
}

gpu::Picture* Fit(gpu::RenderContext& context, const gpu::State& state, Air& air, gpu::TargetBase*& picture,
                  int32_t rect[4]) {
    picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (!picture || !depth || picture->w != depth->w || picture->h != depth->h) return nullptr;
    if (!view::Fit(air.view, *picture, rect)) return nullptr;
    air.size[0] = float(picture->w);
    air.size[1] = float(picture->h);
    return context.ReadTarget(*depth);
}

}  // namespace air
