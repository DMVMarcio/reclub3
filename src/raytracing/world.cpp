#include "raytracing/world.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <unordered_map>

#include "core/log.h"
#include "raytracing/pool.h"

namespace rays {

namespace {

constexpr uint64_t kMiB = 1ull << 20;
constexpr uint64_t kGeometryBytes = 48 * kMiB, kShapeBytes = 96 * kMiB, kScratchBytes = 16 * kMiB;
constexpr uint64_t kUploadBytes = 24 * kMiB, kMeshUploadBytes = 8 * kMiB;  // a frame, and the meshes' share
constexpr uint32_t kMostInstances = 16384;
constexpr uint32_t kTextureSlots = 8192, kPassSlots = 256;  // the latter for each frame
constexpr uint64_t kForgotten = 900;                        // frames unused
constexpr uint64_t kShapeAlign = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
constexpr uint64_t kGeometryAlign = 16;

uint64_t Align(uint64_t n, uint64_t to) { return (n + to - 1) & ~(to - 1); }

// as RAY_HLSL reads it
struct Record {
    uint32_t vertices, triangles, texture, flags;
    float bright, hole;
    uint32_t unused[2];
};

struct Mesh {
    uint64_t geometry, geometry_bytes, shape, shape_bytes;
    uint32_t vertex_count, index_count;
    uint64_t used;
    bool passing;  // of one frame only
};

struct Texture {
    ComPtr<ID3D12Resource> resource;
    uint32_t slot;
    uint64_t used;
};

struct Frame {
    ComPtr<ID3D12Resource> buffer;
    uint8_t* bytes = nullptr;
    uint64_t used = 0;
    uint32_t slots = 0;
};

D3D12_RESOURCE_BARRIER Written(ID3D12Resource* resource) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = resource;
    return b;
}

}  // namespace

struct World::Parts {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12Resource> geometry, shapes, scratch, world;
    D3D12_RESOURCE_STATES geometry_state = D3D12_RESOURCE_STATE_COMMON;
    ComPtr<ID3D12DescriptorHeap> heap;
    uint32_t step = 0;  // between descriptors
    Frame frames[kInFlight];
    uint64_t frame = 0;
    uint64_t mesh_bytes = 0, scratch_used = 0;  // of this frame's budgets
    Pool geometry_pool, shape_pool;
    std::unordered_map<uint64_t, Mesh> meshes;
    std::unordered_map<ID3D12Resource*, Texture> textures;
    std::vector<uint32_t> free_slots;
    struct Copy {
        uint64_t from, to, bytes;
    };
    std::vector<Copy> copies;
    struct Shape {
        uint64_t mesh, scratch;
    };
    std::vector<Shape> shapes_to_build;

    Frame& Now() { return frames[frame % kInFlight]; }

    D3D12_RAYTRACING_GEOMETRY_DESC Describe(const Mesh& m) const {
        D3D12_RAYTRACING_GEOMETRY_DESC g{};
        g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        g.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
        g.Triangles.VertexCount = m.vertex_count;
        g.Triangles.IndexCount = m.index_count;
        g.Triangles.VertexBuffer = {geometry->GetGPUVirtualAddress() + m.geometry, sizeof(Vertex)};
        g.Triangles.IndexBuffer = g.Triangles.VertexBuffer.StartAddress + uint64_t(m.vertex_count) * sizeof(Vertex);
        return g;
    }

    static D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS ShapeInputs(const D3D12_RAYTRACING_GEOMETRY_DESC& g) {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
        in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        in.NumDescs = 1;
        in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        in.pGeometryDescs = &g;
        return in;
    }

