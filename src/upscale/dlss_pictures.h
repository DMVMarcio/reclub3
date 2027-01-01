#pragma once
#include <array>

#include "upscale/dlss_frames.h"
#include "upscale/temporal.h"

// DLSS's frame generation on Vulkan, for the RTX 40 and 50 series: into pictures the renderer shows itself, where
// Streamline (dlss_frames.h) would take the window. Render thread.
namespace dlss_pictures {

#ifdef _WIN32
inline constexpr char kLibrary[] = "nvngx_dlssg.dll";
#else
inline constexpr char kLibrary[] = "libnvidia-ngx-dlssg.so.310.9.16";
#endif
bool Installed();

bool Available(const temporal::Device& device);
uint32_t Most();  // pictures it can make for each frame, once available

struct Pictures {
    temporal::Picture scene, shown;            // without the display and with it, alike in size and format
    temporal::Picture display;                 // how much of each pixel is the display's, in one channel
    std::array<temporal::Picture, 5> between;  // written, at equal steps of the time from the last frame to this one
    uint32_t count;
};
bool Make(const temporal::Frame& scene, const dlss_frames::Camera& camera, const Pictures& pictures);
void Reset();  // the graphics card is done with all that was asked of it

}  // namespace dlss_pictures
