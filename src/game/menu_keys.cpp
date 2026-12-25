#include "game/menu_keys.h"

#include "game/menus.h"
#include "menu/controls_screen.h"

namespace menu_keys {

keyboard::Place Where() {
    if (controls_screen::Covers()) return keyboard::Place::Menu;
    // the front end without a menu is its movies, which any place may leave with Start
    uint32_t screen = menus::Open() ? menus::InFront() : 0;
    if (screen == menus::kTitleScreen) return keyboard::Place::Title;
    return screen || menus::InGarage() ? keyboard::Place::Menu : keyboard::Place::Driving;
}

}  // namespace menu_keys
