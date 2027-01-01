// What the port prepares when the game itself starts: its disc can be read by now, and nothing is drawn yet. And the
// first screen it shows, with the logo and the legal text
#include <atomic>

#include "common/mods.h"
#include "core/log.h"
#include "game/menu_wall.h"
#include "input/script.h"
#include "kernel/memory.h"
#include "menu/fonts.h"
#include "menu/game_font.h"
#include "menu/overlay.h"
#include "menu/panel/game_panel.h"
#include "modding/runtime.h"
#include "modding/screen.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// of the legal screen's movie: its player, of which the file's header, and there the frames a second in 8.8 fixed point
constexpr uint32_t kPlayer = 8, kHeader = 4, kRate = 0x28;
constexpr float kTurn = 1 / 30.0f;  // how far each turn of the thread moves the movie, in seconds
// the movie's script fades it in by 4 percent a frame, from its fourth one; and one more to draw it whole
constexpr float kFadeFrames = 3 + 100 / 4 + 1;

std::atomic<uint32_t> g_turns = 0;  // of the thread, for the screen it shows

}  // namespace

// Main game heap init, cdecl(name, heap_mb, a, b, c).
// Retail MC3 hardcodes 47 MB (0x2F at 0x12503) for the 64 MB Xbox. On Career return-to-menu transitions (when city
// usage nears ~42.3 MB), LoadHeap (0x1BC17) carves 800 KB off the top right before 0x22915 reloads mcstrings_x.strtbl (4.16 MB), overflowing
// 46.2 MB -> FATAL: Heap overrun -> infinite spin loop (0x1A2924) on a black screen. Expand to 64 MB on 128 MB RAM.
X86_EXTERN_FUNC(__imp__sub_002698C0);
X86_FUNC(sub_002698C0) {
    if (R32(ctx.esp + 8) == 0x2Fu && mem::kPhysicalSize >= (128u << 20)) {
        W32(ctx.esp + 8, 0x40u);
        LOGI("startup: expanded main game heap from 47 MB to 64 MB (physical pool %u MB)", mem::kPhysicalSize >> 20);
    }
    __imp__sub_002698C0(ctx, base);
}

// the whole game, cdecl(), called by its main
X86_EXTERN_FUNC(__imp__sub_001A1950);
X86_FUNC(sub_001A1950) {
    mods::JoinTexts();
    overlay::LoadFonts();  // before the other adds its own and makes the texture
    if (modding::Any()) modding::screen::LoadFont(fonts::SemiBold());
    game_panel::LoadFonts();
    game_font::Load();
    menu_wall::LoadTexture();
    __imp__sub_001A1950(ctx, base);
}

// The legal screen and the loading ones are put together, thiscall(?, kind, ?) before their thread sees the movie. The
// legal one comes back when nobody presses Start for a while, its movie most often at the same place in memory
X86_EXTERN_FUNC(__imp__sub_0001ADD0);
X86_FUNC(sub_0001ADD0) {
    g_turns = 0;
    __imp__sub_0001ADD0(ctx, base);
}

// In that thread, each turn: al is set once the game has loaded what it needs, and the movie is told to leave, at which
// its script stops fading in. The console took long enough to load for the fade to end; here the legal screen stayed at
// 70 percent, with the text showing through the logo and through the black bands above and below.
bool LegalScreenLoaded(X86Context& ctx, uint8_t*) {
    uint32_t movie = ctx.ecx;
    if (!movie) return false;
    if (script::Hurries() && (ctx.eax & 0xFF)) return true;  // out at once
    uint32_t turns = ++g_turns;
    uint32_t player = R32(movie + kPlayer), header = player ? R32(player + kHeader) : 0;
    if (!header) return false;
    float frames = float(turns) * kTurn * float(G<uint16_t>(header + kRate)) / 256.0f;
    if (frames < kFadeFrames) ctx.eax &= ~0xFFu;
    return false;
}
