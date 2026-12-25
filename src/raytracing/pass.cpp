#include "raytracing/pass.h"

#include <chrono>
#include <cstring>
#include <future>
#include <map>

#include "core/log.h"

namespace rays {

namespace {

enum Slot : UINT { kConstants, kWorld, kRecords, kGeometry, kExtra, kImages, kPictures, kSlots };

struct Made {
    ComPtr<ID3D12PipelineState> pipeline;
};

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

Made MakePipeline(ComPtr<ID3D12Device5> device, ComPtr<ID3D12RootSignature> root, std::string hlsl, std::string ps) {
    std::string errors;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root.Get();
    ComPtr<IUnknown> vertex = Compile(hlsl, "vs", L"vs_6_5", d.VS, errors);
    ComPtr<IUnknown> pixel = vertex ? Compile(hlsl, ps.c_str(), L"ps_6_5", d.PS, errors) : nullptr;
    Made made;
    if (!pixel) {
        LOGE("rays: shader %s: %s", ps.c_str(), errors.c_str());
        return made;
    }
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.SampleDesc.Count = 1;
    if (HRESULT hr = device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&made.pipeline)); FAILED(hr))
        LOGE("rays: pipeline %s: %08lX", ps.c_str(), hr);
    return made;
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

}  // namespace

struct Passes::Parts {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12RootSignature> root;
    struct Entry {
        std::future<Made> coming;
        Made made;
    };
    std::map<std::pair<const std::string*, std::string>, Entry> entries;

    ID3D12PipelineState* Find(const Pass& pass) {
        auto [it, fresh] = entries.try_emplace({pass.hlsl, pass.ps});
        Entry& e = it->second;
        if (fresh) e.coming = std::async(std::launch::async, MakePipeline, device, root, *pass.hlsl, pass.ps);
        if (e.coming.valid() && e.coming.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            e.made = e.coming.get();
        return e.made.pipeline.Get();
    }
};

Passes::Passes() = default;
Passes::~Passes() = default;

bool Passes::Start(ID3D12Device5* device) {
    parts_ = std::make_unique<Parts>();
    parts_->device = device;
    parts_->root = MakeRoot(device);
    return parts_->root != nullptr;
}

void Passes::Stop() { parts_.reset(); }

bool Passes::Run(ID3D12GraphicsCommandList4* list, World& world, const Addresses& what, const Pass& pass) {
    ID3D12PipelineState* pipeline = parts_ ? parts_->Find(pass) : nullptr;
    if (!pipeline) return false;
    D3D12_GPU_VIRTUAL_ADDRESS constants = 0, extra = what.records;
    void* to = world.Upload(pass.bytes, constants);
    if (!to) return false;
    std::memcpy(to, pass.constants, pass.bytes);
    if (pass.extra_bytes) {
        if (!(to = world.Upload(pass.extra_bytes, extra))) return false;
        std::memcpy(to, pass.extra, pass.extra_bytes);
    }

    ID3D12Device5* device = parts_->device.Get();
    ID3D12DescriptorHeap* heap = world.Heap();
    UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    uint32_t first = world.PassSlots(5);
    D3D12_CPU_DESCRIPTOR_HANDLE at = heap->GetCPUDescriptorHandleForHeapStart();
    at.ptr += size_t(first) * step;
    for (ID3D12Resource* in : pass.in) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{ReadAs(in ? in->GetDesc().Format : DXGI_FORMAT_R8G8B8A8_UNORM),
                                             D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
        view.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(in, &view, at);
        at.ptr += step;
    }
    device->CreateUnorderedAccessView(pass.out, nullptr, nullptr, at);

    list->SetDescriptorHeaps(1, &heap);
    list->SetGraphicsRootSignature(parts_->root.Get());
    list->SetPipelineState(pipeline);
    list->SetGraphicsRootConstantBufferView(kConstants, constants);
    list->SetGraphicsRootShaderResourceView(kWorld, what.world);
    list->SetGraphicsRootShaderResourceView(kRecords, what.records);
    list->SetGraphicsRootShaderResourceView(kGeometry, what.geometry);
    list->SetGraphicsRootShaderResourceView(kExtra, extra);
    D3D12_GPU_DESCRIPTOR_HANDLE images = heap->GetGPUDescriptorHandleForHeapStart(), pictures = images;
    pictures.ptr += uint64_t(first) * step;
    list->SetGraphicsRootDescriptorTable(kImages, images);
    list->SetGraphicsRootDescriptorTable(kPictures, pictures);
    D3D12_RESOURCE_DESC size = pass.out->GetDesc();
    D3D12_VIEWPORT view{0, 0, float(size.Width), float(size.Height), 0, 1};
    D3D12_RECT rect{pass.rect[0], pass.rect[1], pass.rect[2], pass.rect[3]};
    list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    list->RSSetViewports(1, &view);
    list->RSSetScissorRects(1, &rect);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
    return true;
}

}  // namespace rays
