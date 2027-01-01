// Shows pictures in groups: the first of those made between two frames of the title as soon as the GPU has them, the
// others and the frame itself spread over a frame's time. On a thread and a queue of its own, for neither the wait nor the
// renderer's next frame, which may already be under way, is to hold a picture back. Each renderer's pacer, in
// d3d12_pacer.cpp and vulkan_pacer.cpp, puts a picture into the window.
#pragma once
#include <array>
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
    static constexpr int kMost = 6;    // pictures in one

    struct Shown {
        void* image;  // the renderer's own, like those of the window
        float after;  // parts of a frame's time
    };
    struct Group {
        std::array<Shown, kMost> pictures{};
        int count = 0;
        bool alone = true;                // the frame, with nothing made before it
        uint64_t drawn = 0;               // of the renderer's fence, once all are drawn
        uint32_t interval = 0, flags = 0;  // Direct3D's, for Present
        std::chrono::steady_clock::time_point handed{};  // Show sets it
    };

    virtual ~FramePacer() = default;
    FramePacer(const FramePacer&) = delete;
    FramePacer& operator=(const FramePacer&) = delete;

    // waits while the last group is still to be begun. Returns the value of the pacer's own fence from which the pictures
    // of the group before that one are free
    uint64_t Show(const Group& group);
    void Drain();  // until nothing waits and the GPU is done with every image

protected:
    using Clock = std::chrono::steady_clock;

    FramePacer() = default;
    // the last thing a pacer does as it is made, and the first as it goes: what is left is shown
    void Begin();
    void End();

    // on the thread
    virtual bool IsDrawn(uint64_t value) = 0;
    virtual void WaitDrawn(uint64_t value) = 0;  // here
    virtual void QueueAfter(uint64_t value) = 0;  // on the queue: the next Put goes after it
    virtual void Put(void* image, const Group& group) = 0;  // counts puts_
    virtual void Idle() = 0;  // any thread, while nothing is being shown

    uint64_t puts_ = 0;  // the pacer's fence

private:
    void Run();
    void ShowNow(const Group& group);
    void Until(Clock::time_point at);

    uint64_t shown_ = 0;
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
