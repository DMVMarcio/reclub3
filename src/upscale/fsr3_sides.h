#pragma once
#include "upscale/fsr3_frames.h"
#include "upscale/temporal.h"

// FSR 3 as fsr3.cpp and fsr3_frames.cpp find it for each renderer, by the same functions. All but enlarging on
// Direct3D 12, which AMD's signed library does, is built from AMD's source (src/upscale/fsr3).
#define FSR3_SIDE                                                                   \
    namespace upscaler {                                                            \
    bool Available(const temporal::Device& device);                                 \
    bool Upscale(const temporal::Frame& frame);                                     \
    void Reset();                                                                   \
    }                                                                               \
    namespace frames {                                                              \
    bool Available(const temporal::Device& device);                                 \
    bool Prepare(const temporal::Frame& scene);                                     \
    bool Make(const temporal::Frame& scene, const fsr3_frames::Pictures& pictures); \
    void Reset();                                                                   \
    }

namespace fsr3_d3d12 {
FSR3_SIDE
}
namespace fsr3_vulkan {
FSR3_SIDE
}
#undef FSR3_SIDE
