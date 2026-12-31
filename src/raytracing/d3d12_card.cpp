// Ray tracing with Direct3D 12 (DXR 1.1)
#include "raytracing/d3d12_card.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>

#include "core/log.h"
#include "raytracing/card.h"
#include "raytracing/shader_compiler.h"

namespace rays {

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t kPassSlots = 256;  // descriptors for passes in each frame
constexpr D3D12_RESOURCE_STATES kRead =
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

static_assert(sizeof(Placed) == sizeof(D3D12_RAYTRACING_INSTANCE_DESC));
static_assert(kUploadAlign >= D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT &&
              kUploadAlign >= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT);

enum Slot : UINT { kConstants, kWorld, kRecords, kGeometry, kExtra, kImages, kPictures, kSlots };

ComPtr<ID3D12Resource> MakeBuffer(ID3D12Device* device, uint64_t bytes, D3D12_HEAP_TYPE heap,
                                  D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
    D3D12_HEAP_PROPERTIES where{heap};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = 1;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> out;
    if (FAILED(
            device->CreateCommittedResource(&where, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&out))))
        return nullptr;
    return out;
}

ComPtr<ID3D12RootSignature> MakeRoot(ID3D12Device* device) {
    D3D12_ROOT_PARAMETER p[kSlots]{};
    for (auto& one : p) one.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[kConstants].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[kConstants].Descriptor = {1, 0};
    for (UINT i = 0; i < 4; i++) {
        p[kWorld + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[kWorld + i].Descriptor = {i, 1};
    }
    D3D12_DESCRIPTOR_RANGE images{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 2, 0};
    D3D12_DESCRIPTOR_RANGE pictures[] = {{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, 0},
                                         {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 4}};
    p[kImages].ParameterType = p[kPictures].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[kImages].DescriptorTable = {1, &images};
    p[kPictures].DescriptorTable = {2, pictures};

    D3D12_STATIC_SAMPLER_DESC s[3]{};
    for (UINT i = 0; i < 3; i++) {
        s[i].Filter = i == 1 ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        s[i].AddressU = s[i].AddressV = s[i].AddressW =
            i == 2 ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s[i].MaxLOD = D3D12_FLOAT32_MAX;
        s[i].ShaderRegister = i;
        s[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC d{kSlots, p, 3, s, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob, errors;
    ComPtr<ID3D12RootSignature> root;
    if (FAILED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)))) {
        LOGW("rays: no root signature: %s", errors ? static_cast<char*>(errors->GetBufferPointer()) : "");
    }
    return root;
}

// a depth buffer's own format says nothing of how to read it
DXGI_FORMAT ReadAs(DXGI_FORMAT made) {
    switch (made) {
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
            return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
            return DXGI_FORMAT_R32_FLOAT;
        default:
            return made;
    }
}

D3D12_RESOURCE_BARRIER Written(ID3D12Resource* resource) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = resource;
    return b;
}

using Geometry = D3D12_RAYTRACING_GEOMETRY_DESC;
using Inputs = D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS;

Geometry Describe(const MeshPlace& m, D3D12_GPU_VIRTUAL_ADDRESS geometry) {
    Geometry g{};
    g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    g.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
    g.Triangles.VertexCount = m.vertex_count;
    g.Triangles.IndexCount = m.index_count;
    g.Triangles.VertexBuffer = {geometry + m.at, sizeof(Vertex)};
    g.Triangles.IndexBuffer = g.Triangles.VertexBuffer.StartAddress + uint64_t(m.vertex_count) * sizeof(Vertex);
    return g;
}

Inputs ShapeInputs(const Geometry& g) {
    Inputs in{};
    in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    in.NumDescs = 1;
    in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    in.pGeometryDescs = &g;
    return in;
}

Inputs WorldInputs(uint32_t count, D3D12_GPU_VIRTUAL_ADDRESS placed) {
    Inputs in{};
    in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    in.NumDescs = count;
    in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    in.InstanceDescs = placed;
    return in;
}

class D3D12Card final : public Card {
public:
    explicit D3D12Card(ComPtr<ID3D12Device5> device) : device_(std::move(device)) {}

    void Finish() override {}  // the renderer waits before it drops anything

