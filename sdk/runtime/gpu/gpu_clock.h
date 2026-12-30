#pragma once
// The GPU's own time for each part of core/cost.h: stamps in the order of the draws, read some frames later
#include <array>
#include <cstdint>

#include "core/cost.h"

namespace gpu {

class GpuClock {
public:
    static constexpr uint32_t kSlots = 5, kMarks = 1024, kStamps = kSlots * kMarks;  // more frames than are under way

    virtual ~GpuClock() = default;

    // what is drawn from here on belongs to a part
    void Mark(uint8_t part) {
        if (part == part_ && count_) return;
        part_ = part;
        if (!open_ || count_ + 1 >= kMarks) return;
        parts_[count_] = part;
        Stamp(slot_ * kMarks + count_++);
    }
    // a frame's commands start
    void BeginFrame() {
        slot_ = (slot_ + 1) % kSlots;
        if (Kept& kept = kept_[slot_]; kept.count) {
            Read(kept);
            kept.count = 0;
        }
        count_ = 0;
        open_ = cost::g_on && Open(slot_);
        Mark(part_);
    }
    // and are about to go to the GPU
    void EndFrame() {
        if (!open_) return;
        Stamp(slot_ * kMarks + count_);
        Close(slot_, count_ + 1);
        kept_[slot_] = {count_, parts_};
        open_ = false;
    }

protected:
    virtual bool Open(uint32_t slot) = 0;  // false: this frame goes without
    virtual void Stamp(uint32_t index) = 0;
    virtual void Close(uint32_t slot, uint32_t count) = 0;
    // nanoseconds a tick, 0 when the stamps are not there
    virtual double Ticks(uint32_t slot, uint32_t count, uint64_t* out) = 0;

private:
    struct Kept {
        uint32_t count = 0;
        std::array<uint8_t, kMarks> parts{};
    };
    void Read(const Kept& kept) {
        std::array<uint64_t, kMarks> at{};
        const double ns = Ticks(slot_, kept.count + 1, at.data());
        if (ns <= 0) return;
        for (uint32_t i = 0; i < kept.count; i++) {
            if (at[i + 1] > at[i]) cost::g_ns[cost::kCard][kept.parts[i]] += uint64_t(double(at[i + 1] - at[i]) * ns);
        }
        cost::g_frames[cost::kCard]++;
    }

    std::array<Kept, kSlots> kept_{};
    std::array<uint8_t, kMarks> parts_{};
    uint32_t slot_ = 0, count_ = 0;
    uint8_t part_ = cost::kRest;
    bool open_ = false;
};

}  // namespace gpu
