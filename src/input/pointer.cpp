#include "input/pointer.h"

#include <atomic>
#include <mutex>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include "app/app.h"
#include "app/panel.h"

namespace pointer {

namespace {

std::mutex g_lock;
News g_news;
int g_turned = 0;                     // the wheel's way short of a notch
std::atomic<uint64_t> g_claimed = 0;  // GetTickCount64
constexpr uint64_t kKept = 250;       // ms
std::atomic<bool> g_driving = false;
std::atomic<bool> g_panel_open = false;
constexpr UINT kRefreshCursor = WM_APP + 0x40;

void ApplyCursor(HWND window) {
    const bool hide = g_driving.load(std::memory_order_relaxed) && GetForegroundWindow() == window &&
                      !app::panel::IsOpen() && !g_panel_open.load(std::memory_order_relaxed);
    SetCursor(hide ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
}

}  // namespace

News Take() {
    std::lock_guard lock(g_lock);
    News news = g_news;
    g_news = {.x = news.x, .y = news.y};
    return news;
}

void Claim() { g_claimed = GetTickCount64(); }
bool Claimed() { return GetTickCount64() - g_claimed < kKept; }

void SetDriving(bool driving) {
    if (g_driving.exchange(driving, std::memory_order_relaxed) != driving)
        PostMessageW(static_cast<HWND>(app::Window()), kRefreshCursor, 0, 0);
}

void SetPanelOpen(bool open) {
    if (g_panel_open.exchange(open, std::memory_order_relaxed) != open)
        PostMessageW(static_cast<HWND>(app::Window()), kRefreshCursor, 0, 0);
}

bool PanelOpen() { return g_panel_open.load(std::memory_order_relaxed); }

void RefreshCursor(void* window) {
    const HWND own = static_cast<HWND>(window);
    POINT at;
    RECT inside;
    // Update a stationary pointer when a menu opens or closes. Leave other windows and our frame alone.
    if (GetForegroundWindow() == own && GetCursorPos(&at) && WindowFromPoint(at) == own && ScreenToClient(own, &at) &&
        GetClientRect(own, &inside) && PtInRect(&inside, at))
        ApplyCursor(own);
}

bool CursorMessage(void* window, uint32_t msg, intptr_t lp) {
    if (msg == kRefreshCursor) {
        RefreshCursor(window);
        return true;
    }
    if (msg != WM_SETCURSOR || LOWORD(lp) != HTCLIENT || app::panel::IsOpen() ||
        g_panel_open.load(std::memory_order_relaxed))
        return false;
    ApplyCursor(static_cast<HWND>(window));
    return true;
}

void MoveTo(float x, float y) {
    std::lock_guard lock(g_lock);
    // Windows also says where the pointer is when a window under it changes
    if (x == g_news.x && y == g_news.y) return;
    g_news.x = x;
    g_news.y = y;
    g_news.moved = true;
}

void Click(Button button) {
    std::lock_guard lock(g_lock);
    g_news.clicks[button]++;
}

void Turn(int notches) {
    std::lock_guard lock(g_lock);
    g_news.wheel += notches;
}

void Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp) {
    if (msg == WM_MOUSEWHEEL) {
        std::lock_guard lock(g_lock);
        g_turned += GET_WHEEL_DELTA_WPARAM(wp);
        g_news.wheel += g_turned / WHEEL_DELTA;
        g_turned %= WHEEL_DELTA;
        return;
    }
    bool left = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
    bool right = msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK;
    if (msg != WM_MOUSEMOVE && !left && !right) return;
    RECT inside;
    if (!GetClientRect(static_cast<HWND>(window), &inside) || !inside.right || !inside.bottom) return;
    MoveTo(float(GET_X_LPARAM(lp)) / float(inside.right), float(GET_Y_LPARAM(lp)) / float(inside.bottom));
    if (left || right) Click(left ? kLeft : kRight);
}

}  // namespace pointer
