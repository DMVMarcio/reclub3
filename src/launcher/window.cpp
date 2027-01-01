#include "launcher/window.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>

#include <backends/imgui_impl_win32.h>
#ifdef _WIN32
#include <dwmapi.h>
#endif
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "app/app.h"
#include "common/full_screen.h"
#include "common/launcher_setting.h"
#include "core/input.h"
#include "core/log.h"
#include "launcher/canvas.h"
#include "launcher/script.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace launcher::window {

namespace {

constexpr const wchar_t* kClass = L"Midnight Club 3 Launcher";
constexpr UINT_PTR kMoving = 1;  // timer: Windows keeps the thread while a window is dragged

struct State {
    HWND hwnd = nullptr;
    void (*frame)() = nullptr;
    void (*fonts)() = nullptr;
    float scale = 1;
    bool full = false;
    bool stale = true, drag = false, leaving = false, lost = false, drawing = false, start = false;
    std::vector<std::filesystem::path> dropped;
};
State g;

float ScaleFor(HWND hwnd, float dpi) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    float most = std::min(float(mi.rcWork.right - mi.rcWork.left) / (kWidth + 20),
                          float(mi.rcWork.bottom - mi.rcWork.top) / (kHeight + 20));
    return std::min(dpi / 96, most);
}

void Corners(bool round) {  // Windows 11; older ones keep square corners
#ifdef _WIN32
    DWM_WINDOW_CORNER_PREFERENCE corners = round ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(g.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
#else
    (void)round;
#endif
}

float DpiForWindowCompat(HWND hwnd) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static const auto fn =
        reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (fn) {
        if (UINT dpi = fn(hwnd)) return float(dpi);
    }
#ifdef _WIN32
    if (HDC dc = GetDC(hwnd)) {
        int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(hwnd, dc);
        if (dpi > 0) return float(dpi);
    }
#endif
    return 96.0f;
}

void PlaceFull() {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    const RECT& m = mi.rcMonitor;
    int w = m.right - m.left, h = m.bottom - m.top;
    g.scale = std::min(float(w) / kWidth, float(h) / kHeight);
    g.stale = true;
    SetWindowPos(g.hwnd, nullptr, m.left, m.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

void Place(float dpi, bool center) {
    if (g.full) return PlaceFull();
    g.scale = ScaleFor(g.hwnd, dpi);
    g.stale = true;
    int w = int(std::lround(kWidth * g.scale)), h = int(std::lround(kHeight * g.scale));
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    const RECT& a = mi.rcWork;
    SetWindowPos(g.hwnd, nullptr, a.left + (a.right - a.left - w) / 2, a.top + (a.bottom - a.top - h) / 2, w, h,
                 SWP_NOZORDER | SWP_NOACTIVATE | (center ? 0 : SWP_NOMOVE));
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (full_screen::Asked(msg, uintptr_t(wp), intptr_t(lp))) {
        Fill(!g.full);
        return 0;
    }
    if (full_screen::Echo(msg, uintptr_t(wp))) return 0;
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    switch (msg) {
        case WM_SIZE:
            canvas::Resized();
            return 0;
        case WM_DPICHANGED:
            Place(float(HIWORD(wp)), false);
            return 0;
        case WM_ENTERSIZEMOVE:
            SetTimer(hwnd, kMoving, 10, nullptr);
            return 0;
        case WM_EXITSIZEMOVE:
            KillTimer(hwnd, kMoving);
            return 0;
        case WM_TIMER:
            if (wp == kMoving && !g.drawing) g.frame();
            return 0;
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wp);
            for (UINT i = 0; i < DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0); i++) {
                std::wstring path(DragQueryFileW(drop, i, nullptr, 0), L'\0');
                DragQueryFileW(drop, i, path.data(), UINT(path.size()) + 1);
                g.dropped.emplace_back(path);
            }
            DragFinish(drop);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_CLOSE:
            g.leaving = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool MakeWindow() {
    HMODULE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), 0));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    // on the monitor the pointer is on, where the player started it from
    POINT at{};
    GetCursorPos(&at);
    g.hwnd = CreateWindowExW(0, kClass, app::kGame.title, WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU, at.x, at.y, 100, 100,
                             nullptr, nullptr, inst, nullptr);
    if (!g.hwnd) {
        LOGE("launcher: CreateWindowExW failed (err=%lu)", GetLastError());
        return false;
    }
    DragAcceptFiles(g.hwnd, TRUE);
    g.full = g_full_screen;
    Corners(!g.full);
    Place(DpiForWindowCompat(g.hwnd), true);
    return true;
}

