// Memory for the textures of the Direct3D 12 renderer, taken in large heaps: a resource of its own for each costs the
// system a third of a millisecond, and a level brings hundreds in one frame.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <memory>

namespace gpu {

class TexturePool {
public:
    explicit TexturePool(ID3D12Device* device);
    // a texture in COPY_DEST whose bytes are not set. Its memory comes back when the last reference to it goes, which
    // must be after the GPU is done with it, as for any resource; the pool may be gone by then
    HRESULT Create(const D3D12_RESOURCE_DESC& desc, ID3D12Resource** out);

private:
    struct Heaps;
    class Lease;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    std::shared_ptr<Heaps> heaps_;
};

}  // namespace gpu
