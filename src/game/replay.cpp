// A replay is the race driven again from the buttons that were pressed, frame by frame. Every 30 frames the game compares
// the player's place with the one it recorded, and ends the replay when they differ at all. On the console each frame was
// 1/30 s; here each has its own length, so that is recorded too.
#include "game/replay.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kPlay = 0x557ED0, kState = 0x4;  // of it: 2 in a race, 3 in its replay
constexpr uint32_t kReplaying = 3;
constexpr uint32_t kFrameSeconds = 0x4B2D58;  // that this frame lasts, as src/game/frame_rate.cpp has it

std::vector<float> g_steps;  // of the race's frames since its start
size_t g_next = 0;           // in a replay, the frame about to be driven

}  // namespace

namespace replay {

bool Running() {
    uint32_t play = R32(kPlay);
    return play && R32(play + kState) == kReplaying;
}

std::optional<float> NextStep() {
    using clock = std::chrono::steady_clock;
    static clock::time_point due{};
    if (!Running() || g_next >= g_steps.size()) return std::nullopt;
    const float step = g_steps[g_next];
    // the race may have been driven at fewer frames a second than are shown now
    const clock::time_point now = clock::now();
    due = std::clamp(due, now - std::chrono::milliseconds(20), now + std::chrono::milliseconds(40));
    std::this_thread::sleep_until(due);
    due += std::chrono::duration_cast<clock::duration>(std::chrono::duration<float>(step));
    return step;
}

}  // namespace replay

// a race begins, and its recording, thiscall()
X86_EXTERN_FUNC(__imp__sub_00023DC0);
X86_FUNC(sub_00023DC0) {
    g_steps.clear();
    __imp__sub_00023DC0(ctx, base);
}

// its replay begins, also over again, thiscall()
X86_EXTERN_FUNC(__imp__sub_00023D50);
X86_FUNC(sub_00023D50) {
    g_next = 0;
    __imp__sub_00023D50(ctx, base);
}

// a frame of either was driven, thiscall(); not called in the pause menu
X86_EXTERN_FUNC(__imp__sub_0002DAC0);
X86_FUNC(sub_0002DAC0) {
    if (replay::Running()) {
        g_next++;
    } else {
        g_steps.push_back(G<float>(kFrameSeconds));
    }
    __imp__sub_0002DAC0(ctx, base);
}
