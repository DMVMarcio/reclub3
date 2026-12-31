// Shows pictures in pairs on Direct3D 12: one made between two frames of the title as soon as the GPU has both, and the
// frame itself half a frame's time later. On a thread and a queue of its own, for neither the wait nor the renderer's
// next frame, which may already be under way, is to hold a picture back.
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

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>

namespace gpu {

class FramePacer {
public:
    static constexpr int kImages = 3;  // pairs the renderer draws in turn: one on show, one that waits, one being drawn

    struct Pair {
        ID3D12Resource *between = nullptr, *frame = nullptr;  // like the back buffers, in the common state
        ID3D12Fence* fence = nullptr;                         // both are drawn once it is at this value
        uint64_t drawn = 0;
        UINT interval = 0, flags = 0;  // for IDXGISwapChain::Present
        std::chrono::steady_clock::time_point handed{};  // Show sets it
    };

    // queue: the one the swap chain was made with
    FramePacer(ID3D12Device* device, ID3D12CommandQueue* queue, IDXGISwapChain3* swap);
    ~FramePacer();  // shows what is left
    FramePacer(const FramePacer&) = delete;
    FramePacer& operator=(const FramePacer&) = delete;

    static Microsoft::WRL::ComPtr<ID3D12CommandQueue> MakeQueue(ID3D12Device* device);

    // waits while the last pair is still to be begun. Returns the value of Done from which the pictures of the pair
    // before that one are free
    uint64_t Show(const Pair& pair);
    ID3D12Fence* Done() const { return fence_.Get(); }
    void Drain();                 // until nothing waits and the GPU is done with every image

private:
    using Clock = std::chrono::steady_clock;
    static constexpr uint32_t kLists = 6;

    void Run();
    void ShowNow(const Pair& pair);
    void Put(ID3D12Resource* image, const Pair& pair);
    void Until(Clock::time_point at);

    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    std::array<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>, kLists> alloc_;
    std::array<uint64_t, kLists> alloc_done_{};
    uint64_t puts_ = 0, shown_ = 0;
    HANDLE event_ = nullptr;

    std::mutex lock_;
    std::condition_variable changed_;
    std::optional<Pair> next_;
    bool showing_ = false, leave_ = false;

    Clock::time_point last_drawn_{};
    float usual_ = 1 / 60.0f;  // seconds from a frame to the next
    float busy_ = 0;           // milliseconds the GPU works on one
    std::thread thread_;
};

}  // namespace gpu
