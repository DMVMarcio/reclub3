// The shaders of FSR 3, which cmake/Upscalers.cmake compiled into the headers below: for depths that are 1 close by,
// movement of the scene's size and colours that end at white. AMD's code asks for them with the places of what they
// read and write, which the shaders themselves tell.
#include <map>
#include <mutex>

// each effect's blob header before its private one, which leans on it
#include "framegeneration/fsr3/internal/ffx_frameinterpolation_shaderblobs.h"
#include "framegeneration/fsr3/internal/ffx_frameinterpolation_private.h"
#include "framegeneration/fsr3/internal/ffx_opticalflow_shaderblobs.h"
#include "framegeneration/fsr3/internal/ffx_opticalflow_private.h"
#ifdef FFX_UPSCALER
#include "upscalers/fsr3/internal/ffx_fsr3upscaler_shaderblobs.h"
#include "upscalers/fsr3/internal/ffx_fsr3upscaler_private.h"
#endif

#include "fsr3_shaders/all.h"
#include "shader_blob.h"

namespace {

using fsr3_shaders::Bindings;
using fsr3_shaders::Blob;
using fsr3_shaders::Code;

void Give(Bindings& from, uint32_t& count, const char**& all, const uint32_t*& places, const uint32_t*& many,
          const uint32_t*& in) {
    for (const std::string& n : from.names) from.pointers.push_back(n.c_str());
    count = uint32_t(from.names.size());
    all = from.pointers.data(), places = from.slots.data(), many = from.counts.data(), in = from.spaces.data();
}

std::unique_ptr<Blob> Read(Code code) {
    auto blob = std::make_unique<Blob>();
    if (!fsr3_shaders::Reflect(code, *blob)) return nullptr;
    FfxShaderBlob& f = blob->told;
    f.data = code.data();
    f.size = uint32_t(code.size());
    f.entryName = "CS";
    Give(blob->constants, f.cbvCount, f.boundConstantBufferNames, f.boundConstantBuffers, f.boundConstantBufferCounts,
         f.boundConstantBufferSpaces);
    Give(blob->textures, f.srvTextureCount, f.boundSRVTextureNames, f.boundSRVTextures, f.boundSRVTextureCounts,
         f.boundSRVTextureSpaces);
    Give(blob->written_textures, f.uavTextureCount, f.boundUAVTextureNames, f.boundUAVTextures, f.boundUAVTextureCounts,
         f.boundUAVTextureSpaces);
    Give(blob->buffers, f.srvBufferCount, f.boundSRVBufferNames, f.boundSRVBuffers, f.boundSRVBufferCounts,
         f.boundSRVBufferSpaces);
    Give(blob->written_buffers, f.uavBufferCount, f.boundUAVBufferNames, f.boundUAVBuffers, f.boundUAVBufferCounts,
         f.boundUAVBufferSpaces);
    Give(blob->samplers, f.samplerCount, f.boundSamplerNames, f.boundSamplers, f.boundSamplerCounts,
         f.boundSamplerSpaces);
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

#ifdef FFX_UPSCALER
// `half`: with numbers of 16 bits, for the graphics cards that have them
Code Upscaling(FfxFsr3UpscalerPass pass, bool half, bool sharpen) {
#define ONE(name) return half ? Code(name##_16bit) : Code(name)
    switch (pass) {
        case FFX_FSR3UPSCALER_PASS_PREPARE_INPUTS:
            ONE(ffx_fsr3upscaler_prepare_inputs_pass);
        case FFX_FSR3UPSCALER_PASS_LUMA_PYRAMID:
            ONE(ffx_fsr3upscaler_luma_pyramid_pass);
        case FFX_FSR3UPSCALER_PASS_SHADING_CHANGE_PYRAMID:
            ONE(ffx_fsr3upscaler_shading_change_pyramid_pass);
        case FFX_FSR3UPSCALER_PASS_SHADING_CHANGE:
            ONE(ffx_fsr3upscaler_shading_change_pass);
        case FFX_FSR3UPSCALER_PASS_PREPARE_REACTIVITY:
            ONE(ffx_fsr3upscaler_prepare_reactivity_pass);
        case FFX_FSR3UPSCALER_PASS_LUMA_INSTABILITY:
            ONE(ffx_fsr3upscaler_luma_instability_pass);
        case FFX_FSR3UPSCALER_PASS_ACCUMULATE:
        case FFX_FSR3UPSCALER_PASS_ACCUMULATE_SHARPEN:
            if (sharpen) ONE(ffx_fsr3upscaler_accumulate_sharpen_pass);
            ONE(ffx_fsr3upscaler_accumulate_pass);
        case FFX_FSR3UPSCALER_PASS_RCAS:
            ONE(ffx_fsr3upscaler_rcas_pass);
        case FFX_FSR3UPSCALER_PASS_GENERATE_REACTIVE:
            ONE(ffx_fsr3upscaler_autogen_reactive_pass);
        case FFX_FSR3UPSCALER_PASS_DEBUG_VIEW:
            ONE(ffx_fsr3upscaler_debug_view_pass);
        default:
            return {};
    }
#undef ONE
}
#endif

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
#ifdef FFX_UPSCALER
FfxErrorCode fsr3UpscalerGetPermutationBlobByIndex(FfxFsr3UpscalerPass pass, uint32_t options, FfxShaderBlob* out) {
    return Get(Upscaling(pass, options & FSR3UPSCALER_SHADER_PERMUTATION_ALLOW_FP16,
                         options & FSR3UPSCALER_SHADER_PERMUTATION_ENABLE_SHARPENING),
               out);
}
FfxErrorCode fsr3UpscalerIsWave64(uint32_t, bool& is) {
    is = false;
    return FFX_OK;
}
#endif
