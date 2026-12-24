// The game's controller screen, a list of ready-made layouts and of what each button does. The port's controls screen
// opens over it, and leaves it in view when the player asks for those layouts.
#include "game/controls_menu.h"

#include "game/menu_wall.h"
#include "game/menus.h"
#include "menu/controls_screen.h"

using namespace kernel;

namespace {

// what the buttons do: per map, an array of {device, key} by action
constexpr uint32_t kMaps = 0x558848, kMapSize = 0x140, kMapCount = 8;
constexpr uint32_t kPlayer = 0x2693D0;                            // cdecl(player): its map's number at + 0x18
constexpr uint32_t kActions = 0x4731B8, kActionCount = 0x4732F8;  // {action, its name's key}
constexpr uint32_t kHiddenAction = 0x190010;                      // cdecl(action): al, left out of the game's own list
constexpr uint32_t kSteerUpDown = 1;                              // the list leaves this one out by itself
constexpr uint32_t kFindString = 0xEA750, kStrings = 0x507E08;

constexpr uint32_t kCameraFor = 0x1634F0;  // thiscall(screen id) on the screen stack: the camera flies to its place

struct Key {
    uint32_t device, key;
    const char* controls[2];
};
// the devices are the game's: 6 buttons by PlayStation masks, 8 triggers, 9 sticks
const Key kKeys[] = {
    {6, 0x0001, {"white"}},
    {6, 0x0002, {"black"}},
    {6, 0x0004, {"left_trigger"}},
    {6, 0x0008, {"right_trigger"}},
    {6, 0x0010, {"y"}},
    {6, 0x0020, {"b"}},
    {6, 0x0040, {"a"}},
    {6, 0x0080, {"x"}},
    {6, 0x0100, {"back"}},
    {6, 0x0200, {"left_thumb"}},
    {6, 0x0400, {"right_thumb"}},
    {6, 0x0800, {"start"}},
    {6, 0x1000, {"dpad_up"}},
    {6, 0x2000, {"dpad_right"}},
    {6, 0x4000, {"dpad_down"}},
    {6, 0x8000, {"dpad_left"}},
    {8, 8, {"left_trigger"}},
    {8, 9, {"right_trigger"}},
    {9, 0, {"left_stick_left", "left_stick_right"}},
    {9, 1, {"left_stick_up", "left_stick_down"}},
    {9, 2, {"right_stick_left", "right_stick_right"}},
    {9, 3, {"right_stick_up", "right_stick_down"}},
    {9, 4, {"left_stick_up"}},
    {9, 5, {"left_stick_down"}},
    {9, 6, {"left_stick_left"}},
    {9, 7, {"left_stick_right"}},
    {9, 8, {"right_stick_up"}},
    {9, 9, {"right_stick_down"}},
    {9, 10, {"right_stick_left"}},
    {9, 11, {"right_stick_right"}},
    {9, 12, {"dpad_left", "dpad_right"}},
    {9, 13, {"dpad_up", "dpad_down"}},
};

controls_screen::Actions ReadActions(X86Context& ctx) {
    controls_screen::Actions out;
    uint32_t map = R32(CallGuest(ctx, kPlayer, {0}) + 0x18);
    if (map >= kMapCount) return out;
    for (uint32_t i = 0; i < R32(kActionCount); i++) {
        uint32_t action = R32(kActions + i * 8), name = R32(kActions + i * 8 + 4);
        if (action == kSteerUpDown || (CallGuest(ctx, kHiddenAction, {action}) & 0xFF)) continue;
        uint32_t at = kMaps + map * kMapSize + action * 8;
        for (const Key& k : kKeys) {
            if (k.device != R32(at) || k.key != R32(at + 4)) continue;
            uint32_t entry = menus::ThisCall(ctx, kFindString, kStrings, {name});
            if (!entry || !R32(entry + 8)) continue;
            for (const char* control : k.controls)
                if (control) {
                    std::u16string& text = out[controls::Index(control)];
                    text += (text.empty() ? u"" : u", ") +
                            std::u16string(static_cast<const char16_t*>(HostPtr(R32(entry + 8))));
                }
        }
    }
    return out;
}

uint32_t ScreenStack() { return R32(menus::All() + menus::kScreenStack); }

bool g_opening = false, g_visible = false;
bool g_moved = false;  // the camera is where our screen needs it

}  // namespace

namespace controls_menu {

void Open(X86Context& ctx) {
    g_opening = true;
    menus::ThisCall(ctx, menus::kOpenScreen, ScreenStack(), {menus::kControllerScreenId});
}

bool InView() { return g_opening || g_visible; }

}  // namespace controls_menu

// the controller screen each frame, thiscall(), in view or not
X86_EXTERN_FUNC(__imp__sub_00191CD0);
X86_FUNC(sub_00191CD0) {
    bool visible = menus::Visible(ctx.ecx);
    if (visible && !g_visible) {
        g_opening = false;
        g_moved = menus::InFrontEnd();
        using controls_screen::Place;
        controls_screen::Open(ReadActions(ctx), g_moved ? Place::Wall : Place::Window);
        if (g_moved) menu_wall::MoveCloser(ctx);
    } else if (!visible && g_visible) {
        controls_screen::Leave();
        g_moved = false;
    } else if (visible && g_moved && !controls_screen::Covers()) {
        // the player asked for the list
        menus::ThisCall(ctx, kCameraFor, ScreenStack(), {menus::kControllerScreenId});
        g_moved = false;
    }
    g_visible = visible;
    __imp__sub_00191CD0(ctx, base);
}
