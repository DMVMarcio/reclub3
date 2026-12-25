#include "game/picture_hooks.h"

#include <memory>

#include "game/ambient_occlusion.h"
#include "game/car_shadow.h"
#include "game/key_prompts.h"
#include "game/menu_wall.h"
#include "game/scene.h"
#include "game/wide_picture.h"
#include "gpu/render_hooks.h"
#include "kernel/memory.h"

namespace {

class Hooks final : public gpu::RenderHooks {
public:
    void Reset(gpu::RenderContext&) override { ambient_occlusion::Reset(); }
    void MakeTarget(const gpu::Surface& surface, bool, uint32_t, uint32_t gh, float& scale, uint32_t&,
                    DXGI_FORMAT&) override {
        scale = menu_wall::TargetScale(surface.data, gh, scale);
    }
    // The runtime spreads the reading of a target larger than the one drawn to, as glows need when they are made
    // smaller. The wall's texture is 512 high and the picture 480, but it is a texture like others: spread, it blurs
    void Sample(uint32_t data, bool, int, uint64_t&, float&, bool& spread) override {
        if (menu_wall::IsTexture(mem::PhysicalFromVirtual(data))) spread = false;
    }
    void Command(gpu::RenderContext& context, const gpu::State& state, uint32_t id, const float* values,
                 uint32_t count) override {
        if (id == scene::kAmbientOcclusion) ambient_occlusion::Draw(context, state, values, count);
        if (id == scene::kCarShadows) car_shadow::Draw(context, state, values, count);
    }
    bool TitleDraw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride) override {
        bool kept = key_prompts::Draw(state, vertices, stride);
        wide_picture::Draw(state, vertices, stride);
        return kept;
    }
    void TitleDrawn(gpu::State& state) override {
        key_prompts::Drawn(state);
        wide_picture::Drawn(state);
    }
};

}  // namespace

namespace picture_hooks {

void Init() { gpu::SetRenderHooks(std::make_unique<Hooks>()); }

}  // namespace picture_hooks
