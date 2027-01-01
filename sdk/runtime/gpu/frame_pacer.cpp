#include "gpu/frame_pacer.h"

#include <algorithm>

#include "core/log.h"
#include "gpu/render_hooks.h"

namespace gpu {

using Microsoft::WRL::ComPtr;

ComPtr<ID3D12CommandQueue> FramePacer::MakeQueue(ID3D12Device* device) {
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC d{};
    d.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    d.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
    device->CreateCommandQueue(&d, IID_PPV_ARGS(&queue));
    return queue;
}

FramePacer::FramePacer(ID3D12Device* device, ID3D12CommandQueue* queue, IDXGISwapChain3* swap)
    : queue_(queue), swap_(swap) {
    bool made = SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
    for (auto& a : alloc_)
        made = made && SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)));
    made = made && SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc_[0].Get(), nullptr,
                                                       IID_PPV_ARGS(&list_)));
    if (made) list_->Close();
    if (!made) LOGE("d3d12: no command list for pairs of frames");
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    thread_ = std::thread([this] { Run(); });
}

FramePacer::~FramePacer() {
    Drain();
    {
        std::lock_guard hold(lock_);
        leave_ = true;
    }
    changed_.notify_all();
    thread_.join();
    CloseHandle(event_);
}

uint64_t FramePacer::Show(const Group& group) {
    const auto handed = Clock::now();
    std::unique_lock hold(lock_);
    changed_.wait(hold, [this] { return !next_; });
    next_ = group;
    next_->handed = handed;
    changed_.notify_all();
    // with nothing to keep a rhythm between, the renderer waits for the monitor as it always does
    if (group.alone) changed_.wait(hold, [this] { return !next_ && !showing_; });
    return shown_;
}

void FramePacer::Drain() {
    std::unique_lock hold(lock_);
    changed_.wait(hold, [this] { return !next_ && !showing_; });
    // Present's own work is on the queue too
    if (!list_) return;
    queue_->Signal(fence_.Get(), ++puts_);
    fence_->SetEventOnCompletion(puts_, nullptr);
}

void FramePacer::Until(Clock::time_point at) {
    using std::chrono::milliseconds;
    // the next frame waits here long before the GPU has drawn it: only drawn does it say that this one is late
    const auto late = [this] {
        std::lock_guard hold(lock_);
        return next_ && next_->fence->GetCompletedValue() >= next_->drawn;
    };
    while (Clock::now() + milliseconds(2) < at) {
        if (late()) return;
        Sleep(1);
    }
    while (Clock::now() < at) std::this_thread::yield();
}

void FramePacer::Put(ID3D12Resource* image, const Group& group) {
    const size_t turn = size_t(puts_ % kLists);
    if (alloc_done_[turn] > fence_->GetCompletedValue()) fence_->SetEventOnCompletion(alloc_done_[turn], nullptr);
    ComPtr<ID3D12Resource> back;
    if (FAILED(swap_->GetBuffer(swap_->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back)))) return;
    alloc_[turn]->Reset();
    list_->Reset(alloc_[turn].Get(), nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {back.Get(), 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST};
    list_->ResourceBarrier(1, &b);
    list_->CopyResource(back.Get(), image);  // which goes from common to a source and back by itself
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list_->ResourceBarrier(1, &b);
    list_->Close();
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), alloc_done_[turn] = ++puts_);
    swap_->Present(group.interval, group.flags);
}

void FramePacer::ShowNow(const Group& group) {
    if (group.alone) {  // the GPU's to wait for, as it is without a pacer
        queue_->Wait(group.fence, group.drawn);
        last_drawn_ = Clock::now();
        Put(group.pictures[0].image, group);
        g_frames_shown++;
        return;
    }
    if (group.fence->GetCompletedValue() < group.drawn) {
        group.fence->SetEventOnCompletion(group.drawn, event_);
        WaitForSingleObject(event_, INFINITE);
    }
    const auto now = Clock::now();
    constexpr float kLongest = 0.2f;  // seconds; past it the game stood still
    const auto since = [&](Clock::time_point t) { return std::min(std::chrono::duration<float>(now - t).count(), kLongest); };
    // the GPU was at it since this frame was handed over, or since it was done with the last one, at most
    busy_ += (since(std::max(group.handed, last_drawn_)) * 1000 - busy_) * 0.1f;
    g_frame_pairs_busy = busy_;
    usual_ += (since(last_drawn_) - usual_) * 0.15f;
    last_drawn_ = now;
    for (int i = 0; i < group.count; i++) {
        const std::chrono::duration<float> after(usual_ * group.pictures[i].after);
        Until(now + std::chrono::duration_cast<Clock::duration>(after));
        Put(group.pictures[i].image, group);
        g_frames_shown++;
    }
}

void FramePacer::Run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    for (;;) {
        Group group;
        {
            std::unique_lock hold(lock_);
            changed_.wait(hold, [this] { return next_ || leave_; });
            if (!next_) return;
            group = *next_;
            next_.reset();
            showing_ = true;
        }
        changed_.notify_all();
        if (list_) ShowNow(group);
        {
            std::lock_guard hold(lock_);
            showing_ = false;
            shown_ = puts_;
        }
        changed_.notify_all();
    }
}

}  // namespace gpu
