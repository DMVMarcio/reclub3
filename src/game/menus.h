#pragma once
#include "xdk/hle.h"

// The game's menus, as the overrides that change them need them.
namespace menus {

using namespace kernel;

// [[kMenus] + 0xC] holds the screen stack, each screen and the list they all fill
constexpr uint32_t kMenus = 0x50F148;
constexpr uint32_t kScreenStack = 0x0C;
constexpr uint32_t kScreenId = 0xD8;        // on the screen stack, the one in front
constexpr uint32_t kOpenScreen = 0x163830;  // thiscall(screen id) on the screen stack
constexpr uint32_t kControllerScreenId = 0xC, kTitleScreen = 0x29, kCityMap = 0x31;

constexpr uint32_t kFlags = 0x44, kVisible = 1;  // of a screen

constexpr uint32_t kFlash = 0x50F15C;      // the front end's pictures and camera
constexpr uint32_t kGameState = 0x557ED0;  // [[kGameState] + 4]
constexpr uint32_t kFrontEnd = 7, kGarage = 5, kRace = 2;

inline uint32_t All() { return R32(R32(kMenus) + 0xC); }
inline bool Visible(uint32_t screen) { return R32(screen + kFlags) & kVisible; }
inline bool InFrontEnd() { return R32(R32(kGameState) + 4) == kFrontEnd; }

// the menu in front, 0 for none: over a race the stack is only shown while a menu is, the game's state stays the same
inline uint32_t InFront() {
    uint32_t menus = R32(kMenus), all = menus ? R32(menus + 0xC) : 0, stack = all ? R32(all + kScreenStack) : 0;
    return stack && Visible(stack) ? R32(stack + kScreenId) : 0;
}

inline bool InGarage() {
    if (!g_base) return false;
    uint32_t game = R32(kGameState);
    return game && R32(game + 4) == kGarage;
}

inline bool InRace() {
    if (!g_base) return false;
    uint32_t game = R32(kGameState);
    return game && R32(game + 4) == kRace;
}

// whether the player is in the game's menus or its garage
inline bool Open() { return InGarage() || (R32(kGameState) && InFrontEnd()) || InFront(); }

inline uint32_t ThisCall(X86Context& ctx, uint32_t fn, uint32_t self, std::initializer_list<uint32_t> args) {
    uint32_t ecx = ctx.ecx;
    ctx.ecx = self;
    uint32_t result = CallGuest(ctx, fn, args);
    ctx.ecx = ecx;
    return result;
}

}  // namespace menus
