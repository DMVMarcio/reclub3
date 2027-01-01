#include "upscale/ngx.h"

#ifdef MC3_DLSS

#include <wrl/client.h>

namespace {

ID3D12GraphicsCommandList* List(void* list) { return static_cast<ID3D12GraphicsCommandList*>(list); }
ID3D12Resource* Resource(const temporal::Picture& p) { return static_cast<ID3D12Resource*>(p.image); }

class Direct3D12 final : public ngx::Renderer {
public:
    NVSDK_NGX_Result Start(const temporal::Device& device, const ngx::Project& p) override {
        device_ = static_cast<ID3D12Device*>(device.device);
        return NVSDK_NGX_D3D12_Init_with_ProjectID(p.id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, p.version, p.data, device_.Get(),
                                                   p.info);
    }
    NVSDK_NGX_Result Parameters(NVSDK_NGX_Parameter** out) override {
        return NVSDK_NGX_D3D12_GetCapabilityParameters(out);
    }
    void Stop(NVSDK_NGX_Parameter* parameters) override {
        if (parameters) NVSDK_NGX_D3D12_DestroyParameters(parameters);
        NVSDK_NGX_D3D12_Shutdown1(device_.Get());
    }
    NVSDK_NGX_Result Create(void* list, NVSDK_NGX_Parameter* parameters, NVSDK_NGX_DLSS_Create_Params& how,
                            NVSDK_NGX_Handle** out) override {
        return NGX_D3D12_CREATE_DLSS_EXT(List(list), 1, 1, out, parameters, &how);
    }
    NVSDK_NGX_Result Upscale(const temporal::Frame& f, NVSDK_NGX_Parameter* parameters,
                             NVSDK_NGX_Handle* feature) override {
        NVSDK_NGX_D3D12_DLSS_Eval_Params p{};
        p.Feature.pInColor = Resource(f.colour);
        p.Feature.pInOutput = Resource(f.output);
        p.pInDepth = Resource(f.depth);
        p.pInMotionVectors = Resource(f.motion);
        p.pInBiasCurrentColorMask = Resource(f.passing);
        p.InJitterOffsetX = f.jitter[0];
        p.InJitterOffsetY = f.jitter[1];
        p.InRenderSubrectDimensions = {f.from.w, f.from.h};
        p.InReset = f.reset;
        p.InMVScaleX = p.InMVScaleY = 1;
        p.InFrameTimeDeltaInMsec = f.milliseconds;
        return NGX_D3D12_EVALUATE_DLSS_EXT(List(f.list), feature, parameters, &p);
    }
    void Release(NVSDK_NGX_Handle* feature) override { NVSDK_NGX_D3D12_ReleaseFeature(feature); }

private:
    Microsoft::WRL::ComPtr<ID3D12Device> device_;  // outlives the renderer, which lets go of its own first
};

}  // namespace

std::unique_ptr<ngx::Renderer> ngx::Direct3D() { return std::make_unique<Direct3D12>(); }

#endif
