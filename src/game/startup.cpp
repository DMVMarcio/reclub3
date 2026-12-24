// What the port prepares when the game itself starts: its disc can be read by now, and nothing is drawn yet
#include "game/menu_wall.h"
#include "menu/game_font.h"
#include "xdk/hle.h"

// the whole game, cdecl(), called by its main
X86_EXTERN_FUNC(__imp__sub_001A1950);
X86_FUNC(sub_001A1950) {
    game_font::Load();
    menu_wall::LoadTexture();
    __imp__sub_001A1950(ctx, base);
}
