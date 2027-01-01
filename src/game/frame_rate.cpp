// The frame rate follows MAX FRAME RATE. The game advances a fixed step per frame, 1/60 s in menus and 1/30 s in play,
// but always asks for 30 frames a second, so its menus run at half speed. Here the step is the frame's real length.
// The engine was built for 30 and 60 fps: what it counts in frames is scaled at the hooks below.
#include "common/frame_rate.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>

#include "app/app.h"
#include "core/log.h"
#include "game/frame_between.h"
#include "game/net_start.h"
#include "game/replay.h"
#include "input/script.h"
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

// A test run on its way to the city: true while it hurries. The settings that hold the frames back wait until it is there
bool Hurry() {
    static app::Settings kept = app::Get();
    static bool was = false;
    const bool now = script::Hurries();
    app::Settings& s = app::Get();
    if (now && !was) kept = s;
    if (now) s.fps_cap = 0, s.vsync = false;
    if (was && !now) s.fps_cap = kept.fps_cap, s.vsync = kept.vsync;
    return was = now;
}

// frames in a console frame, at least one
uint32_t FramesPerConsoleFrame() { return std::max(uint32_t(std::lround(1 / frame_rate::ConsoleFrames())), 1u); }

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

// The menus' camera flies from wall to wall along an animation, which the game shows a whole frame of at a time
constexpr uint32_t kFlown = 0x50F160, kFlight = 0x50F168;  // seconds, of all
constexpr uint32_t kFlightFrame = 0x15A885;                // returns there from asking for a frame of it
constexpr uint32_t kFrames = 0x4, kInSeconds = 0x8;        // of an animation: 16 bits each, the second's bit 12
constexpr uint32_t kFrameAt = 0x220480;                    // thiscall(out, seconds)

}  // namespace

float frame_rate::ConsoleFrames() { return g_console ? 1 : float(GF(kFixedStep) / kConsoleStep); }

// The game moves a new movie on by one step and then writes its variables: the console's step was long enough for the
// movie's first frame, which sets them to samples. With shorter steps that frame came later and the samples stayed, as
// the garage's $123,456,789. Half a step is left over, for steps are not all of one length.
float frame_rate::MovieLead() { return g_console ? 0 : std::max(g_console_step - 0.5f * float(GF(kFixedStep)), 0.0f); }

// the game's clock, once a frame
X86_EXTERN_FUNC(__imp__sub_0020B6F0);
X86_FUNC(sub_0020B6F0) {
    frame_between::GameFrame();
    static Stepper stepper;
    static bool was_console = frame_rate::g_console;
    float step = stepper.Next();
    if (Hurry()) step = float(kConsoleStep);
    script::Frame(step);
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
    // never longer than the console's, whose physics this is
    if (frame_rate::g_pace != 1) G<float>(kFixedStep) = std::min(step * frame_rate::g_pace, float(kConsoleStep));
    if (net_start::Waiting()) G<float>(kFixedStep) = 0.0f;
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
    Hurry();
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
    if (!frame_rate::g_console) ctx.xmm[2].f[0] = 0.1f * frame_rate::ConsoleFrames();
}

// the same for 0x3555xx, its share at 30 fps in [esi + 0x1B8], half of it at 60
void TunedShare(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) ctx.xmm[1].f[0] = GF(ctx.esi + 0x1B8) * frame_rate::ConsoleFrames();
}

// Seconds flown, to which the game has just added 0.033: twice as fast at 60 fps
void FlyOn(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) ctx.xmm[1].f[0] = GF(kFlown) + GF(kFixedStep);
}

// a frame of an animation: thiscall(out, index). The flight's is taken between two, for the rate it is seen at
X86_EXTERN_FUNC(__imp__sub_00220EA0);
X86_FUNC(sub_00220EA0) {
    uint32_t animation = ctx.ecx, out = R32(ctx.esp + 4);
    if (frame_rate::g_console || R32(ctx.esp) != kFlightFrame || !(R32(animation + kInSeconds) & 1u << 12))
        return __imp__sub_00220EA0(ctx, base);
    float last = float(G<uint16_t>(animation + kFrames) - 1), at = GF(kFlown) / GF(kFlight) * (last + 1);
    float seconds = std::clamp(at, 0.0f, last) * float(kConsoleStep);
    CallGuest(ctx, kFrameAt, {out, std::bit_cast<uint32_t>(seconds)});
    Return(ctx, ctx.eax, 2);
}

// The music gets quieter by 0.033 a frame. The one other caller waits 30 ms between two in a loop of its own
void QuietMusic(X86Context& ctx, uint8_t*) {
    constexpr uint32_t kVolume = 0x8, kFromLoop = 0x23B6E;
    if (!frame_rate::g_console && R32(ctx.esp + 8) != kFromLoop)
        ctx.xmm[0].f[0] = GF(ctx.esi + kVolume) - GF(kFixedStep);
}

// A car's timer (+0x148) goes on by the console's frame, twice each time, next to one that goes on by the frame's length
void TimerStep(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) G<float>(ctx.esp) = GF(kFixedStep);
}
void TimerAgain(X86Context& ctx, uint8_t*) {
    if (!frame_rate::g_console) ctx.xmm[0].f[0] = GF(ctx.esi + 0x148) + GF(kFixedStep);
}
