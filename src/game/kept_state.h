#pragma once
#include <array>
#include <cstdint>
#include <cstring>

#include "gpu/simple_dirty.h"
#include "gpu/state.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

// For draws of our own among the game's: what they set is as the game left it again once this goes. One at a time.
class KeptState {
public:
    KeptState() : state_(d3d::State()) {
        kept_ = state_;
        std::memcpy(render_.data(), kernel::HostPtr(kRenderState), sizeof(render_));
        std::memcpy(texture_.data(), kernel::HostPtr(kTextureState), sizeof(texture_));
    }
    ~KeptState() {
        std::memcpy(kernel::HostPtr(kRenderState), render_.data(), sizeof(render_));
        std::memcpy(kernel::HostPtr(kTextureState), texture_.data(), sizeof(texture_));
        state_ = kept_;
        gpu::MarkAllSimple();
    }
    KeptState(const KeptState&) = delete;
    KeptState& operator=(const KeptState&) = delete;

protected:
    static constexpr uint32_t kRenderState = 0x422AE0,
                              kTextureState = 0x4228E0;  // the library's own copies, read by each draw

    static void Render(uint32_t index, uint32_t value) { kernel::W32(kRenderState + index * 4, value); }
    void Simple(uint32_t method, uint32_t value) { state_.simple[method / 4] = value; }
    // one texture, times the corners' colour, by the first stage alone
    static void OneTexture(uint32_t address, uint32_t mips) {
        constexpr uint32_t kLinear = 2, kDisable = 1, kModulate = 4, kTexture = 2, kDiffuse = 0, kCurrent = 1;
        std::array<uint32_t, gpu::kTssCount> stage{};
        stage[gpu::kTssAddressU] = stage[gpu::kTssAddressV] = stage[gpu::kTssAddressW] = address;
        stage[gpu::kTssMagFilter] = stage[gpu::kTssMinFilter] = kLinear;
        stage[gpu::kTssMipFilter] = mips;
        stage[gpu::kTssColorOp] = stage[gpu::kTssAlphaOp] = kModulate;
        stage[gpu::kTssColorArg1] = stage[gpu::kTssAlphaArg1] = kTexture;
        stage[gpu::kTssColorArg2] = stage[gpu::kTssAlphaArg2] = kDiffuse;
        stage[gpu::kTssResultArg] = kCurrent;
        std::memcpy(kernel::HostPtr(kTextureState), stage.data(), sizeof(stage));
        kernel::W32(kTextureState + (gpu::kTssCount + gpu::kTssColorOp) * 4, kDisable);
        kernel::W32(kTextureState + (gpu::kTssCount + gpu::kTssAlphaOp) * 4, kDisable);
    }

    gpu::State& state_;

private:
    static inline gpu::State kept_;  // too large for the stack
    std::array<uint32_t, gpu::kRsMax> render_;
    std::array<uint32_t, 4 * gpu::kTssCount> texture_;
};
