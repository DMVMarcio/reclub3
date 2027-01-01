#include "launcher/hardware.h"

#include "linux/graphics_card.h"
#include "raytracing/shader_compiler.h"

namespace launcher::hardware {

// the renderer is Vulkan: FSR 3 and DLSS, made for Direct3D 12 here, are not offered
Card Ask() {
    const graphics_card::Card& card = graphics_card::Get();
    return {.name = card.name,
            .memory = float(card.memory ? card.memory : card.shared) / float(1 << 30),
            .rays = card.rays && !card.software && rays::HasCompiler()};
}

}  // namespace launcher::hardware
