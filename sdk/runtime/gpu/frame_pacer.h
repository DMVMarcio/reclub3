// Shows pictures in groups on Direct3D 12: the first of those made between two frames of the title as soon as the GPU has
// them, the others and the frame itself spread over a frame's time. On a thread and a queue of its own, for neither the wait nor the renderer's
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
    static constexpr int kGroups = 3;  // the renderer draws in turn: one on show, one that waits, one being drawn
    static constexpr int kMost = 4;    // pictures in one

    struct Picture {
        ID3D12Resource* image;  // like the back buffers, in the common state
        float after;            // parts of a frame's time
    };
    struct Group {
        std::array<Picture, kMost> pictures{};
        int count = 0;
        bool alone = true;             // the frame, with nothing made before it
        ID3D12Fence* fence = nullptr;  // all are drawn once it is at this value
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

    // waits while the last group is still to be begun. Returns the value of Done from which the pictures of the group
    // before that one are free
    uint64_t Show(const Group& group);
    ID3D12Fence* Done() const { return fence_.Get(); }
    void Drain();                 // until nothing waits and the GPU is done with every image

private:
    using Clock = std::chrono::steady_clock;
    static constexpr uint32_t kLists = 2 * kMost;

    void Run();
    void ShowNow(const Group& group);
    void Put(ID3D12Resource* image, const Group& group);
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
    std::optional<Group> next_;
    bool showing_ = false, leave_ = false;

    Clock::time_point last_drawn_{};
    float usual_ = 1 / 60.0f;  // seconds from a frame to the next
    float busy_ = 0;           // milliseconds the GPU works on one
    std::thread thread_;
};

}  // namespace gpu
