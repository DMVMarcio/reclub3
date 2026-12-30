// Places where the game takes the first player for the one at this computer. In a network game that is the host: a
// guest would open the map of somebody else's car, or crash on the controller that one does not have. The player here
// takes the first place while the game looks, and keeps its own.
#include "game/net_first_player.h"

#include <algorithm>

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

// The local player's special move, as it throws the traffic aside: thiscall(seconds) on the traffic manager
X86_EXTERN_FUNC(__imp__sub_0006AFC0);
X86_FUNC(sub_0006AFC0) {
    FirstPlayer here;
    __imp__sub_0006AFC0(ctx, base);
}

namespace {

constexpr uint32_t kThroughGetPlayer = 0x2BF580;  // where 0x2BF570 has 0x2BD910 come back to

// Where the game goes on with player 0 without asking whether there is one: the places these calls come back to. The
// host may have gone back to the menus while the others drive on.
constexpr uint32_t kSureOfFirst[] = {
    0x1D2DA,  0x1EC46,  0x1F205,  0x2C0CF,  0x2C0E3,  0x2DC59,  0x2DC66,  0x2DC73,  0x34382,  0x6AFD2,  0xB2DC3,
    0xFF4E6,  0xFF999,  0x13306D, 0x133576, 0x133586, 0x1339A6, 0x133ECD, 0x134604, 0x13461B, 0x1346D1, 0x1346E8,
    0x134DAD, 0x134DC4, 0x134F4D, 0x134F76, 0x135220, 0x135255, 0x135305, 0x135323, 0x13558A, 0x1355A8, 0x154593,
    0x158BE4, 0x159608, 0x15A1F6, 0x15A963, 0x1A179D, 0x1D643C, 0x1D7769, 0x1D77A7, 0x1D826B, 0x1D87DC, 0x1D8946,
    0x1D955F, 0x1D9620, 0x1EB3FE, 0x1F0D29, 0x225F61, 0x264181, 0x264275, 0x2666B2, 0x2C0D12, 0x2C84EB, 0x364E77,
};

// Asked for the first player, who is not there: the one at this computer is as good
uint32_t InPlaceOfFirst(uint32_t index, uint32_t found, uint32_t back) {
    if (found || index || back == kThroughGetPlayer || !Online()) return found;
    return std::ranges::binary_search(kSureOfFirst, back) ? LocalPlayer() : 0;
}

}  // namespace

// A player by its number: cdecl(index), and thiscall(index) on the list of them
X86_EXTERN_FUNC(__imp__sub_002BF570);
X86_FUNC(sub_002BF570) {
    const uint32_t back = R32(ctx.esp), index = R32(ctx.esp + 4);
    __imp__sub_002BF570(ctx, base);
    ctx.eax = InPlaceOfFirst(index, ctx.eax, back);
}
X86_EXTERN_FUNC(__imp__sub_002BD910);
X86_FUNC(sub_002BD910) {
    const uint32_t back = R32(ctx.esp), index = R32(ctx.esp + 4);
    __imp__sub_002BD910(ctx, base);
    ctx.eax = InPlaceOfFirst(index, ctx.eax, back);
}
