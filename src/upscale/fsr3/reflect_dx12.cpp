#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// IUnknown and IStream, which a lean windows.h leaves out
#include <objidl.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include "common/library.h"
#include "core/log.h"
#include "shader_blob.h"

namespace fsr3_shaders {

namespace {

using Microsoft::WRL::ComPtr;

Bindings* Of(Blob& blob, D3D_SHADER_INPUT_TYPE type) {
    switch (type) {
        case D3D_SIT_CBUFFER:
            return &blob.constants;
        case D3D_SIT_TEXTURE:
            return &blob.textures;
        case D3D_SIT_SAMPLER:
            return &blob.samplers;
        case D3D_SIT_UAV_RWTYPED:
            return &blob.written_textures;
        case D3D_SIT_STRUCTURED:
        case D3D_SIT_BYTEADDRESS:
            return &blob.buffers;
        case D3D_SIT_UAV_RWSTRUCTURED:
        case D3D_SIT_UAV_RWBYTEADDRESS:
            return &blob.written_buffers;
        default:
            return nullptr;
    }
}

IDxcUtils* Utils() {
    static ComPtr<IDxcUtils> utils = [] {
        ComPtr<IDxcUtils> made;
        HMODULE compiler = library::Load(L"dxcompiler.dll");
        auto create = compiler ? reinterpret_cast<DxcCreateInstanceProc>(
                                     reinterpret_cast<void*>(GetProcAddress(compiler, "DxcCreateInstance")))
                               : nullptr;
        if (create) create(CLSID_DxcUtils, IID_PPV_ARGS(&made));
        if (!made) LOGE("FSR 3: dxcompiler.dll is not beside the executable");
        return made;
    }();
    return utils.Get();
}

}  // namespace

bool Reflect(Code code, Blob& blob) {
    DxcBuffer buffer{code.data(), code.size(), 0};
    ComPtr<ID3D12ShaderReflection> shader;
    if (!Utils() || FAILED(Utils()->CreateReflection(&buffer, IID_PPV_ARGS(&shader)))) return false;
    D3D12_SHADER_DESC desc;
    shader->GetDesc(&desc);
    for (UINT i = 0; i < desc.BoundResources; i++) {
        D3D12_SHADER_INPUT_BIND_DESC bind;
        shader->GetResourceBindingDesc(i, &bind);
        Bindings* list = Of(blob, bind.Type);
        if (!list) return false;
        list->Add(bind.Name, bind.BindPoint, bind.BindCount, bind.Space);
    }
    return true;
}

}  // namespace fsr3_shaders
