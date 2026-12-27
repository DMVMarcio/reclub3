#include "launcher/addons/cover.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <vector>

#include "launcher/logo_data.h"
#include "launcher/window.h"

using Microsoft::WRL::ComPtr;

namespace launcher::cover {

namespace {

std::filesystem::path g_file;
ComPtr<ID3D11ShaderResourceView> g_view;
ComPtr<ID3D11ShaderResourceView> g_logo;
bool g_logo_tried = false;
float g_shape = 0;

// no larger than a panel ever shows it
ComPtr<ID3D11ShaderResourceView> Load(const std::filesystem::path& file, float& shape) {
    constexpr UINT kWidest = 1024;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapSource> source;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                              &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h ||
        FAILED(wic->CreateBitmapScaler(&scaler)))
        return view;
    shape = float(w) / float(h);
    const float part = std::min(1.0f, float(kWidest) / float(std::max(w, h)));
    w = std::max(1u, UINT(float(w) * part)), h = std::max(1u, UINT(float(h) * part));
    if (FAILED(scaler->Initialize(frame.Get(), w, h, WICBitmapInterpolationModeFant)) ||
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, scaler.Get(), &source)))
        return view;
    std::vector<BYTE> pixels(size_t(w) * h * 4);
    if (FAILED(source->CopyPixels(nullptr, w * 4, UINT(pixels.size()), pixels.data()))) return view;
    D3D11_TEXTURE2D_DESC desc{
        w, h, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE};
    D3D11_SUBRESOURCE_DATA data{pixels.data(), w * 4};
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(window::Device()->CreateTexture2D(&desc, &data, &texture)))
        window::Device()->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
}

}  // namespace

Picture Get(const std::filesystem::path& file) {
    if (file != g_file) {
        g_file = file;
        std::error_code ec;
        g_view = std::filesystem::exists(file, ec) ? Load(file, g_shape) : nullptr;
    }
    if (!g_view) return {};
    return {ImTextureID(g_view.Get()), g_shape};
}

Picture Logo() {
    if (!g_logo_tried) {
        g_logo_tried = true;
        ComPtr<IWICImagingFactory> wic;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICBitmapSource> source;
        UINT w = 0, h = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
            SUCCEEDED(wic->CreateStream(&stream)) &&
            SUCCEEDED(
                stream->InitializeFromMemory(const_cast<BYTE*>(kReclub3LogoPng), DWORD(sizeof(kReclub3LogoPng)))) &&
            SUCCEEDED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w && h &&
            SUCCEEDED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame.Get(), &source))) {
            std::vector<BYTE> pixels(size_t(w) * h * 4);
            if (SUCCEEDED(source->CopyPixels(nullptr, w * 4, UINT(pixels.size()), pixels.data()))) {
                D3D11_TEXTURE2D_DESC desc{
                    w, h, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE};
                D3D11_SUBRESOURCE_DATA data{pixels.data(), w * 4};
                ComPtr<ID3D11Texture2D> texture;
                if (SUCCEEDED(window::Device()->CreateTexture2D(&desc, &data, &texture)))
                    window::Device()->CreateShaderResourceView(texture.Get(), nullptr, &g_logo);
            }
        }
    }
    if (!g_logo) return {};
    return {ImTextureID(g_logo.Get()), 1.0f};
}

void Forget() {
    g_view = nullptr;
    g_logo = nullptr;
    g_logo_tried = false;
    g_file.clear();
}

}  // namespace launcher::cover
