#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "raytracing/device.h"

// What rays can hit: the shapes the game draws, each kept on the graphics card, and where they stand in this frame.
// Direct3D 12 only, render thread.
namespace rays {

struct Vertex {
    float place[3];
    uint32_t normal;  // x, y and z in 8 bits each, signed; 0 when it has none
    float uv[2];
    uint32_t colour;  // red in the low byte
};
static_assert(sizeof(Vertex) == 28);

enum Flags : uint32_t {
    kSeeThrough = 1,  // its texture's alpha has holes
    kReflects = 2,    // paint and glass of cars
    kNoTexture = 4,
};

struct Instance {
    uint64_t mesh;
    float world[12];  // rows
    ID3D12Resource* texture;
    uint32_t flags;
    float bright;  // what its texture and colours are multiplied by
    float hole;    // the alpha up to which nothing is there, for kSeeThrough
};

// what shaders are given: see RAY_HLSL
struct Addresses {
    D3D12_GPU_VIRTUAL_ADDRESS world, records, geometry;
};

class World {
public:
    bool Start(ID3D12Device5* device);  // makes its buffers; false when it cannot
    void Stop();                        // the graphics card is done with them
    void NewFrame(uint64_t frame);      // frames count up with each present

    bool Has(uint64_t mesh) const;
    bool Room() const;  // for one more mesh in this frame
    // passing: a shape of this frame alone, not to be kept
    void Add(uint64_t mesh, std::span<const Vertex> vertices, std::span<const uint32_t> triangles, bool passing);
    void Keep(uint64_t mesh);  // it will be wanted again, though not in this frame
    // false when nothing is there to hit. Every mesh must be in; the textures stay alive while it uses them
    bool Build(ID3D12GraphicsCommandList4* list, std::span<const Instance> instances, Addresses& out);

    ID3D12DescriptorHeap* Heap() const;  // the textures from slot 0, then what passes ask for
    uint32_t PassSlots(uint32_t n);      // the first of n in a row, for this frame
    // for this frame only; null when it is full
    void* Upload(uint64_t bytes, D3D12_GPU_VIRTUAL_ADDRESS& address);

    ~World();
    World();

private:
    struct Parts;
    Parts* parts_;
};

}  // namespace rays