    void Forget(uint64_t older_than) {
        for (auto it = meshes.begin(); it != meshes.end();) {
            const Mesh& m = it->second;
            if (m.used >= (m.passing ? frame - std::min<uint64_t>(frame, 1) : older_than)) {
                ++it;
                continue;
            }
            geometry_pool.Give(m.geometry, m.geometry_bytes, m.used);
            shape_pool.Give(m.shape, m.shape_bytes, m.used);
            it = meshes.erase(it);
        }
        std::erase_if(textures, [&](const auto& t) {
            // its slot may still be read as well
            if (t.second.used >= std::min(older_than, frame - std::min(frame, kInFlight))) return false;
            free_slots.push_back(t.second.slot);
            return true;
        });
    }

    uint32_t Slot(ID3D12Resource* resource) {
        auto it = textures.find(resource);
        if (it == textures.end()) {
            if (free_slots.empty()) return UINT32_MAX;
            uint32_t slot = free_slots.back();
            free_slots.pop_back();
            D3D12_CPU_DESCRIPTOR_HANDLE at = heap->GetCPUDescriptorHandleForHeapStart();
            at.ptr += size_t(slot) * step;
            device->CreateShaderResourceView(resource, nullptr, at);
            it = textures.emplace(resource, Texture{resource, slot, frame}).first;
        }
        it->second.used = frame;
        return it->second.slot;
    }

    // the meshes added since the last time: their vertices to the card, then what rays walk through
    void BuildShapes(ID3D12GraphicsCommandList4* list) {
        if (copies.empty()) return;
        Move(list, D3D12_RESOURCE_STATE_COPY_DEST);
        for (const Copy& c : copies) list->CopyBufferRegion(geometry.Get(), c.to, Now().buffer.Get(), c.from, c.bytes);
        copies.clear();
        Move(list, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        // the parts of the scratch buffer do not overlap, so the builds need not wait for each other
        D3D12_RESOURCE_BARRIER before = Written(scratch.Get());
        list->ResourceBarrier(1, &before);
        for (const Shape& s : shapes_to_build) {
            const Mesh& m = meshes.at(s.mesh);
            D3D12_RAYTRACING_GEOMETRY_DESC g = Describe(m);
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d{};
            d.Inputs = ShapeInputs(g);
            d.DestAccelerationStructureData = shapes->GetGPUVirtualAddress() + m.shape;
            d.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress() + s.scratch;
            list->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
        }
        shapes_to_build.clear();
        D3D12_RESOURCE_BARRIER after[] = {Written(shapes.Get()), Written(scratch.Get())};
        list->ResourceBarrier(2, after);
        scratch_used = 0;
    }

    void Move(ID3D12GraphicsCommandList4* list, D3D12_RESOURCE_STATES to) {
        if (geometry_state == to) return;
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {geometry.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, geometry_state, to};
        list->ResourceBarrier(1, &b);
        geometry_state = to;
    }
};

World::World() : parts_(new Parts) {}
World::~World() { delete parts_; }

bool World::Start(ID3D12Device5* device) {
    Stop();
    Parts& p = *parts_;
    p.device = device;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
    in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    in.NumDescs = kMostInstances;
    in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO size{};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&in, &size);

    constexpr auto kOnCard = D3D12_HEAP_TYPE_DEFAULT;
    constexpr auto kShape = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    constexpr auto kAnyOrder = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    p.geometry = MakeBuffer(device, kGeometryBytes, kOnCard, D3D12_RESOURCE_STATE_COMMON);
    p.shapes = MakeBuffer(device, kShapeBytes, kOnCard, kShape, kAnyOrder);
    p.world = MakeBuffer(device, size.ResultDataMaxSizeInBytes, kOnCard, kShape, kAnyOrder);
    p.scratch = MakeBuffer(device, std::max(kScratchBytes, size.ScratchDataSizeInBytes), kOnCard,
                           D3D12_RESOURCE_STATE_COMMON, kAnyOrder);
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTextureSlots + kPassSlots * kInFlight,
                                    D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    bool ok = p.geometry && p.shapes && p.world && p.scratch &&
              SUCCEEDED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&p.heap)));
    for (Frame& f : p.frames) {
        f.buffer = MakeBuffer(device, kUploadBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        ok = ok && f.buffer && SUCCEEDED(f.buffer->Map(0, nullptr, reinterpret_cast<void**>(&f.bytes)));
    }
    if (!ok) {
        LOGW("rays: no memory on the graphics card for it");
        Stop();
        return false;
    }
    p.step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    p.geometry_pool.Clear(kGeometryBytes);
    p.shape_pool.Clear(kShapeBytes);
    for (uint32_t i = kTextureSlots; i-- > 0;) p.free_slots.push_back(i);
    return true;
}

