#include "raytracing/device.h"

#include <objidl.h>
// after objidl.h, which a lean windows.h leaves out
#include <dxcapi.h>

#include <iterator>

#include "common/library.h"

namespace rays {

namespace {

DxcCreateInstanceProc Compiler() {
    static DxcCreateInstanceProc create = [] {
        HMODULE library = library::Load(L"dxcompiler.dll");
        auto proc = library ? reinterpret_cast<void*>(GetProcAddress(library, "DxcCreateInstance")) : nullptr;
        return reinterpret_cast<DxcCreateInstanceProc>(proc);
    }();
    return create;
}

}  // namespace

bool Available(ID3D12Device* device) {
    if (!device || !Compiler()) return false;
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

ComPtr<IUnknown> Compile(const std::string& hlsl, const char* entry, const wchar_t* profile,
                         D3D12_SHADER_BYTECODE& code, std::string& errors) {
    ComPtr<IDxcCompiler3> compiler;
    if (!Compiler() || FAILED(Compiler()(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)))) {
        errors = "dxcompiler.dll not found";
        return nullptr;
    }
    std::wstring main(entry, entry + std::char_traits<char>::length(entry));
    // HLSL 2018 reads vectors in && and ?: as the compiler of the other passes does
    const wchar_t* args[] = {L"-T", profile, L"-E", main.c_str(), L"-HV", L"2018"};
    DxcBuffer source{hlsl.data(), hlsl.size(), DXC_CP_UTF8};
    ComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    if (SUCCEEDED(compiler->Compile(&source, args, UINT32(std::size(args)), nullptr, IID_PPV_ARGS(&result))) && result)
        result->GetStatus(&status);
    ComPtr<IDxcBlob> object;
    if (SUCCEEDED(status)) result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    if (!object) {
        ComPtr<IDxcBlobUtf8> text;
        if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&text), nullptr);
        errors = text && text->GetStringLength() ? text->GetStringPointer() : "no compiler output";
        return nullptr;
    }
    code = {object->GetBufferPointer(), object->GetBufferSize()};
    return object;
}

ComPtr<ID3D12Resource> MakeBuffer(ID3D12Device* device, uint64_t bytes, D3D12_HEAP_TYPE heap,
                                  D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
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

}  // namespace rays
