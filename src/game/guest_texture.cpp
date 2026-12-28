#include "game/guest_texture.h"

#include <algorithm>
#include <bit>

#include "gpu/texture.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

using namespace kernel;

namespace guest_texture {

// the bits of x and y take turns, until the shorter side runs out of them
uint32_t Place(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t at = 0;
    for (uint32_t bit = 1, to = 1; bit < std::max(w, h); bit <<= 1) {
        if (bit < w) at |= x & bit ? to : 0, to <<= 1;
        if (bit < h) at |= y & bit ? to : 0, to <<= 1;
    }
    return at;
}

bool Fit(Texture& t, uint32_t w, uint32_t h) {
    if (t.data && t.w == w && t.h == h) return true;
    constexpr uint32_t kArgb = 6, kTwoDimensions = 2 << 4, kColorBorder = 1 << 3, kOneLevel = 1 << 16;
    uint32_t bytes = w * h * 4;
    if (!t.data || bytes > t.capacity) {
        uint32_t data = mem::AllocContiguous(bytes, 0, 0xFFFFFFFF, 0x1000);
        if (!data) return false;
        mem::LeaveOut(bytes);
        t.data = data;
        t.capacity = bytes;
    }
    t.w = w, t.h = h;
    if (!t.header) t.header = mem::AllocSystem(20);
    W32(t.header, 0x00040001);  // a texture with one reference
    W32(t.header + 4, mem::PhysicalFromVirtual(t.data));
    W32(t.header + 8, 0);
    W32(t.header + 12, uint32_t(std::countr_zero(w)) << 20 | uint32_t(std::countr_zero(h)) << 24 | kOneLevel |
                           kArgb << 8 | kTwoDimensions | kColorBorder | 1);
    W32(t.header + 16, 0);
    return true;
}

void Write(const Texture& t, const std::vector<uint32_t>& pixels) {
    // a pixel's place is the sum of its column's and its row's
    std::vector<uint32_t> across(t.w), down(t.h);
    for (uint32_t x = 0; x < t.w; x++) across[x] = Place(x, 0, t.w, t.h);
    for (uint32_t y = 0; y < t.h; y++) down[y] = Place(0, y, t.w, t.h);
    auto* to = static_cast<uint32_t*>(HostPtr(t.data));
    for (uint32_t y = 0; y < t.h; y++)
        for (uint32_t x = 0; x < t.w; x++) to[across[x] + down[y]] = pixels[size_t(y) * t.w + x];
    gpu::MarkDirty(t.header);
}

}  // namespace guest_texture
