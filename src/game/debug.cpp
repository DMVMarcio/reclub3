// The game's own diagnostics, compiled out of the retail build but still called: its fatal error always goes to the
// log, its debug prints with MC3_DEBUG set. And what test runs need to know of it.
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <unordered_map>

#include "common/party.h"
#include "common/sandbox.h"
#include "game/menus.h"
#include "game/net_activities.h"
#include "game/net_cars.h"
#include "game/net_garage.h"
#include "game/net_npcs.h"
#include "input/script.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// .rdata and .data, where format strings are
constexpr uint32_t kStringsStart = 0x4476E0;
constexpr uint32_t kStringsEnd = 0x56DE60;

// what the game is doing, and the name of the movie it plays
constexpr uint32_t kGameState = 0x53F2E4, kMovieName = 0xE8;
constexpr uint32_t kStage = 0x557ED0;  // +4: one of these, 4 while it loads
constexpr uint32_t kMenuStage = 7, kCityStage = 2, kLoadingStage = 4;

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

// The movies before the title, and those on the way to the city, ended as a press of A would for the test runs that
// start from the menu
bool SkipOpening(X86Context&, uint8_t*) {
    if (!script::StartsAtMenu()) return false;
    if (script::Hurries()) return true;
    std::string_view movie = static_cast<const char*>(HostPtr(R32(kGameState) + kMovieName));
    return movie == "rockstar" || movie == "sdlogo" || movie == "mc3intro";
}

// each turn of the game's main loop, for the steps of a test run that wait for the menu or the city
void WatchStage(X86Context& ctx, uint8_t*) {
    uint32_t stage = R32(R32(kStage) + 4);
    const uint32_t screen = menus::InFront();
    script::Screen(screen);
    if (stage == kMenuStage) script::Reached(script::kMenu);
    if (stage == kCityStage) script::Reached(script::kCity);
    net_garage::Tick(ctx, stage, screen);
    net_npcs::Tick(stage, screen);
    net_activities::Tick(ctx, stage, screen);
    net_cars::Tick(ctx, stage);
    sandbox::Tick(ctx, stage);
}
