#include "launcher/canvas.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <backends/imgui_impl_dx11.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <utility>

#include "core/log.h"

using Microsoft::WRL::ComPtr;

namespace launcher::canvas {

namespace {

struct State {
    HWND hwnd = nullptr;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID3D11RenderTargetView> target;
    bool resized = false, letters = false;
};
State g;

bool MakeDevice() {
    HRESULT last_hr = S_OK;
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        constexpr D3D_FEATURE_LEVEL kLevel = D3D_FEATURE_LEVEL_11_0;
        last_hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &kLevel, 1,
                                    D3D11_SDK_VERSION, &g.device, nullptr, &g.context);
        if (SUCCEEDED(last_hr)) break;
        LOGW("launcher: D3D11CreateDevice(type=%d) failed (hr=0x%08lX)", int(type),
             static_cast<unsigned long>(last_hr));
    }
    if (!g.device) {
        LOGE("launcher: no Direct3D 11 device available (last hr=0x%08lX)", static_cast<unsigned long>(last_hr));
        return false;
    }
    ComPtr<IDXGIFactory2> factory;
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) {
        LOGE("launcher: CreateDXGIFactory2 failed (hr=0x%08lX)", static_cast<unsigned long>(hr));
        return false;
    }
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = factory->CreateSwapChainForHwnd(g.device.Get(), g.hwnd, &desc, nullptr, nullptr, &g.chain);
    if (FAILED(hr)) {
        LOGE("launcher: CreateSwapChainForHwnd failed (hr=0x%08lX)", static_cast<unsigned long>(hr));
        return false;
    }
    factory->MakeWindowAssociation(g.hwnd, DXGI_MWA_NO_ALT_ENTER);
    return true;
}

bool MakeTarget() {
    if (std::exchange(g.resized, false)) {
        g.target = nullptr;
        g.context->ClearState();
        if (FAILED(g.chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0))) return false;
    }
    if (g.target) return true;
    ComPtr<ID3D11Texture2D> back;
    return SUCCEEDED(g.chain->GetBuffer(0, IID_PPV_ARGS(&back))) &&
           SUCCEEDED(g.device->CreateRenderTargetView(back.Get(), nullptr, &g.target));
}

template <class T>
std::shared_ptr<void> Hold(const ComPtr<T>& what) {
    if (!what) return nullptr;
    return std::shared_ptr<void>(ComPtr<T>(what).Detach(), [](void* p) { static_cast<T*>(p)->Release(); });
}

ComPtr<ID3DBlob> CompileOne(const std::string& hlsl, const char* entry, const char* profile) {
    ComPtr<ID3DBlob> code, errors;
    D3DCompile(hlsl.data(), hlsl.size(), "launcher", nullptr, nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3,
               0, &code, &errors);
    if (!code) LOGR("launcher: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no shader");
    return code;
}

struct Drawn final : Pass {
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> constants;
};

}  // namespace

bool Open(void* window) {
    g = State{.hwnd = static_cast<HWND>(window)};
    if (!MakeDevice()) return false;
    g.letters = ImGui_ImplDX11_Init(g.device.Get(), g.context.Get());
    return g.letters;
}

void Close() {
    if (g.letters) ImGui_ImplDX11_Shutdown();
    g = State{};
}

void Resized() { g.resized = true; }

bool Begin() {
    if (!MakeTarget()) return false;
    const float black[4] = {0, 0, 0, 1};
    g.context->ClearRenderTargetView(g.target.Get(), black);
    g.context->OMSetRenderTargets(1, g.target.GetAddressOf(), nullptr);
    return true;
}

void ForgetLetters() { ImGui_ImplDX11_InvalidateDeviceObjects(); }
void NewFrame() { ImGui_ImplDX11_NewFrame(); }

bool End() {
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g.context->OMSetRenderTargets(0, nullptr, nullptr);
    return SUCCEEDED(g.chain->Present(1, 0));
}

Picture Upload(const uint32_t* pixels, uint32_t width, uint32_t height, bool smaller) {
    D3D11_TEXTURE2D_DESC desc{width, height, smaller ? 0u : 1u, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}};
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (smaller ? UINT(D3D11_BIND_RENDER_TARGET) : 0);
    desc.MiscFlags = smaller ? UINT(D3D11_RESOURCE_MISC_GENERATE_MIPS) : 0;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    if (FAILED(g.device->CreateTexture2D(&desc, nullptr, &texture))) return {};
    g.context->UpdateSubresource(texture.Get(), 0, nullptr, pixels, width * 4, 0);
    if (FAILED(g.device->CreateShaderResourceView(texture.Get(), nullptr, &view))) return {};
    if (smaller) g.context->GenerateMips(view.Get());
    return {ImTextureID(view.Get()), Hold(view)};
}

Shaders Compile(const std::string& hlsl, const char* vertex, const char* pixel) {
    return {Hold(CompileOne(hlsl, vertex, "vs_5_0")), Hold(CompileOne(hlsl, pixel, "ps_5_0"))};
}

std::unique_ptr<Pass> Make(const Shaders& shaders, size_t constants) {
    auto out = std::make_unique<Drawn>();
    auto* vertex = static_cast<ID3DBlob*>(shaders.vertex.get());
    auto* pixel = static_cast<ID3DBlob*>(shaders.pixel.get());
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = UINT(constants);
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    g.device->CreateBuffer(&desc, nullptr, &out->constants);
    g.device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &out->vertex);
    g.device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &out->pixel);
    return out->constants && out->vertex && out->pixel ? std::move(out) : nullptr;
}

void Draw(Pass& pass, const void* constants, float width, float height) {
    const Drawn& drawn = static_cast<Drawn&>(pass);
    ID3D11DeviceContext* context = g.context.Get();
    context->UpdateSubresource(drawn.constants.Get(), 0, nullptr, constants, 0, 0);
    D3D11_VIEWPORT view{0, 0, width, height, 0, 1};
    context->RSSetViewports(1, &view);
    context->RSSetState(nullptr);
    context->OMSetBlendState(nullptr, nullptr, ~0u);
    context->OMSetDepthStencilState(nullptr, 0);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(drawn.vertex.Get(), nullptr, 0);
    context->PSSetShader(drawn.pixel.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, drawn.constants.GetAddressOf());
    context->Draw(3, 0);
}

}  // namespace launcher::canvas
