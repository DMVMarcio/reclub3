#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "gpu/render_hooks.h"

// What ray tracing asks of a graphics card, in the way of the API that the renderer draws with: Direct3D 12 (DXR 1.1,
// d3d12_card.cpp) or Vulkan (ray queries, vulkan_card.cpp). Rays are followed inside pixel shaders, which read the
// renderer's own textures. Everything on the render thread, but for MakePipeline.
namespace rays {

// how many presents after its last use the graphics card may still read something
inline constexpr uint64_t kInFlight = 4;
// textures that rays can see at once, and the constants, lists and shapes that go to the card in a frame
inline constexpr uint32_t kTextureSlots = 8192;
inline constexpr uint64_t kUploadBytes = 24ull << 20;
inline constexpr uint64_t kUploadAlign = 256;

struct Vertex {
    float place[3];
    uint32_t normal;  // x, y and z in 8 bits each, signed; 0 when it has none
    float uv[2];
    uint32_t colour;  // red in the low byte
};
static_assert(sizeof(Vertex) == 28);

// bytes of the buffers on the card: the vertices and indices, the shapes made of them, what is written while they are
// made, and how many things the world holds
struct Budget {
    uint64_t geometry, shapes, scratch;
    uint32_t instances;
};

// a mesh's place in the buffer of geometry: vertices, then indices of 32 bits
struct MeshPlace {
    uint64_t at;
    uint32_t vertex_count, index_count;
};

// one to be made this frame, at `scratch` of that buffer
struct ShapeBuild {
    MeshPlace mesh;
    uint64_t shape, at, scratch;
};

// from this frame's upload buffer to that of geometry
struct Copy {
    uint64_t from, to, bytes;
};

// a thing of the world, the same 64 bytes for both APIs
struct Placed {
    float rows[12];
    uint32_t id_mask;       // 24 bits, 8 bits
    uint32_t unused_flags;  // 24 bits, 8 bits of kOpaque or kAsks
    uint64_t shape_address;
    static constexpr uint32_t kOpaque = 4u << 24, kAsks = 8u << 24;  // a shader is asked of each hit
};
static_assert(sizeof(Placed) == 64);

// bytes of this frame's upload buffer
struct Sent {
    uint64_t at = 0, bytes = 0;
};

// a full screen pixel shader that writes one picture, with no target bound
struct DrawInput {
    void* pipeline;
    Sent constants, records, extra;
    gpu::Picture* in[4];
    gpu::Picture* out;
    int32_t rect[4];
};

class Card {
public:
    virtual ~Card() = default;  // after Finish and all that came of MakePipeline
    virtual void Finish() = 0;  // waits for the graphics card to be done with all of it

    virtual bool Start(const Budget& budget) = 0;  // false when it cannot make its buffers
    // before what follows, in each call of the hooks: the commands go to the renderer's own list
    virtual bool Open(gpu::RenderContext& context) = 0;
    virtual void NewFrame(uint64_t frame) = 0;  // counts up with each present
    virtual uint8_t* Upload() = 0;              // this frame's, kUploadBytes

    struct Size {
        uint64_t shape, scratch;  // 0 when it cannot be made
    };
    virtual Size SizeOf(uint32_t vertices, uint32_t indices) = 0;
    // room for a shape in its buffer, 0 on failure; what comes back is what Placed holds. It may still be read by the
    // frames before when it is dropped
    virtual uint64_t MakeShape(uint64_t at, uint64_t bytes) = 0;
    virtual void DropShape(uint64_t shape) = 0;
    virtual void BuildShapes(std::span<const Copy> copies, std::span<const ShapeBuild> shapes) = 0;
    virtual void BuildWorld(uint64_t placed_at, uint32_t count) = 0;

    // a texture, as the renderer's NativeTexture gave it, for shaders to find at that slot, which no frame reads
    virtual void SetTexture(uint32_t slot, void* texture) = 0;
    // null with a line in the log when it cannot. Any thread
    virtual std::shared_ptr<void> MakePipeline(const std::string& hlsl, const std::string& ps) = 0;
    virtual void Draw(const DrawInput& input) = 0;
};

// for the renderer that draws now; null when it or its graphics card cannot
std::unique_ptr<Card> MakeCard(gpu::RenderContext& context);
std::unique_ptr<Card> MakeD3D12Card(gpu::RenderContext& context);
std::unique_ptr<Card> MakeVulkanCard(gpu::RenderContext& context);

}  // namespace rays
