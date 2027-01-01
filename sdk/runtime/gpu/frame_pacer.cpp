#include "gpu/frame_pacer.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>

#include "gpu/render_hooks.h"

namespace gpu {

void FramePacer::Begin() {
    thread_ = std::thread([this] { Run(); });
}

void FramePacer::End() {
    Drain();
    {
        std::lock_guard hold(lock_);
        leave_ = true;
    }
    changed_.notify_all();
    thread_.join();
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
    Idle();
}

void FramePacer::Until(Clock::time_point at) {
    using std::chrono::milliseconds;
    // the next frame waits here long before the GPU has drawn it: only drawn does it say that this one is late
    const auto late = [this] {
        std::lock_guard hold(lock_);
        return next_ && IsDrawn(next_->drawn);
    };
    while (Clock::now() + milliseconds(2) < at) {
        if (late()) return;
        Sleep(1);
    }
    while (Clock::now() < at) std::this_thread::yield();
}

void FramePacer::ShowNow(const Group& group) {
    if (group.alone) {  // the GPU's to wait for, as it is without a pacer
        QueueAfter(group.drawn);
        last_drawn_ = Clock::now();
        Put(group.pictures[0].image, group);
        g_frames_shown++;
        return;
    }
    WaitDrawn(group.drawn);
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
        ShowNow(group);
        {
            std::lock_guard hold(lock_);
            showing_ = false;
            shown_ = puts_;
        }
        changed_.notify_all();
    }
}

}  // namespace gpu
