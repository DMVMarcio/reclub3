// The player of the game's Flash movies keeps the movie at work in globals (0x501410 to 0x5014D8), which each of its
// entry points sets and clears again. A loading screen plays its movie on a thread of its own while the game prepares
// others: the console's one processor seldom switched between them there, here they run at once, and one cleared what
// the other was using.
#include <chrono>
#include <mutex>

#include "common/frame_rate.h"
#include "xdk/hle.h"

namespace {

std::recursive_timed_mutex g_player;

// A movie may call the game, which may wait for the other thread: after this long it goes on without the lock.
constexpr std::chrono::milliseconds kPatience{250};

}  // namespace

#define ONE_AT_A_TIME(name)                                                     \
    X86_EXTERN_FUNC(__imp__sub_##name);                                         \
    X86_FUNC(sub_##name) {                                                      \
        std::unique_lock<std::recursive_timed_mutex> lock(g_player, kPatience); \
        __imp__sub_##name(ctx, base);                                           \
    }
ONE_AT_A_TIME(00064060)  // runs a script
ONE_AT_A_TIME(000640D0)  // sets a variable
ONE_AT_A_TIME(000641C0)  // calls a function
ONE_AT_A_TIME(00064670)  // moves it on
ONE_AT_A_TIME(00064940)  // gives it the input
ONE_AT_A_TIME(00064BA0)  // draws it

// starts a movie, thiscall(data, and the sizes of its lists): its time comes first in it
X86_EXTERN_FUNC(__imp__sub_00064550);
X86_FUNC(sub_00064550) {
    std::unique_lock<std::recursive_timed_mutex> lock(g_player, kPatience);
    const uint32_t movie = ctx.ecx;
    __imp__sub_00064550(ctx, base);
    kernel::G<float>(movie) = frame_rate::MovieLead();
}
