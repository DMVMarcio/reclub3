#include "raytracing/card.h"

namespace rays {

std::unique_ptr<Card> MakeCard(gpu::RenderContext& context) {
    switch (context.Api()) {
#ifdef _WIN32
        case app::Renderer::D3D12:
            return MakeD3D12Card(context);
#endif
        case app::Renderer::Vulkan:
            return MakeVulkanCard(context);
        default:
            return nullptr;
    }
}

}  // namespace rays