void World::Stop() {
    delete parts_;
    parts_ = new Parts;
}

void World::NewFrame(uint64_t frame) {
    Parts& p = *parts_;
    if (p.frame == frame) return;
    p.frame = frame;
    p.Now().used = 0;
    p.Now().slots = 0;
    p.mesh_bytes = 0;
    // what was added and never built was never used either
    for (const Parts::Shape& s : p.shapes_to_build) {
        const Mesh& m = p.meshes.at(s.mesh);
        p.geometry_pool.Give(m.geometry, m.geometry_bytes, 0);
        p.shape_pool.Give(m.shape, m.shape_bytes, 0);
        p.meshes.erase(s.mesh);
    }
    p.shapes_to_build.clear();
    p.copies.clear();
    p.scratch_used = 0;
    p.Forget(frame - std::min(frame, kForgotten));
    p.geometry_pool.Collect(frame - std::min(frame, kInFlight));
    p.shape_pool.Collect(frame - std::min(frame, kInFlight));
}

bool World::Has(uint64_t mesh) const { return parts_->meshes.contains(mesh); }

void World::Keep(uint64_t mesh) {
    auto it = parts_->meshes.find(mesh);
    if (it != parts_->meshes.end()) it->second.used = parts_->frame;
}

bool World::Room() const {
    const Parts& p = *parts_;
    return p.mesh_bytes < kMeshUploadBytes && p.scratch_used < kScratchBytes * 3 / 4;
}

void World::Add(uint64_t key, std::span<const Vertex> vertices, std::span<const uint32_t> triangles, bool passing) {
    Parts& p = *parts_;
    Mesh m{};
    m.vertex_count = uint32_t(vertices.size());
    m.index_count = uint32_t(triangles.size());
    m.used = p.frame;
    m.passing = passing;
    m.geometry_bytes = Align(vertices.size_bytes() + triangles.size_bytes(), kGeometryAlign);
    D3D12_RAYTRACING_GEOMETRY_DESC g = p.Describe(m);
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in = Parts::ShapeInputs(g);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO size{};
    p.device->GetRaytracingAccelerationStructurePrebuildInfo(&in, &size);
    m.shape_bytes = Align(size.ResultDataMaxSizeInBytes, kShapeAlign);
    uint64_t scratch = Align(size.ScratchDataSizeInBytes, kShapeAlign);
    if (!size.ResultDataMaxSizeInBytes || p.scratch_used + scratch > kScratchBytes) return;

    D3D12_GPU_VIRTUAL_ADDRESS unused;
    auto geometry = p.geometry_pool.Take(m.geometry_bytes);
    auto shape = p.shape_pool.Take(m.shape_bytes);
    auto* to = geometry && shape ? static_cast<uint8_t*>(Upload(m.geometry_bytes, unused)) : nullptr;
    if (!to) {
        // full: what has not been seen for a while makes room, for a later frame
        if (geometry) p.geometry_pool.Give(*geometry, m.geometry_bytes, 0);
        if (shape) p.shape_pool.Give(*shape, m.shape_bytes, 0);
        p.Forget(p.frame - std::min(p.frame, uint64_t(60)));
        p.mesh_bytes = kMeshUploadBytes;
        return;
    }
    m.geometry = *geometry;
    m.shape = *shape;
    std::memcpy(to, vertices.data(), vertices.size_bytes());
    std::memcpy(to + vertices.size_bytes(), triangles.data(), triangles.size_bytes());
    p.copies.push_back({uint64_t(to - p.Now().bytes), m.geometry, m.geometry_bytes});
    p.shapes_to_build.push_back({key, p.scratch_used});
    p.scratch_used += scratch;
    p.mesh_bytes += m.geometry_bytes;
    p.meshes.emplace(key, m);
}

