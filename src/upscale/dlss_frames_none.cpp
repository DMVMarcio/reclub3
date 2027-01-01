#include "upscale/dlss_frames.h"

// Streamline is for Direct3D 12 alone: without it, and on Linux, there is nothing to call
#ifndef MC3_DLSS_FRAMES

namespace dlss_frames {
bool Installed() { return false; }
bool Available(const temporal::Device&) { return false; }
uint32_t Most() { return 0; }
gpu::FramePresenter* Presenter() { return nullptr; }
void Scene(const temporal::Frame&, const Camera&) {}
void Shown(const temporal::Frame&, const temporal::Picture&, Place) {}
void Ask(uint32_t) {}
uint32_t GameFrame() { return 0; }
void Drawing(uint32_t) {}
}  // namespace dlss_frames

#endif
