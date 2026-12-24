// The game's own diagnostics, compiled out of the retail build but still called: its fatal error always goes to the
// log, its debug prints with MC3_DEBUG set.
#include <cstdlib>
#include <mutex>
#include <unordered_map>

#include "xdk/hle.h"

using namespace kernel;

namespace {

// .rdata and .data, where format strings are
constexpr uint32_t kStringsStart = 0x4476E0;
constexpr uint32_t kStringsEnd = 0x56DE60;

bool IsFormat(uint32_t va) {
    if (va < kStringsStart || va >= kStringsEnd) return false;
    for (uint32_t i = 0; i < 4; i++) {
        uint8_t c = G<uint8_t>(va + i);
        if (!c) return i >= 3;
        if (c != '\n' && c != '\t' && (c < 0x20 || c > 0x7E)) return false;
    }
    return true;
}

// some prints run every frame: each format is logged this often, then left out
constexpr uint32_t kRepeats = 20;
bool Fresh(uint32_t format) {
    static std::mutex lock;
    static std::unordered_map<uint32_t, uint32_t> seen;
    std::lock_guard guard(lock);
    return seen[format]++ < kRepeats;
}

}  // namespace

// fatal error, cdecl(format, ...), never returns: exits the title
X86_EXTERN_FUNC(__imp__sub_00019070);
X86_FUNC(sub_00019070) {
    LOGE("game: fatal: %s", FormatGuest(ctx, R32(ctx.esp + 4), ctx.esp + 8).c_str());
    logx::Flush();
    __imp__sub_00019070(ctx, base);
}

// an empty function, a bare ret: the debug print's callers share it with every other empty one of the game, so only
// calls that carry a format string are printed
X86_FUNC(sub_001E2D40) {
    static const bool on = std::getenv("MC3_DEBUG") != nullptr;
    if (on && IsFormat(R32(ctx.esp + 4)) && Fresh(R32(ctx.esp + 4)))
        LOGR("game: %s", FormatGuest(ctx, R32(ctx.esp + 4), ctx.esp + 8).c_str());
    ctx.esp += 4;  // ret
}
