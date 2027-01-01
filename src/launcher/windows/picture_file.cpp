#include "launcher/picture_file.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace launcher::picture_file {

namespace {

ComPtr<IWICImagingFactory> Factory() {
    ComPtr<IWICImagingFactory> wic;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    return wic;
}

Pixels Take(IWICBitmapSource* from, UINT w, UINT h) {
    ComPtr<IWICBitmapSource> source;
    if (FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, from, &source))) return {};
    Pixels out{w, h, std::vector<uint32_t>(size_t(w) * h)};
    if (FAILED(source->CopyPixels(nullptr, w * 4, UINT(out.bgra.size() * 4), reinterpret_cast<BYTE*>(out.bgra.data()))))
        return {};
    return out;
}

}  // namespace

Pixels Load(const std::filesystem::path& file, uint32_t widest, float& shape) {
    const ComPtr<IWICImagingFactory> wic = Factory();
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    UINT w = 0, h = 0;
    if (!wic ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                              &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h ||
        FAILED(wic->CreateBitmapScaler(&scaler)))
        return {};
    shape = float(w) / float(h);
    const float part = std::min(1.0f, float(widest) / float(std::max(w, h)));
    w = std::max(1u, UINT(float(w) * part)), h = std::max(1u, UINT(float(h) * part));
    if (FAILED(scaler->Initialize(frame.Get(), w, h, WICBitmapInterpolationModeFant))) return {};
    return Take(scaler.Get(), w, h);
}

Pixels Read(const unsigned char* bytes, size_t size) {
    const ComPtr<IWICImagingFactory> wic = Factory();
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT w = 0, h = 0;
    if (!wic || FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes), DWORD(size))) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h)
        return {};
    return Take(frame.Get(), w, h);
}

}  // namespace launcher::picture_file
