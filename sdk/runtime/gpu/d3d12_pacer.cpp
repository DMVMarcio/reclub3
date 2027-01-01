#include "gpu/d3d12_pacer.h"

#include <utility>

#include "core/log.h"

namespace gpu {

using Microsoft::WRL::ComPtr;

ComPtr<ID3D12CommandQueue> D3D12Pacer::MakeQueue(ID3D12Device* device) {
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC d{};
    d.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    d.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
    device->CreateCommandQueue(&d, IID_PPV_ARGS(&queue));
    return queue;
}

D3D12Pacer::D3D12Pacer(ID3D12Device* device, ID3D12CommandQueue* queue, IDXGISwapChain3* swap, ID3D12Fence* drawn)
    : queue_(queue), swap_(swap), drawn_(drawn) {
    bool made = SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
    for (auto& a : alloc_)
        made = made && SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)));
    made = made && SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc_[0].Get(), nullptr,
                                                       IID_PPV_ARGS(&list_)));
    if (made) list_->Close();
    if (!made) LOGE("d3d12: no command list for pairs of frames");
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Begin();
}

D3D12Pacer::~D3D12Pacer() {
    End();
    CloseHandle(event_);
}

void D3D12Pacer::WaitDrawn(uint64_t value) {
    if (IsDrawn(value)) return;
    drawn_->SetEventOnCompletion(value, event_);
    WaitForSingleObject(event_, INFINITE);
}

void D3D12Pacer::Put(void* image, const Group& group) {
    if (!list_) return;
    const size_t turn = size_t(puts_ % kLists);
    if (alloc_done_[turn] > fence_->GetCompletedValue()) fence_->SetEventOnCompletion(alloc_done_[turn], nullptr);
    ComPtr<ID3D12Resource> back;
    if (FAILED(swap_->GetBuffer(swap_->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back)))) return;
    alloc_[turn]->Reset();
    list_->Reset(alloc_[turn].Get(), nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {back.Get(), 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST};
    list_->ResourceBarrier(1, &b);
    list_->CopyResource(back.Get(), static_cast<ID3D12Resource*>(image));  // which goes from common to a source and back by itself
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list_->ResourceBarrier(1, &b);
    list_->Close();
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), alloc_done_[turn] = ++puts_);
    swap_->Present(group.interval, group.flags);
}

void D3D12Pacer::Idle() {
    // Present's own work is on the queue too
    if (!list_) return;
    queue_->Signal(fence_.Get(), ++puts_);
    fence_->SetEventOnCompletion(puts_, nullptr);
}

}  // namespace gpu
