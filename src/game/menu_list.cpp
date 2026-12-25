#include "game/menu_list.h"

#include <algorithm>

#include "common/quick_menus.h"
#include "game/menus.h"
#include "input/pointer.h"

using namespace kernel;

namespace menu_list {

namespace {

constexpr uint32_t kStep = 0x34B300;  // thiscall(): a row on, the way the flags below say
constexpr uint32_t kNext = 0x330, kPrevious = 0x331;
constexpr uint32_t kPace = 0x354, kFastest = 10;      // rows gone without a stop: the slide gets shorter with them
constexpr uint32_t kSounds[] = {0x338, 0x33C};        // of a step, 0 for none
constexpr uint32_t kButtons = 0xE4;                   // what reads the player's buttons for it, 0 for none
constexpr uint32_t kHeld = 0xC4, kHeldBefore = 0xD0;  // of that: a byte a button, now and a frame ago
constexpr uint32_t kUp = 4, kDown = 5;

}  // namespace

uint32_t Selected(uint32_t list) { return R32(list + kSelected + R32(list + kPage) * kPageSize); }

uint32_t RowFlags(uint32_t list, uint32_t row) {
    return R32(R32(list + kRows) + (R32(list + kPage) * R32(list + kRowsAPage) + row) * kRowSize + kRowFlags);
}

bool Settled(uint32_t list) { return R32(list + kMoving) <= kToNext; }

void Select(X86Context& ctx, uint32_t list, uint32_t row) {
    // through the rows between, as screens follow the selection; heard once
    uint32_t sounds[] = {R32(list + kSounds[0]), R32(list + kSounds[1])};
    const bool on = row > Selected(list);
    auto there = [&](uint32_t at) { return on ? at >= row : at <= row; };
    for (uint32_t at = Selected(list); !there(at);) {
        uint32_t next = at + (on ? 1 : -1);
        while (!there(next) && RowFlags(list, next) & kNotSelectable) next += on ? 1 : -1;
        for (int i = 0; i < 2; i++) W32(list + kSounds[i], there(next) ? sounds[i] : 0);
        W32(list + kMoving, kStill);
        W32(list + kPace, kFastest);
        G<uint8_t>(list + (on ? kNext : kPrevious)) = 1;
        menus::ThisCall(ctx, kStep, list, {});
        if (Selected(list) == at) break;
        at = Selected(list);
    }
    for (int i = 0; i < 2; i++) W32(list + kSounds[i], sounds[i]);
}

}  // namespace menu_list

// A list reads the player's buttons: thiscall()
X86_EXTERN_FUNC(__imp__sub_0034BD50);
X86_FUNC(sub_0034BD50) {
    using namespace menu_list;
    const uint32_t list = ctx.ecx, buttons = R32(list + kButtons), moving = R32(list + kMoving);
    W32(0x568294, pointer::g_in_menus);  // the pointer object, see menu_mouse.cpp
    if (quick_menus::g_enabled && buttons && (moving == kToPrevious || moving == kToNext)) {
        auto fresh = [&](uint32_t b) {
            return G<uint8_t>(buttons + kHeld + b) && !G<uint8_t>(buttons + kHeldBefore + b);
        };
        // the slide is over: what follows takes the press. A button that stays down waits for its end, as before
        if (fresh(kUp) || fresh(kDown)) {
            W32(list + kMoving, kStill);
            W32(list + kStepsLeft, 0);
        }
    }
    __imp__sub_0034BD50(ctx, base);
}

// Whether a list stands still, thiscall(): the screens take the player's buttons only then. The row it slides to is
// selected from the start, so it can be picked on the way
X86_EXTERN_FUNC(__imp__sub_003488B0);
X86_FUNC(sub_003488B0) {
    if (quick_menus::g_enabled) return Return(ctx, menu_list::Settled(ctx.ecx), 0);
    __imp__sub_003488B0(ctx, base);
}
