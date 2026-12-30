// Places where the game takes the first player for the one at this computer. In a network game that is the host: a
// guest would open the map of somebody else's car, or crash on the controller that one does not have. The player here
// takes the first place while the game looks, and keeps its own.
#include "game/net_first_player.h"

using namespace net_session;

// The large map opens and closes: thiscall()
X86_EXTERN_FUNC(__imp__sub_00154550);
X86_FUNC(sub_00154550) {
    FirstPlayer here;
    __imp__sub_00154550(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_001545C0);
X86_FUNC(sub_001545C0) {
    FirstPlayer here;
    __imp__sub_001545C0(ctx, base);
}

// Its frame, which moves it by the player's controller: thiscall()
X86_EXTERN_FUNC(__imp__sub_000B2D80);
X86_FUNC(sub_000B2D80) {
    FirstPlayer here;
    __imp__sub_000B2D80(ctx, base);
}

// The music's frame: thiscall(). With the career's rules it asks the first player at 0x1D2C8, whom a city that is
// still loading after the garage does not have yet.
X86_EXTERN_FUNC(__imp__sub_0001D190);
X86_FUNC(sub_0001D190) {
    const uint32_t rules = R32(kGameRules);
    if (rules == 2 && !Player(0)) {
        W32(kGameRules, 1);
        __imp__sub_0001D190(ctx, base);
        W32(kGameRules, rules);
        return;
    }
    FirstPlayer here;
    __imp__sub_0001D190(ctx, base);
}

// A controller's frame: thiscall(), with none for the players of other computers
X86_EXTERN_FUNC(__imp__sub_002CAAD0);
X86_FUNC(sub_002CAAD0) {
    if (!ctx.ecx) return Return(ctx, 0, 0);
    __imp__sub_002CAAD0(ctx, base);
}

// The career's city, each frame: thiscall(). It looks at 0x1D9350 which race or rival the first player is near
X86_EXTERN_FUNC(__imp__sub_001D9330);
X86_FUNC(sub_001D9330) {
    FirstPlayer here;
    __imp__sub_001D9330(ctx, base);
}

// What the career's events do each frame and what they draw: thiscall() each, on the list of them
X86_EXTERN_FUNC(__imp__sub_00279310);
X86_FUNC(sub_00279310) {
    FirstPlayer here;
    __imp__sub_00279310(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_00279340);
X86_FUNC(sub_00279340) {
    FirstPlayer here;
    __imp__sub_00279340(ctx, base);
}

// The career's notices, such as of new races: thiscall(text, more), on the first player's display
X86_EXTERN_FUNC(__imp__sub_001D6430);
X86_FUNC(sub_001D6430) {
    FirstPlayer here;
    __imp__sub_001D6430(ctx, base);
}

// The city calls off a race that the player has driven away from: thiscall(event)
X86_EXTERN_FUNC(__imp__sub_001D8260);
X86_FUNC(sub_001D8260) {
    FirstPlayer here;
    __imp__sub_001D8260(ctx, base);
}
