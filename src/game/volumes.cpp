#include "game/volumes.h"

#include <bit>
#include <cmath>
#include <utility>

#include "app/app.h"
#include "common/volume.h"
#include "game/menus.h"

using namespace kernel;
using menus::ThisCall;

namespace {

constexpr uint32_t kPlayerSettings = 0x53F308;  // of the save in use
constexpr uint32_t kVolumes = 0x53F5DC;         // float[4] of them, 0 to 1: effects, voices, music, the player's car
constexpr uint32_t kSetVolume = 0x26C1F0;       // thiscall(which, volume) on them: rounds it to tenths
constexpr uint32_t kMixer = 0x5364B4;           // +4: it runs
constexpr uint32_t kUseVolumes = 0x60040;       // thiscall() on it: gives them to the sounds that play

uint32_t PercentOf(uint32_t which) {
    const float volume = G<float>(kVolumes + which * 4);
    return volume >= 0 && volume <= 1 ? uint32_t(std::lround(volume * 10)) * volume::kOwnStep : 100;
}

}  // namespace

// Called by the four rows of Audio Options, and below
X86_EXTERN_FUNC(__imp__sub_0026C1F0);
X86_FUNC(sub_0026C1F0) {
    const uint32_t which = R32(ctx.esp + 4);
    __imp__sub_0026C1F0(ctx, base);
    if (which >= volume::kOwn) return;
    const uint32_t percent = PercentOf(which);
    if (std::exchange(volume::g_own[which], percent) != percent) app::Save();
}

namespace volumes {

void Tick(X86Context& ctx) {
    const uint32_t mixer = R32(kMixer);
    if (!mixer || !G<uint8_t>(mixer + 4)) return;
    bool changed = false;
    for (uint32_t i = 0; i < volume::kOwn; i++) {
        const uint32_t wanted = volume::g_own[i];
        // a save that was loaded brought its own, or a slider moved
        if (wanted <= 100 && wanted / volume::kOwnStep * volume::kOwnStep != PercentOf(i)) {
            ThisCall(ctx, kSetVolume, kPlayerSettings, {i, std::bit_cast<uint32_t>(float(wanted) / 100)});
            changed = true;
        }
        volume::g_heard[i] = PercentOf(i);
    }
    if (changed) ThisCall(ctx, kUseVolumes, mixer, {});
}

}  // namespace volumes
