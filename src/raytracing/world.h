#pragma once
#include <cstdint>
#include <memory>
#include <span>

#include "raytracing/card.h"

// What rays can hit: the shapes the game draws, each kept on the graphics card, and where they stand in this frame.
// Render thread.
namespace rays {

enum Flags : uint32_t {
    kSeeThrough = 1,  // its texture's alpha has holes
    kReflects = 2,    // paint and glass of cars
    kNoTexture = 4,
};

// the renderer's own, as NativeTexture gives it, alive while this is held
using Texture = std::shared_ptr<void>;

struct Instance {
    uint64_t mesh;
    float world[12];         // rows
    const Texture* texture;  // null for none
    uint32_t flags;
    float bright;  // what its texture and colours are multiplied by
    float hole;    // the alpha up to which nothing is there, for kSeeThrough
};

class World {
public:
    bool Start(Card& card);         // makes its buffers; false when it cannot
    void Stop();                    // before the card goes
    void NewFrame(uint64_t frame);  // frames count up with each present

    bool Has(uint64_t mesh) const;
    bool Room() const;  // for one more mesh in this frame
    // passing: a shape of this frame alone, not to be kept
    void Add(uint64_t mesh, std::span<const Vertex> vertices, std::span<const uint32_t> triangles, bool passing);
    void Keep(uint64_t mesh);  // it will be wanted again, though not in this frame
    // false when nothing is there to hit, else what shaders look the things up in. Every mesh must be in; the card is open
    bool Build(std::span<const Instance> instances, Sent& records);

    // for this frame only; null when it is full
    void* Upload(uint64_t bytes, Sent& sent);

    ~World();
    World();

private:
    struct Parts;
    std::unique_ptr<Parts> parts_;
};

}  // namespace rays
