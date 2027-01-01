#pragma once
#include <string>
#include <vector>

#include "upscale/temporal.h"

// NVIDIA DLSS, from its publisher's library beside the executable. Render thread.
namespace dlss {

#ifdef _WIN32
inline constexpr char kLibrary[] = "nvngx_dlss.dll";
#else
inline constexpr char kLibrary[] = "libnvidia-ngx-dlss.so.310.9.16";
#endif

bool Available(const temporal::Device& device);
bool Upscale(const temporal::Frame& frame);  // false when it could not
void Reset();                                // the graphics card is done with all that was asked of it
void Stop();                                 // the device is about to go

// what it asks of Vulkan, as gpu::RenderHooks::VulkanExtensions
std::vector<std::string> Extensions(void* instance, void* physical);

}  // namespace dlss
