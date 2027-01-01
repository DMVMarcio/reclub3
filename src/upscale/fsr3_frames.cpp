#include "upscale/fsr3_frames.h"

#include "upscale/fsr3_sides.h"

namespace fsr3_frames {

using Api = temporal::Device::Api;

bool Available(const temporal::Device& device) {
#ifdef MC3_FSR3_VULKAN
    if (device.api == Api::kVulkan) return fsr3_vulkan::frames::Available(device);
#endif
#ifdef MC3_FSR3
    if (device.api == Api::kD3D12) return fsr3_d3d12::frames::Available(device);
#endif
    return false;
}

bool Prepare(const temporal::Frame& scene) {
#ifdef MC3_FSR3_VULKAN
    if (scene.device.api == Api::kVulkan) return fsr3_vulkan::frames::Prepare(scene);
#endif
#ifdef MC3_FSR3
    if (scene.device.api == Api::kD3D12) return fsr3_d3d12::frames::Prepare(scene);
#endif
    return false;
}

bool Make(const temporal::Frame& scene, const Pictures& pictures) {
#ifdef MC3_FSR3_VULKAN
    if (scene.device.api == Api::kVulkan) return fsr3_vulkan::frames::Make(scene, pictures);
#endif
#ifdef MC3_FSR3
    if (scene.device.api == Api::kD3D12) return fsr3_d3d12::frames::Make(scene, pictures);
#endif
    return false;
}

void Reset() {
#ifdef MC3_FSR3_VULKAN
    fsr3_vulkan::frames::Reset();
#endif
#ifdef MC3_FSR3
    fsr3_d3d12::frames::Reset();
#endif
}

}  // namespace fsr3_frames
