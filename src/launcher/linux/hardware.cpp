#include "launcher/hardware.h"

#include <dlfcn.h>

#include "linux/graphics_card.h"
#include "raytracing/shader_compiler.h"

namespace launcher::hardware {

Card Ask() {
    const graphics_card::Card& card = graphics_card::Get();
    Card out{.name = card.name,
             .memory = float(card.memory ? card.memory : card.shared) / float(1 << 30),
             .rays = card.rays && !card.software && rays::HasCompiler()};
#ifdef MC3_FSR3_VULKAN
    out.fsr3_vulkan = true;
#endif
#ifdef MC3_DLSS
    constexpr uint32_t kNvidia = 0x10DE;
    // a part of NVIDIA's own driver; the free one does not run DLSS
    if (out.rays && card.vendor == kNvidia && dlopen("libnvidia-ngx.so.1", RTLD_LAZY | RTLD_LOCAL)) {
        out.dlss = true;
        out.frames = PicturesMade(card.name);
    }
#endif
    return out;
}

}  // namespace launcher::hardware
