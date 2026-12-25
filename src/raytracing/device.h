#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <wrl/client.h>

#include <string>

// Ray tracing with Direct3D 12 (DXR 1.1): rays followed inside pixel shaders, which read the renderer's textures as
// they are. Whether the graphics card has it, and the compiler for its shaders. Render thread, but for Compile.
namespace rays {

using Microsoft::WRL::ComPtr;

// the renderer's own device and command list, with the calls ray tracing needs
struct Native {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12GraphicsCommandList4> list;
    explicit operator bool() const { return device && list; }
};

bool Available(ID3D12Device* device);
// shader model 6.5; null with the reason in errors. Any thread
ComPtr<IUnknown> Compile(const std::string& hlsl, const char* entry, const wchar_t* profile,
                         D3D12_SHADER_BYTECODE& code, std::string& errors);

// a buffer on the graphics card, or one the processor fills; null on failure
ComPtr<ID3D12Resource> MakeBuffer(ID3D12Device* device, uint64_t bytes, D3D12_HEAP_TYPE heap,
                                  D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);

// how many presents after its last use the graphics card may still read something
inline constexpr uint64_t kInFlight = 4;

}  // namespace rays
