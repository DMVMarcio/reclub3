#include "upscale/fsr3.h"

#include "upscale/fsr3_sides.h"

namespace fsr3 {

using Api = temporal::Device::Api;

bool Available(const temporal::Device& device) {
#ifdef MC3_FSR3_VULKAN
    if (device.api == Api::kVulkan) return fsr3_vulkan::upscaler::Available(device);
#endif
#ifdef MC3_FSR3
    if (device.api == Api::kD3D12) return fsr3_d3d12::upscaler::Available(device);
#endif
    return false;
}

bool Upscale(const temporal::Frame& frame) {
#ifdef MC3_FSR3_VULKAN
    if (frame.device.api == Api::kVulkan) return fsr3_vulkan::upscaler::Upscale(frame);
#endif
#ifdef MC3_FSR3
    if (frame.device.api == Api::kD3D12) return fsr3_d3d12::upscaler::Upscale(frame);
#endif
    return false;
}

void Reset() {
#ifdef MC3_FSR3_VULKAN
    fsr3_vulkan::upscaler::Reset();
#endif
#ifdef MC3_FSR3
    fsr3_d3d12::upscaler::Reset();
#endif
}

}  // namespace fsr3
