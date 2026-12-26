// The frame rate follows MAX FRAME RATE. The game advances a fixed step per frame, 1/60 s in menus and 1/30 s in play,
// but always asks for 30 frames a second, so its menus run at half speed. Here the step is the frame's real length.
// The engine was built for 30 and 60 fps: what it counts in frames is scaled at the hooks below.
#include "common/frame_rate.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>

#include "app/app.h"
#include "core/log.h"
#include "game/replay.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kFixedStep = 0x4B2D58;  // seconds a frame advances, set by sub_00020880 for each screen
constexpr uint32_t kGameClock = 0x53475C;  // seconds, a float
constexpr uint32_t kClockStep = 0x4B2D4C;  // what this frame added to it
constexpr uint32_t kInterval = 0x4B4E8C;   // index into the table of sub_002D27C0
constexpr uint32_t kSetInterval = 0x2D27C0;
constexpr uint32_t kOneBlank = 1, kTwoBlanks = 2;  // 4 is a movie's, one blank as well

constexpr double kConsoleStep = 1.0 / 30;
constexpr double kHitch = 0.1;  // seconds: a load, not a slow frame

// The step the game takes this frame: the usual frame length, steady while the rate is, corrected as the game clock
// drifts from the real one. Never longer than the console's: below 30 fps the game slows down as it did there, and a
// hitch is not caught up.
class Stepper {
public:
    float Next() {
        using clock = std::chrono::steady_clock;
        clock::time_point now = clock::now();
        double real = std::chrono::duration<double>(now - last_).count();
        last_ = now;
        if (real > kHitch) {
            behind_ = 0;
        } else {
            behind_ += std::min(real, kConsoleStep) - step_;
            usual_ += (std::min(real, kConsoleStep) - usual_) * 0.1;
        }
        double whole = 1 / std::round(1 / usual_);  // the timer's noise stays out of the physics
        step_ = std::abs(whole - usual_) < usual_ * 0.01 ? whole : usual_;
        if (std::abs(behind_) > step_ * 0.25) step_ += behind_ * 0.1;
        step_ = std::clamp(step_, kConsoleStep / 32, kConsoleStep);
        return float(step_);
    }

private:
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
    double usual_ = 1.0 / 60, step_ = 1.0 / 60, behind_ = 0;
};

float g_console_step = float(kConsoleStep);  // what the game itself set for the screen it is on

// two blanks hold the runtime to 30 fps, one leaves the rate to fps_cap
uint32_t Interval() {
    uint32_t cap = app::Get().fps_cap;
    return cap > app::kFpsCapRefresh && cap <= 30 ? kTwoBlanks : kOneBlank;
}

// 1 at the console's 30 fps, 0.5 at 60
float ConsoleFrames() { return float(GF(kFixedStep) / kConsoleStep); }

// frames in a console frame, at least one
uint32_t FramesPerConsoleFrame() { return std::max(uint32_t(std::lround(1 / ConsoleFrames())), 1u); }

// A float clock loses part of each small step hours in: the sum is kept in double precision. The game starts the clock
// over on its own.
void KeepClock(float before) {
    static double clock = 0;
    float after = GF(kGameClock), step = GF(kClockStep);
    if (float(clock) != before) clock = before;
    if (after != before + step) {
        clock = after;
        return;
    }
    clock += step;
    G<float>(kGameClock) = float(clock);
}

// MC3_CLOCK=1: the game clock against the real one, every five seconds
void LogClock() {
    static const bool on = std::getenv("MC3_CLOCK") != nullptr;
    if (!on) return;
    using clock = std::chrono::steady_clock;
    static clock::time_point since = clock::now();
    static float game = 0;
    static uint32_t frames = 0;
    frames++;
    double real = std::chrono::duration<double>(clock::now() - since).count();
    if (real < 5) return;
    LOGR("clock: %.3f s of game in %.3f s, %u frames, step %.3f ms", GF(kGameClock) - game, real, frames,
         GF(kFixedStep) * 1000);
    since = clock::now();
    game = GF(kGameClock);
    frames = 0;
}

}  // namespace

// the game's clock, once a frame
X86_EXTERN_FUNC(__imp__sub_0020B6F0);
X86_FUNC(sub_0020B6F0) {
    static Stepper stepper;
    static bool was_console = frame_rate::g_console;
    float step = stepper.Next();
    if (!frame_rate::g_console) {
        uint32_t interval = R32(kInterval);
        // MAX FRAME RATE changes at any time
        if ((interval == kOneBlank || interval == kTwoBlanks) && interval != Interval())
            CallGuest(ctx, kSetInterval, {Interval(), 0});
        G<float>(kFixedStep) = step;
    } else if (!was_console) {  // turned on in play: back to what the game had set, which it does once a screen
        if (R32(kInterval) == kOneBlank) CallGuest(ctx, kSetInterval, {kTwoBlanks, 0});
        G<float>(kFixedStep) = g_console_step;
    }
    if (std::optional<float> recorded = replay::NextStep()) G<float>(kFixedStep) = *recorded;
    was_console = frame_rate::g_console;
    float before = GF(kGameClock);
    __imp__sub_0020B6F0(ctx, base);
    if (!frame_rate::g_console) KeepClock(before);
    LogClock();
}

// a screen's fixed step, cdecl(rate, substeps)
X86_EXTERN_FUNC(__imp__sub_0020BB00);
X86_FUNC(sub_0020BB00) {
    __imp__sub_0020BB00(ctx, base);
    g_console_step = GF(kFixedStep);
}

// presentation interval, cdecl(index, unused): two blanks after every movie and at boot, whatever the screen's step
X86_EXTERN_FUNC(__imp__sub_002D27C0);
X86_FUNC(sub_002D27C0) {
    if (!frame_rate::g_console && R32(ctx.esp + 4) == kTwoBlanks) W32(ctx.esp + 4, Interval());
    __imp__sub_002D27C0(ctx, base);
}

// the frame rate below which the city drops detail, thiscall(fps): 30 as in play, a PC's short dips cost none
X86_EXTERN_FUNC(__imp__sub_0009BE00);
X86_FUNC(sub_0009BE00) {
    if (!frame_rate::g_console) W32(ctx.esp + 4, 30);
    __imp__sub_0009BE00(ctx, base);
}

// tyre marks grow a piece every so many frames: 1 at 30 fps, 2 at 60. Written (0x119DC9), a piece's length (0x119260)
// and the start value (0x2C1A12).
void MarkFramesEcx(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) ctx.ecx = FramesPerConsoleFrame();
}
void MarkFramesEax(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) ctx.eax = FramesPerConsoleFrame();
}

// share of the new value in an average kept from frame to frame (sub at 0x12D9xx): 0.1 at 30 fps, 0.05 at 60
void AverageShare(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) ctx.xmm[2].f[0] = 0.1f * ConsoleFrames();
}

// the same for 0x3555xx, its share at 30 fps in [esi + 0x1B8], half of it at 60
void TunedShare(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) ctx.xmm[1].f[0] = GF(ctx.esi + 0x1B8) * ConsoleFrames();
}
