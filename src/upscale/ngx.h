#pragma once
#ifdef MC3_DLSS

#include <memory>

#include "upscale/temporal.h"
// NVIDIA's headers want Direct3D's
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#endif
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>

// NVIDIA's NGX, which DLSS is part of: the same calls by one renderer's names and by the other's.
namespace ngx {

struct Project {
    const char *id, *version;
    const wchar_t* data;  // a folder
    const NVSDK_NGX_FeatureCommonInfo* info;
};

class Renderer {
public:
    virtual ~Renderer() = default;
    virtual NVSDK_NGX_Result Start(const temporal::Device& device, const Project& project) = 0;
    virtual NVSDK_NGX_Result Parameters(NVSDK_NGX_Parameter** out) = 0;
    virtual void Stop(NVSDK_NGX_Parameter* parameters) = 0;
    virtual NVSDK_NGX_Result Create(void* list, NVSDK_NGX_Parameter* parameters, NVSDK_NGX_DLSS_Create_Params& how,
                                    NVSDK_NGX_Handle** out) = 0;
    virtual NVSDK_NGX_Result Upscale(const temporal::Frame& frame, NVSDK_NGX_Parameter* parameters,
                                     NVSDK_NGX_Handle* feature) = 0;
    virtual void Release(NVSDK_NGX_Handle* feature) = 0;
};
std::unique_ptr<Renderer> Direct3D();  // Windows alone
std::unique_ptr<Renderer> Vulkan();

// with the library and the folder of its own, as both renderers and the questions before them need it
const Project& Ours();

// for the device the renderer lends; null where it does not run
struct Started {
    Renderer* renderer = nullptr;
    NVSDK_NGX_Parameter* parameters = nullptr;
};
Started Start(const temporal::Device& device);
void Stop();  // every feature made with it is gone

}  // namespace ngx

#endif
