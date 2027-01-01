#include "gpu/pack_memory.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _WIN32
#include <dxgi.h>
#include <wrl/client.h>
#else
#include "linux/graphics_card.h"
#endif

#include <cstdlib>

#include "core/log.h"

#define STB_DXT_IMPLEMENTATION
#define STB_DXT_STATIC
#include <stb_dxt.h>

namespace gpu::pack_memory {

using texturedumper::Image;
using texturedumper::Level;

namespace {

constexpr uint64_t kMegabyte = 1 << 20;

bool Uncompressed(DXGI_FORMAT f) { return f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM; }

uint64_t FindBudget() {
    uint64_t own = 0, shared = 0;
#ifdef _WIN32
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &adapter)); i++) {
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(adapter->GetDesc1(&desc)) || desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            own = std::max<uint64_t>(own, desc.DedicatedVideoMemory);
            shared = std::max<uint64_t>(shared, desc.SharedSystemMemory);
        }
    }
#else
    own = graphics_card::Get().memory;
    shared = graphics_card::Get().shared;
#endif
    // a card inside the processor has next to none of its own, and shares half the computer's
    uint64_t budget = std::max({own / 2, shared / 8, 256 * kMegabyte});
    if (const char* set = std::getenv("XBE_TEXTURE_MB")) budget = std::strtoull(set, nullptr, 10) * kMegabyte;
    LOGR("texture pack: up to %llu MB", static_cast<unsigned long long>(budget / kMegabyte));
    return budget;
}

Level CompressLevel(const Level& from, uint32_t w, uint32_t h, bool alpha, bool swap) {
    const uint32_t across = (w + 3) / 4, down = (h + 3) / 4, size = alpha ? 16 : 8;
    Level out{std::vector<uint8_t>(size_t(across) * down * size), across * size};
    uint8_t block[16 * 4];
    for (uint32_t y = 0; y < down; y++)
        for (uint32_t x = 0; x < across; x++) {
            for (uint32_t i = 0; i < 16; i++) {
                const uint32_t px = std::min(x * 4 + i % 4, w - 1), py = std::min(y * 4 + i / 4, h - 1);
                const uint8_t* p = &from.px[size_t(py) * from.pitch + px * 4];
                block[i * 4] = p[swap ? 2 : 0];
                block[i * 4 + 1] = p[1];
                block[i * 4 + 2] = p[swap ? 0 : 2];
                block[i * 4 + 3] = p[3];
            }
            stb_compress_dxt_block(&out.px[size_t(y) * out.pitch + x * size], block, alpha, STB_DXT_HIGHQUAL);
        }
    return out;
}

}  // namespace

uint64_t Bytes(const Image& image) {
    uint64_t sum = 0;
    for (const Level& l : image.levels) sum += l.px.size();
    return sum;
}

uint64_t Budget() {
    static const uint64_t budget = FindBudget();
    return budget;
}

void Compress(Image& image) {
    constexpr uint32_t kSmall = 512 * 512;  // pixels: these stay exact, the menus' among them
    if (!Uncompressed(image.format) || image.width * uint64_t(image.height) <= kSmall) return;
    if ((image.width | image.height) & 3) return;
    const Level& top = image.levels[0];
    bool alpha = false;
    for (size_t i = 3; i < top.px.size() && !alpha; i += 4) alpha = top.px[i] != 255;
    const bool swap = image.format == DXGI_FORMAT_B8G8R8A8_UNORM;
    for (size_t l = 0; l < image.levels.size(); l++)
        image.levels[l] = CompressLevel(image.levels[l], std::max(image.width >> l, 1u),
                                        std::max(image.height >> l, 1u), alpha, swap);
    image.format = alpha ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_BC1_UNORM;
}

void Fit(Image& image, uint64_t kept) {
    constexpr uint32_t kLeast = 256;  // side: about what the game's own have
    while (image.levels.size() > 1 && std::max(image.width, image.height) > kLeast &&
           kept + Bytes(image) > Budget()) {
        const uint32_t w = image.width / 2, h = image.height / 2;
        if (!Uncompressed(image.format) && ((w | h) & 3 || !w || !h)) return;  // a top level is whole blocks
        image.levels.erase(image.levels.begin());
        image.width = std::max(w, 1u);
        image.height = std::max(h, 1u);
    }
}

}  // namespace gpu::pack_memory