bool World::Build(ID3D12GraphicsCommandList4* list, std::span<const Instance> instances, Addresses& out) {
    Parts& p = *parts_;
    size_t most = std::min<size_t>(instances.size(), kMostInstances);
    D3D12_GPU_VIRTUAL_ADDRESS places_at = 0;
    auto* places =
        static_cast<D3D12_RAYTRACING_INSTANCE_DESC*>(Upload(most * sizeof(D3D12_RAYTRACING_INSTANCE_DESC), places_at));
    auto* records = static_cast<Record*>(Upload(most * sizeof(Record), out.records));
    if (!most || !places || !records) return false;
    p.BuildShapes(list);

    uint32_t n = 0;
    for (const Instance& i : instances.first(most)) {
        auto it = p.meshes.find(i.mesh);
        if (it == p.meshes.end()) continue;
        Mesh& m = it->second;
        m.used = p.frame;
        uint32_t slot = i.texture ? p.Slot(i.texture) : UINT32_MAX;
        uint32_t flags = i.flags | (slot == UINT32_MAX ? uint32_t(kNoTexture) : 0);
        if (flags & kNoTexture) slot = 0, flags &= ~uint32_t(kSeeThrough);
        records[n] = {uint32_t(m.geometry),
                      uint32_t(m.geometry + uint64_t(m.vertex_count) * sizeof(Vertex)),
                      slot,
                      flags,
                      i.bright,
                      i.hole,
                      {}};
        D3D12_RAYTRACING_INSTANCE_DESC d{};
        std::memcpy(d.Transform, i.world, sizeof(d.Transform));
        d.InstanceID = n;
        d.InstanceMask = 0xFF;
        d.Flags = flags & kSeeThrough ? D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE
                                      : D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE;
        d.AccelerationStructure = p.shapes->GetGPUVirtualAddress() + m.shape;
        std::memcpy(&places[n], &d, sizeof(d));
        n++;
    }
    if (!n) return false;

    // the same buffer each time: the card has read the last one by then, which the barrier sees to
    D3D12_RESOURCE_BARRIER before[] = {Written(p.world.Get()), Written(p.scratch.Get())};
    list->ResourceBarrier(2, before);
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d{};
    d.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    d.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    d.Inputs.NumDescs = n;
    d.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    d.Inputs.InstanceDescs = places_at;
    d.DestAccelerationStructureData = p.world->GetGPUVirtualAddress();
    d.ScratchAccelerationStructureData = p.scratch->GetGPUVirtualAddress();
    list->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
    list->ResourceBarrier(2, before);
    out.world = p.world->GetGPUVirtualAddress();
    out.geometry = p.geometry->GetGPUVirtualAddress();
    return true;
}

ID3D12DescriptorHeap* World::Heap() const { return parts_->heap.Get(); }

uint32_t World::PassSlots(uint32_t n) {
    Frame& f = parts_->Now();
    if (f.slots + n > kPassSlots) f.slots = 0;
    uint32_t first = kTextureSlots + uint32_t(parts_->frame % kInFlight) * kPassSlots + f.slots;
    f.slots += n;
    return first;
}

void* World::Upload(uint64_t bytes, D3D12_GPU_VIRTUAL_ADDRESS& address) {
    Frame& f = parts_->Now();
    uint64_t at = Align(f.used, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
    if (!f.bytes || at + bytes > kUploadBytes) return nullptr;
    f.used = at + bytes;
    address = f.buffer->GetGPUVirtualAddress() + at;
    return f.bytes + at;
}

}  // namespace rays
