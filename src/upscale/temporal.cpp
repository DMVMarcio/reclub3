#include "upscale/temporal.h"

namespace temporal {

Device DeviceOf(gpu::RenderContext& context) {
    if (void* device = context.Native().device) return {.api = Device::Api::kD3D12, .device = device};
    const auto vulkan = context.NativeVulkan();
    if (!vulkan.device) return {};
    return {
        .api = Device::Api::kVulkan, .device = vulkan.device, .instance = vulkan.instance, .physical = vulkan.physical};
}

void* ListOf(gpu::RenderContext& context) {
    void* list = context.Native().list;
    return list ? list : context.NativeVulkan().list;
}

Picture PictureOf(gpu::RenderContext& context, gpu::Picture& picture, bool write) {
    Picture out{.size = {picture.w, picture.h}, .written = write};
    if (const auto vulkan = context.NativeImage(picture, write); vulkan.image) {
        out.image = vulkan.image;
        out.view = vulkan.view;
        out.format = vulkan.format;
    } else {
        out.image = context.NativePicture(picture, write);
    }
    return out;
}

}  // namespace temporal
