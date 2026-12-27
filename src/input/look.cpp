#include "input/look.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "app/panel.h"
#include "input/pointer.h"
#include "core/input.h"

namespace look {

namespace {

constexpr int kPorts = 4;
std::array<Turn, kPorts> g_sticks;

std::atomic<int> g_right = 0, g_down = 0;  // the mouse's counts not taken yet
std::atomic<uint64_t> g_wanted = 0;        // when the pointer was last asked for, by GetTickCount64
constexpr uint64_t kKept = 250;            // ms it stays held after that
constexpr uint32_t kCheckEach = 50;        // ms
constexpr uintptr_t kTimer = 0x4C4F4F4B;   // apart from the host's and ImGui's

bool g_held = false;  // the window's thread

// the mouse's own movement, which goes on where the pointer stops. Windows sends it to the window in front only
void Listen(HWND window, bool on) {
    RAWINPUTDEVICE mouse{.usUsagePage = 1, .usUsage = 2, .dwFlags = 0, .hwndTarget = window};  // generic, mouse
    if (!on) {
        mouse.dwFlags = RIDEV_REMOVE;
        mouse.hwndTarget = nullptr;
    }
    RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
}

void Hold(HWND window, bool on) {
    if (on) {
        // again each time: Windows forgets it at a change of window, and the window may have moved
        RECT inside;
        GetClientRect(window, &inside);
        MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&inside), 2);
        ClipCursor(&inside);
    }
    if (on == g_held) return;
    g_held = on;
    Listen(window, on);
    if (!on) ClipCursor(nullptr);
    g_right = g_down = 0;
}

void Check(HWND window) {
    bool wanted = GetTickCount64() - g_wanted < kKept && GetForegroundWindow() == window && !app::panel::IsOpen() &&
                  !pointer::PanelOpen();
    if (wanted && !g_held) {
        // a press on the window's frame moves it: wait until the pointer is over the picture
        POINT at;
        RECT inside;
        wanted = GetCursorPos(&at) && ScreenToClient(window, &at) && GetClientRect(window, &inside) &&
                 PtInRect(&inside, at) && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000);
    }
    if (wanted || g_held) Hold(window, wanted);
}

}  // namespace

void Seen(int port, const input::Pad& pad) {
    if (port < 0 || port >= kPorts) return;
    constexpr float kRest = 0.22f;
    float x = float(pad.rx) / 32767, y = float(pad.ry) / 32767, push = std::min(std::hypot(x, y), 1.0f);
    Turn& out = g_sticks[size_t(port)];
    if (push <= kRest) {
        out = {};
        return;
    }
    // fine near the middle, as a camera is aimed, and whole at the edge
    float amount = (push - kRest) / (1 - kRest);
    amount *= (1 + amount) / 2;
    out = {x / push * amount, y / push * amount};
}

Turn Stick(int port) { return port >= 0 && port < kPorts ? g_sticks[size_t(port)] : Turn{}; }

Turn TakeMouse() { return {float(g_right.exchange(0)), -float(g_down.exchange(0))}; }

void HoldPointer() { g_wanted = GetTickCount64(); }

void Move(float right, float up) {
    g_right += int(right);
    g_down -= int(up);
}

void Start(void* window) { SetTimer(static_cast<HWND>(window), kTimer, kCheckEach, nullptr); }

void Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp) {
    HWND own = static_cast<HWND>(window);
    if (msg == WM_TIMER && wp == kTimer) Check(own);
    if ((msg == WM_KILLFOCUS || msg == WM_DESTROY) && g_held) Hold(own, false);
    if (msg != WM_INPUT || !g_held) return;
    RAWINPUT data;
    UINT size = sizeof(data);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &data, &size, sizeof(RAWINPUTHEADER)) == UINT(-1))
        return;
    if (data.header.dwType != RIM_TYPEMOUSE || data.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) return;
    g_right += data.data.mouse.lLastX;
    g_down += data.data.mouse.lLastY;
}

}  // namespace look
