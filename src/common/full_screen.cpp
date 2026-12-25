#include "common/full_screen.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <mutex>

#include "app/app.h"

namespace full_screen {

bool Asked(uint32_t msg, uintptr_t wp, intptr_t lp) {
    constexpr intptr_t kHeld = 1 << 30, kAlt = 1 << 29;
    if (msg == WM_KEYDOWN) return wp == VK_F11 && !(lp & kHeld);
    return msg == WM_SYSKEYDOWN && wp == VK_RETURN && (lp & kAlt) && !(lp & kHeld);
}

bool Echo(uint32_t msg, uintptr_t wp) { return msg == WM_SYSCHAR && wp == VK_RETURN; }

void Toggle() {
    using app::DisplayMode;
    static DisplayMode filled = DisplayMode::Borderless;  // which of the two the player had
    {
        std::lock_guard lock(app::UiLock());
        DisplayMode& mode = app::Get().display_mode;
        if (mode != DisplayMode::Windowed) filled = mode;
        mode = mode == DisplayMode::Windowed ? filled : DisplayMode::Windowed;
        app::Save();
    }
    app::ApplyDisplay();
}

}  // namespace full_screen
