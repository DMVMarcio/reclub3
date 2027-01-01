// The shaders of FSR 3's frame generation, which cmake/Upscalers.cmake compiled into the headers below: for depths that
// are 1 close by, movement of the scene's size and colours that end at white. AMD's code asks for them with the places
// of what they read and write, which the shaders themselves tell.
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

#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

// each effect's blob header before its private one, which leans on it
#include "framegeneration/fsr3/internal/ffx_frameinterpolation_shaderblobs.h"
#include "framegeneration/fsr3/internal/ffx_frameinterpolation_private.h"
#include "framegeneration/fsr3/internal/ffx_opticalflow_shaderblobs.h"
#include "framegeneration/fsr3/internal/ffx_opticalflow_private.h"

#include "common/library.h"
#include "core/log.h"
#include "fsr3_shaders/all.h"

namespace {

using Microsoft::WRL::ComPtr;
using Code = std::span<const unsigned char>;

// one kind of what a shader reads or writes, as AMD's code takes it
struct Bindings {
    std::vector<std::string> names;
    std::vector<const char*> pointers;
    std::vector<uint32_t> slots, counts, spaces;

    void Give(uint32_t& count, const char**& all, const uint32_t*& places, const uint32_t*& many, const uint32_t*& in) {
        for (const std::string& n : names) pointers.push_back(n.c_str());
        count = uint32_t(names.size());
        all = pointers.data(), places = slots.data(), many = counts.data(), in = spaces.data();
    }
};

// kept to the end: pipelines are made from it
struct Blob {
    Bindings constants, textures, written_textures, buffers, written_buffers, samplers, scenes;
    FfxShaderBlob told{};