    bool Start(const Budget& budget) override {
        const Inputs in = WorldInputs(budget.instances, 0);
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO size{};
        device_->GetRaytracingAccelerationStructurePrebuildInfo(&in, &size);

        ID3D12Device* device = device_.Get();
        constexpr auto kOnCard = D3D12_HEAP_TYPE_DEFAULT;
        constexpr auto kShape = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
        constexpr auto kAnyOrder = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        geometry_ = MakeBuffer(device, budget.geometry, kOnCard, D3D12_RESOURCE_STATE_COMMON);
        shapes_ = MakeBuffer(device, budget.shapes, kOnCard, kShape, kAnyOrder);
        world_ = MakeBuffer(device, size.ResultDataMaxSizeInBytes, kOnCard, kShape, kAnyOrder);
        scratch_ = MakeBuffer(device, std::max(budget.scratch, size.ScratchDataSizeInBytes), kOnCard,
                              D3D12_RESOURCE_STATE_COMMON, kAnyOrder);
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                                        kTextureSlots + kPassSlots * UINT(kInFlight),
                                        D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        root_ = MakeRoot(device);
        bool ok = geometry_ && shapes_ && world_ && scratch_ && root_ &&
                  SUCCEEDED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&heap_)));
        for (Frame& f : frames_) {
            f.buffer = MakeBuffer(device, kUploadBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
            ok = ok && f.buffer && SUCCEEDED(f.buffer->Map(0, nullptr, reinterpret_cast<void**>(&f.bytes)));
        }
        step_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        return ok;
    }

    bool Open(gpu::RenderContext& context) override {
        context_ = &context;
        list_.Reset();
        auto* lent = static_cast<ID3D12GraphicsCommandList*>(context.Native().list);
        return lent && SUCCEEDED(lent->QueryInterface(IID_PPV_ARGS(&list_)));
    }

    void NewFrame(uint64_t frame) override {
        frame_ = frame;
        Now().slots = 0;
    }
    uint8_t* Upload() override { return Now().bytes; }

    Size SizeOf(uint32_t vertices, uint32_t indices) override {
        const Geometry g = Describe({0, vertices, indices}, geometry_->GetGPUVirtualAddress());
        const Inputs in = ShapeInputs(g);
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO size{};
        device_->GetRaytracingAccelerationStructurePrebuildInfo(&in, &size);
        return {size.ResultDataMaxSizeInBytes, size.ScratchDataSizeInBytes};
    }
    uint64_t MakeShape(uint64_t at, uint64_t) override { return shapes_->GetGPUVirtualAddress() + at; }
    void DropShape(uint64_t) override {}

    void BuildShapes(std::span<const Copy> copies, std::span<const ShapeBuild> shapes) override {
        Move(D3D12_RESOURCE_STATE_COPY_DEST);
        for (const Copy& c : copies)
            list_->CopyBufferRegion(geometry_.Get(), c.to, Now().buffer.Get(), c.from, c.bytes);
        Move(kRead);
        // the parts of the scratch buffer do not overlap, so the builds need not wait for each other
        D3D12_RESOURCE_BARRIER before = Written(scratch_.Get());
        list_->ResourceBarrier(1, &before);
        for (const ShapeBuild& s : shapes) {
            const Geometry g = Describe(s.mesh, geometry_->GetGPUVirtualAddress());
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d{};
            d.Inputs = ShapeInputs(g);
            d.DestAccelerationStructureData = s.shape;
            d.ScratchAccelerationStructureData = scratch_->GetGPUVirtualAddress() + s.scratch;
            list_->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
        }
        D3D12_RESOURCE_BARRIER after[] = {Written(shapes_.Get()), Written(scratch_.Get())};
        list_->ResourceBarrier(2, after);
    }

    void BuildWorld(uint64_t placed_at, uint32_t count) override {
        // the same buffer each time: the card has read the last one by then, which the barrier sees to
        D3D12_RESOURCE_BARRIER written[] = {Written(world_.Get()), Written(scratch_.Get())};
        list_->ResourceBarrier(2, written);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d{};
        d.Inputs = WorldInputs(count, Now().buffer->GetGPUVirtualAddress() + placed_at);
        d.DestAccelerationStructureData = world_->GetGPUVirtualAddress();
        d.ScratchAccelerationStructureData = scratch_->GetGPUVirtualAddress();
        list_->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
        list_->ResourceBarrier(2, written);
    }

    void SetTexture(uint32_t slot, void* texture) override {
        device_->CreateShaderResourceView(static_cast<ID3D12Resource*>(texture), nullptr, Descriptor(slot));
    }

    std::shared_ptr<void> MakePipeline(const std::string& hlsl, const std::string& ps) override {
        std::string errors;
        ComPtr<IDxcBlob> vertex = Compile(hlsl, "vs", L"vs_6_5", {}, errors);
        ComPtr<IDxcBlob> pixel = vertex ? Compile(hlsl, ps.c_str(), L"ps_6_5", {}, errors) : nullptr;
        if (!pixel) {
            LOGE("rays: shader %s: %s", ps.c_str(), errors.c_str());
            return nullptr;
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
        d.pRootSignature = root_.Get();
        d.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
        d.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
        d.SampleMask = UINT_MAX;
        d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        d.SampleDesc.Count = 1;
        ID3D12PipelineState* made = nullptr;
        if (HRESULT hr = device_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&made)); FAILED(hr)) {
            LOGE("rays: pipeline %s: %08lX", ps.c_str(), hr);
            return nullptr;
        }
        return {made, [](ID3D12PipelineState* p) { p->Release(); }};
    }

    void Draw(const DrawInput& input) override {
        const uint32_t first = PassSlots(5);
        for (uint32_t i = 0; i < 4; i++) {
            auto* in =
                input.in[i] ? static_cast<ID3D12Resource*>(context_->NativePicture(*input.in[i], false)) : nullptr;
            D3D12_SHADER_RESOURCE_VIEW_DESC view{ReadAs(in ? in->GetDesc().Format : DXGI_FORMAT_R8G8B8A8_UNORM),
                                                 D3D12_SRV_DIMENSION_TEXTURE2D,
                                                 D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
            view.Texture2D.MipLevels = 1;
            device_->CreateShaderResourceView(in, &view, Descriptor(first + i));
        }
        auto* out = static_cast<ID3D12Resource*>(context_->NativePicture(*input.out, true));
        device_->CreateUnorderedAccessView(out, nullptr, nullptr, Descriptor(first + 4));

        const D3D12_GPU_VIRTUAL_ADDRESS sent = Now().buffer->GetGPUVirtualAddress();
        list_->SetDescriptorHeaps(1, heap_.GetAddressOf());
        list_->SetGraphicsRootSignature(root_.Get());
        list_->SetPipelineState(static_cast<ID3D12PipelineState*>(input.pipeline));
        list_->SetGraphicsRootConstantBufferView(kConstants, sent + input.constants.at);
        list_->SetGraphicsRootShaderResourceView(kWorld, world_->GetGPUVirtualAddress());
        list_->SetGraphicsRootShaderResourceView(kRecords, sent + input.records.at);
        list_->SetGraphicsRootShaderResourceView(kGeometry, geometry_->GetGPUVirtualAddress());
        list_->SetGraphicsRootShaderResourceView(kExtra, sent + input.extra.at);
        D3D12_GPU_DESCRIPTOR_HANDLE images = heap_->GetGPUDescriptorHandleForHeapStart(), pictures = images;
        pictures.ptr += uint64_t(first) * step_;
        list_->SetGraphicsRootDescriptorTable(kImages, images);
        list_->SetGraphicsRootDescriptorTable(kPictures, pictures);
        D3D12_VIEWPORT view{0, 0, float(input.out->w), float(input.out->h), 0, 1};
        D3D12_RECT rect{input.rect[0], input.rect[1], input.rect[2], input.rect[3]};
        list_->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        list_->RSSetViewports(1, &view);
        list_->RSSetScissorRects(1, &rect);
        list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list_->DrawInstanced(3, 1, 0, 0);
    }

private:
    struct Frame {
        ComPtr<ID3D12Resource> buffer;
        uint8_t* bytes = nullptr;
        uint32_t slots = 0;
    };

    Frame& Now() { return frames_[frame_ % kInFlight]; }

    D3D12_CPU_DESCRIPTOR_HANDLE Descriptor(uint32_t slot) const {
        D3D12_CPU_DESCRIPTOR_HANDLE at = heap_->GetCPUDescriptorHandleForHeapStart();
        at.ptr += size_t(slot) * step_;
        return at;
    }

    // the first of n in a row, for this frame
    uint32_t PassSlots(uint32_t n) {
        Frame& f = Now();
        if (f.slots + n > kPassSlots) f.slots = 0;
        const uint32_t first = kTextureSlots + uint32_t(frame_ % kInFlight) * kPassSlots + f.slots;
        f.slots += n;
        return first;
    }

    void Move(D3D12_RESOURCE_STATES to) {
        if (geometry_state_ == to) return;
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {geometry_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, geometry_state_, to};
        list_->ResourceBarrier(1, &b);
        geometry_state_ = to;
    }

    ComPtr<ID3D12Device5> device_;
    ComPtr<ID3D12GraphicsCommandList4> list_;
    gpu::RenderContext* context_ = nullptr;
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12Resource> geometry_, shapes_, scratch_, world_;
    D3D12_RESOURCE_STATES geometry_state_ = D3D12_RESOURCE_STATE_COMMON;
    ComPtr<ID3D12DescriptorHeap> heap_;  // the textures from slot 0, then what passes ask for
    uint32_t step_ = 0;                  // between descriptors
    Frame frames_[kInFlight];
    uint64_t frame_ = 0;
};

}  // namespace

bool Available(ID3D12Device* device) {
    if (!device || !HasCompiler()) return false;
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5{};
    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_5};
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) ||
        FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))) ||
        FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))))
        return false;
    return options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_2 &&
           options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1 && model.HighestShaderModel >= D3D_SHADER_MODEL_6_5;
}

std::unique_ptr<Card> MakeD3D12Card(gpu::RenderContext& context) {
    auto* lent = static_cast<ID3D12Device*>(context.Native().device);
    ComPtr<ID3D12Device5> device;
    if (!Available(lent) || FAILED(lent->QueryInterface(IID_PPV_ARGS(&device)))) return nullptr;
    return std::make_unique<D3D12Card>(std::move(device));
}

std::unique_ptr<Card> MakeCard(gpu::RenderContext& context) {
    switch (context.Api()) {
        case app::Renderer::D3D12:
            return MakeD3D12Card(context);
        case app::Renderer::Vulkan:
            return MakeVulkanCard(context);
        default:
            return nullptr;
    }
}

}  // namespace rays
