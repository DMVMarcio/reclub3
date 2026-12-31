#include "gpu/texture_pool.h"

#include <atomic>
#include <list>
#include <map>
#include <mutex>

namespace gpu {

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint64_t kHeapBytes = 32ull << 20;
constexpr uint64_t kMostPooled = 8ull << 20;  // larger ones are few: a resource of their own

// {9A4C2B0E-6B0D-4D35-9F0E-52B1C1D7A6E3}
constexpr GUID kLease = {0x9a4c2b0e, 0x6b0d, 0x4d35, {0x9f, 0x0e, 0x52, 0xb1, 0xc1, 0xd7, 0xa6, 0xe3}};

uint64_t Up(uint64_t n, uint64_t align) { return (n + align - 1) & ~(align - 1); }

}  // namespace

struct TexturePool::Heaps {
    struct Heap {
        ComPtr<ID3D12Heap> heap;
        std::map<uint64_t, uint64_t> free;  // offset, bytes
        uint64_t used = 0;
    };
    std::mutex lock;
    std::list<Heap> all;

    // the first gap that holds it
    static bool Take(Heap& h, uint64_t bytes, uint64_t align, uint64_t& at) {
        for (auto it = h.free.begin(); it != h.free.end(); ++it) {
            const auto [from, size] = *it;
            at = Up(from, align);
            if (at + bytes > from + size) continue;
            h.free.erase(it);
            if (at > from) h.free[from] = at - from;
            if (from + size > at + bytes) h.free[at + bytes] = from + size - at - bytes;
            h.used += bytes;
            return true;
        }
        return false;
    }

    void Give(Heap* h, uint64_t at, uint64_t bytes) {
        std::lock_guard hold(lock);
        h->used -= bytes;
        auto next = h->free.lower_bound(at);
        if (next != h->free.end() && next->first == at + bytes) {
            bytes += next->second;
            next = h->free.erase(next);
        }
        if (next != h->free.begin()) {
            auto before = std::prev(next);
            if (before->first + before->second == at) {
                before->second += bytes;
                return Trim(h);
            }
        }
        h->free[at] = bytes;
        Trim(h);
    }

    // an empty heap goes back to the system, except the last
    void Trim(Heap* h) {
        if (h->used || all.size() < 2) return;
        all.remove_if([&](const Heap& other) { return &other == h; });
    }
};

// what a texture holds as private data: the runtime lets go of it with the texture itself
class TexturePool::Lease final : public IUnknown {
public:
    Lease(std::shared_ptr<Heaps> heaps, Heaps::Heap* heap, uint64_t at, uint64_t bytes)
        : heaps_(std::move(heaps)), memory_(heap->heap), heap_(heap), at_(at), bytes_(bytes) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id != __uuidof(IUnknown)) return *out = nullptr, E_NOINTERFACE;
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (!left) {
            heaps_->Give(heap_, at_, bytes_);
            delete this;
        }
        return left;
    }

private:
    std::shared_ptr<Heaps> heaps_;
    ComPtr<ID3D12Heap> memory_;
    Heaps::Heap* heap_;
    uint64_t at_, bytes_;
    std::atomic<ULONG> references_{1};
};

TexturePool::TexturePool(ID3D12Device* device) : device_(device), heaps_(std::make_shared<Heaps>()) {}

HRESULT TexturePool::Create(const D3D12_RESOURCE_DESC& desc, ID3D12Resource** out) {
    auto own = [&] {
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        return device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                nullptr, IID_PPV_ARGS(out));
    };
    // textures up to 64 KB may stand 4 KB apart; the answer says whether this one may
    D3D12_RESOURCE_DESC placed = desc;
    placed.Alignment = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
    D3D12_RESOURCE_ALLOCATION_INFO info = device_->GetResourceAllocationInfo(0, 1, &placed);
    if (info.SizeInBytes == UINT64_MAX || info.Alignment != D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT) {
        placed.Alignment = 0;
        info = device_->GetResourceAllocationInfo(0, 1, &placed);
    }
    if (info.SizeInBytes > kMostPooled) return own();  // UINT64_MAX too: the reason comes from there

    std::unique_lock hold(heaps_->lock);
    Heaps::Heap* from = nullptr;
    uint64_t at = 0;
    for (Heaps::Heap& h : heaps_->all) {
        if (!Heaps::Take(h, info.SizeInBytes, info.Alignment, at)) continue;
        from = &h;
        break;
    }
    if (!from) {
        D3D12_HEAP_DESC hd{kHeapBytes, {D3D12_HEAP_TYPE_DEFAULT}, 0, D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES};
        ComPtr<ID3D12Heap> heap;
        // without the zeroes when the system knows how to leave them out: every texture is written whole
        hd.Flags |= D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
        if (FAILED(device_->CreateHeap(&hd, IID_PPV_ARGS(&heap)))) {
            hd.Flags &= ~D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
            if (FAILED(device_->CreateHeap(&hd, IID_PPV_ARGS(&heap)))) return hold.unlock(), own();
        }
        from = &heaps_->all.emplace_back();
        from->heap = std::move(heap);
        from->free[0] = kHeapBytes;
        Heaps::Take(*from, info.SizeInBytes, info.Alignment, at);
    }
    ComPtr<Lease> lease;
    lease.Attach(new Lease(heaps_, from, at, info.SizeInBytes));
    const ComPtr<ID3D12Heap> heap = from->heap;
    hold.unlock();
    ComPtr<ID3D12Resource> made;
    HRESULT hr = device_->CreatePlacedResource(heap.Get(), at, &placed, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(&made));
    if (SUCCEEDED(hr)) hr = made->SetPrivateDataInterface(kLease, lease.Get());
    if (FAILED(hr)) return own();
    *out = made.Detach();
    return S_OK;
}

}  // namespace gpu