// ImGui hears the controllers of the Xbox alone: any other presses the same through the runtime
void FeedController() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.BackendFlags & ImGuiBackendFlags_HasGamepad) return;
    if (GetForegroundWindow() != g.hwnd && !script::Running()) return;
    input::Pad pad = input::Read(0);
    if (!pad.connected) return;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    constexpr ImGuiKey kButtons[] = {ImGuiKey_GamepadDpadUp,    ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft,
                                     ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadStart,    ImGuiKey_GamepadBack};
    constexpr ImGuiKey kAnalog[] = {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceLeft,
                                    ImGuiKey_GamepadFaceUp,   ImGuiKey_GamepadR1,        ImGuiKey_GamepadL1};
    for (size_t i = 0; i < std::size(kButtons); i++) io.AddKeyEvent(kButtons[i], pad.buttons >> i & 1);
    for (size_t i = 0; i < std::size(kAnalog); i++) io.AddKeyEvent(kAnalog[i], pad.analog[i] > 127);
    auto stick = [&](ImGuiKey key, int value) {
        constexpr float kDead = 8000, kMost = 32767;
        float part = std::clamp((float(value) - kDead) / (kMost - kDead), 0.0f, 1.0f);
        io.AddKeyAnalogEvent(key, part > 0.1f, part);
    };
    stick(ImGuiKey_GamepadLStickLeft, -pad.lx);
    stick(ImGuiKey_GamepadLStickRight, pad.lx);
    stick(ImGuiKey_GamepadLStickUp, pad.ly);
    stick(ImGuiKey_GamepadLStickDown, -pad.ly);
}

}  // namespace

bool Open(void (*frame)(), void (*fonts)()) {
    g = State{.frame = frame, .fonts = fonts};
    const bool there = MakeWindow();
    if (there) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        ImGui_ImplWin32_Init(g.hwnd);
    }
    if (!there || !canvas::Open(g.hwnd)) {
        LOGR("launcher: no window or nothing to draw it with, the game starts without it");
        Close();
        return false;
    }
    // the first frame before the window shows, and a test run leaves the focus where it is
    g.frame();
    ShowWindow(g.hwnd, script::Running() ? SW_SHOWNOACTIVATE : SW_SHOW);
    if (!script::Running()) SetForegroundWindow(g.hwnd);
    return true;
}

void Close() {
    if (ImGui::GetCurrentContext()) {
        canvas::Close();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    if (g.hwnd) DestroyWindow(g.hwnd);
    UnregisterClassW(kClass, GetModuleHandleW(nullptr));
    g = State{};
}

bool Pump() {
#ifdef _WIN32
    if (std::exchange(g.drag, false)) {
        ReleaseCapture();
        SendMessageW(g.hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        ImGui::GetIO().AddMouseButtonEvent(0, false);  // Windows took the release
    }
#endif
    // out of sight or behind another window it costs next to nothing
    if (IsIconic(g.hwnd))
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 200, QS_ALLINPUT);
    else if (GetForegroundWindow() != g.hwnd)
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 30, QS_ALLINPUT);
    for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return !g.leaving;
}

bool Begin() {
    if (float dpi = script::Dpi()) Place(dpi, false);
    if (IsIconic(g.hwnd) || !canvas::Begin()) return false;
    g.drawing = true;
    if (std::exchange(g.stale, false)) {
        canvas::ForgetLetters();
        g.fonts();
    }
    canvas::NewFrame();
    ImGui_ImplWin32_NewFrame();
    FeedController();
    if (script::Feed(g.scale)) g.start = true;
    ImGui::NewFrame();
    return true;
}

void End() {
    ImGui::Render();
    if (!canvas::End()) g.lost = g.leaving = true;
    g.drawing = false;
}

float Scale() { return g.scale; }
bool StartAsked() { return g.start; }
bool Full() { return g.full; }

void Fill(bool on) {
    if (on == g.full) return;
    g.full = on;
    Corners(!on);
    Place(DpiForWindowCompat(g.hwnd), true);
    g_full_screen = on;
    app::Save();
}

std::vector<std::filesystem::path> Dropped() {
    for (std::filesystem::path& path : script::Dropped()) g.dropped.push_back(std::move(path));
    return std::exchange(g.dropped, {});
}

void Minimize() { ShowWindow(g.hwnd, SW_MINIMIZE); }
void OverTitle(bool is) {
#ifdef _WIN32
    (void)is;
#else
    SetWindowCaption(g.hwnd, is && !g.full);
#endif
}
void DragAfterFrame() { g.drag = !g.full; }
void Leave() { g.leaving = true; }
bool Lost() { return g.lost; }
void* Handle() { return g.hwnd; }
bool InFront() { return GetForegroundWindow() == g.hwnd; }

}  // namespace launcher::window
