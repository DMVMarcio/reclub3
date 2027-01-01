#include "launcher/hardware.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <filesystem>

#include "common/library.h"
#include "common/utf8.h"
#include "raytracing/d3d12_card.h"
#include "upscale/fsr3_frames.h"

using Microsoft::WRL::ComPtr;

namespace launcher::hardware {

namespace {

constexpr UINT kNvidia = 0x10DE;

bool There(const wchar_t* file) {
    std::error_code ec;
    return std::filesystem::exists(library::Folder() / file, ec);
}

// NVIDIA's RTX 40 series makes one picture between two frames and the 50 series up to five; the cards for workstations
// go by the name of their generation. Only a guess at what to offer: the library itself has the last word
int PicturesMade(const std::wstring& name) {
    const size_t at = name.find(L"RTX ");
    if (at == std::wstring::npos) return 0;
    const int number = _wtoi(name.c_str() + at + 4);
    if (number >= 5000 && number < 10000 && name.find(L"GeForce") != std::wstring::npos) return 5;
    if (number >= 4000 && number < 5000 && name.find(L"GeForce") != std::wstring::npos) return 1;
    if (name.find(L"RTX PRO") != std::wstring::npos) return 5;
    return name.find(L"Ada") != std::wstring::npos ? 1 : 0;
}

}  // namespace

// the card the renderer takes, the dedicated one on a laptop with two
Card Ask() {
    Card card;
    ComPtr<IDXGIFactory1> factory1;
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    bool got_adapter = false;
    if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(
            factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)))) {
        got_adapter = true;
    } else if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory1))) &&
               SUCCEEDED(factory1->EnumAdapters1(0, &adapter))) {
        got_adapter = true;
    }
    if (got_adapter) {
        adapter->GetDesc1(&desc);
        const std::wstring name = desc.Description;
        card.name = utf8::From(std::u16string(name.begin(), name.end()));
        card.memory = float(desc.DedicatedVideoMemory) / float(1 << 30);
        ComPtr<ID3D12Device> device;
        if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
            SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
            card.d3d12 = true;
            card.rays = rays::Available(device.Get());
            card.fsr3_frames = fsr3_frames::Available(device.Get());
        }
    }
#ifdef MC3_FSR3
    card.fsr3 = card.d3d12 && There(L"amd_fidelityfx_dx12.dll");
#endif
#ifdef MC3_DLSS
    // NVIDIA's cards with this kind of ray tracing are the RTX ones, which are those with DLSS
    card.dlss = card.rays && desc.VendorId == kNvidia;
#ifdef MC3_DLSS_FRAMES
    if (card.dlss) card.frames = PicturesMade(desc.Description);
#endif
#endif
    return card;
}

}  // namespace launcher::hardware