    Bindings* Of(D3D_SHADER_INPUT_TYPE type) {
        switch (type) {
            case D3D_SIT_CBUFFER:
                return &constants;
            case D3D_SIT_TEXTURE:
                return &textures;
            case D3D_SIT_SAMPLER:
                return &samplers;
            case D3D_SIT_UAV_RWTYPED:
                return &written_textures;
            case D3D_SIT_STRUCTURED:
            case D3D_SIT_BYTEADDRESS:
                return &buffers;
            case D3D_SIT_UAV_RWSTRUCTURED:
            case D3D_SIT_UAV_RWBYTEADDRESS:
                return &written_buffers;
            case D3D_SIT_RTACCELERATIONSTRUCTURE:
                return &scenes;
            default:
                return nullptr;
        }
    }
};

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

std::unique_ptr<Blob> Read(Code code) {
    DxcBuffer buffer{code.data(), code.size(), 0};
    ComPtr<ID3D12ShaderReflection> shader;
    if (!Utils() || FAILED(Utils()->CreateReflection(&buffer, IID_PPV_ARGS(&shader)))) return nullptr;
    auto blob = std::make_unique<Blob>();
    D3D12_SHADER_DESC desc;
    shader->GetDesc(&desc);
    for (UINT i = 0; i < desc.BoundResources; i++) {
        D3D12_SHADER_INPUT_BIND_DESC bind;
        shader->GetResourceBindingDesc(i, &bind);
        Bindings* list = blob->Of(bind.Type);
        if (!list) return nullptr;
        list->names.emplace_back(bind.Name);
        list->slots.push_back(bind.BindPoint);
        list->counts.push_back(bind.BindCount);
        list->spaces.push_back(bind.Space);
    }
    FfxShaderBlob& f = blob->told;
    f.data = code.data();
    f.size = uint32_t(code.size());
    f.entryName = "CS";
    blob->constants.Give(f.cbvCount, f.boundConstantBufferNames, f.boundConstantBuffers, f.boundConstantBufferCounts,
                         f.boundConstantBufferSpaces);
    blob->textures.Give(f.srvTextureCount, f.boundSRVTextureNames, f.boundSRVTextures, f.boundSRVTextureCounts,
                        f.boundSRVTextureSpaces);
    blob->written_textures.Give(f.uavTextureCount, f.boundUAVTextureNames, f.boundUAVTextures, f.boundUAVTextureCounts,
                                f.boundUAVTextureSpaces);
    blob->buffers.Give(f.srvBufferCount, f.boundSRVBufferNames, f.boundSRVBuffers, f.boundSRVBufferCounts,
                       f.boundSRVBufferSpaces);
    blob->written_buffers.Give(f.uavBufferCount, f.boundUAVBufferNames, f.boundUAVBuffers, f.boundUAVBufferCounts,
                               f.boundUAVBufferSpaces);
    blob->samplers.Give(f.samplerCount, f.boundSamplerNames, f.boundSamplers, f.boundSamplerCounts,
                        f.boundSamplerSpaces);
    blob->scenes.Give(f.rtAccelStructCount, f.boundRTAccelerationStructureNames, f.boundRTAccelerationStructures,
                      f.boundRTAccelerationStructureCounts, f.boundRTAccelerationStructureSpaces);
    return blob;
}

FfxErrorCode Get(Code code, FfxShaderBlob* out) {
    static std::mutex lock;
    static auto* read = new std::map<const unsigned char*, std::unique_ptr<Blob>>;
    *out = {};
    if (code.empty()) return FFX_ERROR_INVALID_ENUM;
    std::lock_guard hold(lock);
    auto& blob = (*read)[code.data()];
    if (!blob) blob = Read(code);
    if (!blob) return FFX_ERROR_BACKEND_API_ERROR;
    *out = blob->told;
    return FFX_OK;
}

Code Interpolation(FfxFrameInterpolationPass pass) {
    switch (pass) {
        case FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_AND_DILATE:
            return ffx_frameinterpolation_reconstruct_and_dilate_pass;
        case FFX_FRAMEINTERPOLATION_PASS_SETUP:
            return ffx_frameinterpolation_setup_pass;
        case FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_PREV_DEPTH:
            return ffx_frameinterpolation_reconstruct_previous_depth_pass;
        case FFX_FRAMEINTERPOLATION_PASS_GAME_MOTION_VECTOR_FIELD:
            return ffx_frameinterpolation_game_motion_vector_field_pass;
        case FFX_FRAMEINTERPOLATION_PASS_OPTICAL_FLOW_VECTOR_FIELD:
            return ffx_frameinterpolation_optical_flow_vector_field_pass;
        case FFX_FRAMEINTERPOLATION_PASS_DISOCCLUSION_MASK:
            return ffx_frameinterpolation_disocclusion_mask_pass;
        case FFX_FRAMEINTERPOLATION_PASS_INTERPOLATION:
            return ffx_frameinterpolation_pass;
        case FFX_FRAMEINTERPOLATION_PASS_INPAINTING_PYRAMID:
            return ffx_frameinterpolation_compute_inpainting_pyramid_pass;
        case FFX_FRAMEINTERPOLATION_PASS_INPAINTING:
            return ffx_frameinterpolation_inpainting_pass;
        case FFX_FRAMEINTERPOLATION_PASS_GAME_VECTOR_FIELD_INPAINTING_PYRAMID:
            return ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass;
        case FFX_FRAMEINTERPOLATION_PASS_DEBUG_VIEW:
            return ffx_frameinterpolation_debug_view_pass;
        default:
            return {};
    }
}

Code OpticalFlow(FfxOpticalflowPass pass) {
    switch (pass) {
        case FFX_OPTICALFLOW_PASS_PREPARE_LUMA:
            return ffx_opticalflow_prepare_luma_pass;
        case FFX_OPTICALFLOW_PASS_GENERATE_OPTICAL_FLOW_INPUT_PYRAMID:
            return ffx_opticalflow_compute_luminance_pyramid_pass;
        case FFX_OPTICALFLOW_PASS_GENERATE_SCD_HISTOGRAM:
            return ffx_opticalflow_generate_scd_histogram_pass;
        case FFX_OPTICALFLOW_PASS_COMPUTE_SCD_DIVERGENCE:
            return ffx_opticalflow_compute_scd_divergence_pass;
        case FFX_OPTICALFLOW_PASS_COMPUTE_OPTICAL_FLOW_ADVANCED_V5:
            return ffx_opticalflow_compute_optical_flow_advanced_pass_v5;
        case FFX_OPTICALFLOW_PASS_FILTER_OPTICAL_FLOW_V5:
            return ffx_opticalflow_filter_optical_flow_pass_v5;
        case FFX_OPTICALFLOW_PASS_SCALE_OPTICAL_FLOW_ADVANCED_V5:
            return ffx_opticalflow_scale_optical_flow_advanced_pass_v5;
        default:
            return {};
    }
}

}  // namespace

// what the backend calls for the shaders, of whose ways of being built there is one each
FfxErrorCode frameInterpolationGetPermutationBlobByIndex(FfxFrameInterpolationPass pass, uint32_t, FfxShaderBlob* out) {
    return Get(Interpolation(pass), out);
}
FfxErrorCode frameInterpolationIsWave64(uint32_t, bool& is) {
    is = false;
    return FFX_OK;
}
FfxErrorCode opticalflowGetPermutationBlobByIndex(FfxOpticalflowPass pass, uint32_t, FfxShaderBlob* out) {
    return Get(OpticalFlow(pass), out);
}
FfxErrorCode opticalflowIsWave64(uint32_t, bool& is) {
    is = false;
    return FFX_OK;
}
