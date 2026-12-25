// The game's language. The disc has five, but the game keeps to English on a console with American video and loads the
// other texts on a European one alone. So another language makes this console European, at 60 Hz like the American.
#include "common/language.h"

#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kPalI = 3;      // XC_VIDEO_STANDARD_PAL_I
constexpr uint32_t kPal60 = 0x40;  // XC_VIDEO_FLAGS_PAL_60Hz: without it the game steps at 50 Hz

bool European() { return language::Console() != language::English; }

}  // namespace

// XGetVideoStandard, stdcall()
X86_EXTERN_FUNC(__imp__sub_003262C9);
X86_FUNC(sub_003262C9) {
    __imp__sub_003262C9(ctx, base);
    if (European()) ctx.eax = kPalI;
}

// XGetVideoFlags, stdcall()
X86_EXTERN_FUNC(__imp__sub_003262F2);
X86_FUNC(sub_003262F2) {
    __imp__sub_003262F2(ctx, base);
    if (European()) ctx.eax |= kPal60;
}
