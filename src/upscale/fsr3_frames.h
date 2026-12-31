#pragma once
#include "upscale/temporal.h"

// AMD FSR 3.1's frame generation, from the same library as its enlarging. Render thread.
namespace fsr3_frames {

bool Available(ID3D12Device* device);

// each frame, in this order, both into the renderer's list. False when it could not
// `scene` is enlarged or not: its depth and motion are of `from`, the pictures shown of `to`; the rest is unused
bool Prepare(const temporal::Frame& scene);
struct Pictures {
    ID3D12Resource *scene, *shown;  // readable: without the display and with it, alike in size and format
    ID3D12Resource* between;        // writable in any order
};
bool Make(const temporal::Frame& scene, const Pictures& pictures);
void Reset();  // the graphics card is done with all that was asked of it

}  // namespace fsr3_frames
