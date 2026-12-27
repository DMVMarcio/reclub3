// What the port prepares when the game itself starts: its disc can be read by now, and nothing is drawn yet. And the
// first screen it shows, with the logo and the legal text
#include <atomic>

#include "game/menu_wall.h"
#include "input/script.h"
#include "menu/game_font.h"
#include "menu/overlay.h"
#include "menu/party_panel.h"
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

// the whole game, cdecl(), called by its main
X86_EXTERN_FUNC(__imp__sub_001A1950);
X86_FUNC(sub_001A1950) {
    overlay::LoadFonts();  // before the other adds its own and makes the texture
    party_panel::LoadFonts();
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
