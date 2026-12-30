#include "input/photo_camera.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "common/free_camera.h"
#include "core/input.h"

namespace photo_camera {

bool Message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    constexpr intptr_t kHeld = 1 << 30;  // the key was down already
    if (msg != WM_KEYDOWN || lp & kHeld) return false;
    if (wp == VK_F7) {
        free_camera::g_photo_cam = !free_camera::g_photo_cam;
        return true;
    }
    if (wp == 'H' && free_camera::g_photo_cam) {
        free_camera::g_hide_hud = !free_camera::g_hide_hud;
        return true;
    }
    return false;
}

void Pad(input::Pad& pad) {
    if (free_camera::g_photo_cam) pad = input::Pad{.connected = pad.connected};
}

}  // namespace photo_camera
