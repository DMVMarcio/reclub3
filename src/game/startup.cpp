// What the port prepares when the game itself starts: its disc can be read by now, and nothing is drawn yet. And the
// first screen it shows, with the logo and the legal text
#include "game/menu_wall.h"
#include "menu/game_font.h"
#include "menu/overlay.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// of the legal screen's movie: its player, of which the file's header, and there the frames a second in 8.8 fixed point
constexpr uint32_t kPlayer = 8, kHeader = 4, kRate = 0x28;
constexpr float kTurn = 1 / 30.0f;  // how far each turn of the thread moves the movie, in seconds
// the movie's script fades it in by 4 percent a frame, from its fourth one; and one more to draw it whole
constexpr float kFadeFrames = 3 + 100 / 4 + 1;

}  // namespace

// the whole game, cdecl(), called by its main
X86_EXTERN_FUNC(__imp__sub_001A1950);
X86_FUNC(sub_001A1950) {
    overlay::LoadFonts();  // before the other adds its own and makes the texture
    game_font::Load();
    menu_wall::LoadTexture();
    __imp__sub_001A1950(ctx, base);
}

// In the legal screen's thread, each turn: al is set once the game has loaded what it needs, and the movie is told to
// leave, at which its script stops fading in. The console took long enough to load for the fade to end; here it stayed
// at 70 percent, with the text showing through the logo and through the black bands above and below.
void LegalScreenLoaded(X86Context& ctx, uint8_t*) {
    static uint32_t shown = 0, turns = 0;
    uint32_t movie = ctx.ecx;
    if (!movie) return;
    if (movie != shown) turns = 0;
    shown = movie;
    turns++;
    uint32_t player = R32(movie + kPlayer), header = player ? R32(player + kHeader) : 0;
    if (!header) return;
    float frames = float(turns) * kTurn * float(G<uint16_t>(header + kRate)) / 256.0f;
    if (frames < kFadeFrames) ctx.eax &= ~0xFFu;
}
