#include "game/picture_hooks.h"

#include <memory>

#include "game/key_prompts.h"
#include "game/menu_wall.h"
#include "gpu/render_hooks.h"
#include "kernel/memory.h"

namespace {

class Hooks final : public gpu::RenderHooks {
public:
    void MakeTarget(const gpu::Surface& surface, bool, uint32_t, uint32_t gh, float& scale, uint32_t&,
                    DXGI_FORMAT&) override {
        scale = menu_wall::TargetScale(surface.data, gh, scale);
    }
    // The runtime spreads the reading of a target larger than the one drawn to, as glows need when they are made
    // smaller. The wall's texture is 512 high and the picture 480, but it is a texture like others: spread, it blurs
    void Sample(uint32_t data, bool, int, uint64_t&, float&, bool& spread) override {
        if (menu_wall::IsTexture(mem::PhysicalFromVirtual(data))) spread = false;
    }
    bool TitleDraw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride) override {
        return key_prompts::Draw(state, vertices, stride);
    }
    void TitleDrawn(gpu::State& state) override { key_prompts::Drawn(state); }
};

}  // namespace

namespace picture_hooks {

void Init() { gpu::SetRenderHooks(std::make_unique<Hooks>()); }

}  // namespace picture_hooks
