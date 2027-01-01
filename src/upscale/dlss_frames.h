#pragma once
#include <cstdint>

#include "gpu/render_hooks.h"
#include "upscale/temporal.h"

// DLSS's frame generation, for the RTX 40 and 50 series, by way of NVIDIA's Streamline: it shows the frames itself, one
// or more of its own before each. Its libraries lie beside the executable once the player had the launcher get them.
namespace dlss_frames {

inline constexpr const wchar_t* kLibraries[] = {L"sl.interposer.dll", L"sl.common.dll", L"sl.dlss_g.dll",
                                                L"sl.reflex.dll",     L"sl.pcl.dll",    L"nvngx_dlssg.dll"};
bool Installed();

// render thread
bool Available(const temporal::Device& device);  // of the renderer; as far as is known before it was wanted
uint32_t Most();                                 // pictures it can make for each frame, 0 while unknown
gpu::FramePresenter* Presenter();                // starts the libraries, a moment's wait; null where they do not run
struct Camera {                                  // of the scene; rows are for vectors from the left
    float to_clip[4][4], from_clip[4][4], to_last_clip[4][4], from_last_clip[4][4];
    float right[3], up[3], forward[3];
    float aspect;
};
// the scene's depth and movement, `colour` the picture without the display, of the size of the picture on the screen
void Scene(const temporal::Frame& scene, const Camera& camera);
struct Place {
    uint32_t x, y;  // of the picture in the window
};
// `display`: how much of each pixel is the display's, in one channel
void Shown(const temporal::Frame& scene, const temporal::Picture& display, Place place);
// how many pictures to make for the frame to be shown, 0 for none
void Ask(uint32_t pictures);

// the game's thread, as a frame of it starts; the number is to come back with what it draws, by Drawing
uint32_t GameFrame();
void Drawing(uint32_t number);  // render thread

}  // namespace dlss_frames
