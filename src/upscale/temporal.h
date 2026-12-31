#pragma once
#include <cstdint>

struct ID3D12Device;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;

// What FSR 3 and DLSS alike take each frame. Direct3D 12 only.
namespace temporal {

struct Size {
    uint32_t w, h;
    bool operator==(const Size&) const = default;
};

struct Frame {
    ID3D12Device* device;
    ID3D12GraphicsCommandList* list;
    ID3D12Resource *colour, *depth, *motion;  // readable by shaders; depth reversed, motion in pixels to the last frame
    ID3D12Resource* passing;  // readable: 0 to 1, how little of the last frames is of use, for what has no movement
    ID3D12Resource* output;   // writable in any order
    Size from, to;
    float jitter[2];               // pixels to the right and down the scene was moved by
    float nearest, farthest, fov;  // metres, and radians from top to bottom
    float milliseconds;            // since the last one
    bool reset;                    // nothing in the last frame is of use
};

}  // namespace temporal
