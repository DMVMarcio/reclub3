#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include "gpu/frame_pacer.h"

namespace gpu {

// the pictures are ID3D12Resources, in the common state
class D3D12Pacer final : public FramePacer {
public:
    // queue: the one the swap chain was made with; drawn: the renderer's fence
    D3D12Pacer(ID3D12Device* device, ID3D12CommandQueue* queue, IDXGISwapChain3* swap, ID3D12Fence* drawn);
    ~D3D12Pacer() override;

    static Microsoft::WRL::ComPtr<ID3D12CommandQueue> MakeQueue(ID3D12Device* device);
    ID3D12Fence* Done() const { return fence_.Get(); }

private:
    static constexpr uint32_t kLists = 2 * kMost;

    bool IsDrawn(uint64_t value) override { return drawn_->GetCompletedValue() >= value; }
    void WaitDrawn(uint64_t value) override;
    void QueueAfter(uint64_t value) override { queue_->Wait(drawn_.Get(), value); }
    void Put(void* image, const Group& group) override;
    void Idle() override;

    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_, drawn_;
    std::array<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>, kLists> alloc_;
    std::array<uint64_t, kLists> alloc_done_{};
    HANDLE event_ = nullptr;
};

}  // namespace gpu
