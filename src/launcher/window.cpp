#include "launcher/window.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>
#include <dwmapi.h>
#include <dxgi1_3.h>
#include <imgui.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "app/app.h"
#include "common/full_screen.h"
#include "common/launcher_setting.h"
#include "core/input.h"
#include "core/log.h"
#include "launcher/script.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

using Microsoft::WRL::ComPtr;

namespace launcher::window {

namespace {

constexpr const wchar_t* kClass = L"Midnight Club 3 Launcher";
constexpr UINT_PTR kMoving = 1;  // timer: Windows keeps the thread while a window is dragged

struct State {
    HWND hwnd = nullptr;
    void (*frame)() = nullptr;
    void (*fonts)() = nullptr;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID3D11RenderTargetView> target;
    float scale = 1;
    bool full = false;
    bool stale = true, resized = false, drag = false, leaving = false, lost = false, drawing = false, start = false;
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
    DWM_WINDOW_CORNER_PREFERENCE corners = round ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(g.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
}

float DpiForWindowCompat(HWND hwnd) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static const auto fn = reinterpret_cast<GetDpiForWindowFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (fn) {
        if (UINT dpi = fn(hwnd)) return float(dpi);
    }
    if (HDC dc = GetDC(hwnd)) {
        int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(hwnd, dc);
        if (dpi > 0) return float(dpi);
    }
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
            g.resized = true;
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
    HINSTANCE inst = GetModuleHandleW(nullptr);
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

bool MakeDevice() {
    HRESULT last_hr = S_OK;
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        constexpr D3D_FEATURE_LEVEL kLevel = D3D_FEATURE_LEVEL_11_0;
        last_hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &kLevel, 1,
                                    D3D11_SDK_VERSION, &g.device, nullptr, &g.context);
        if (SUCCEEDED(last_hr)) break;
        LOGW("launcher: D3D11CreateDevice(type=%d) failed (hr=0x%08lX)", int(type), static_cast<unsigned long>(last_hr));
    }
    if (!g.device) {
        LOGE("launcher: no Direct3D 11 device available (last hr=0x%08lX)", static_cast<unsigned long>(last_hr));
        return false;
    }
    ComPtr<IDXGIFactory2> factory;
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) {
        LOGE("launcher: CreateDXGIFactory2 failed (hr=0x%08lX)", static_cast<unsigned long>(hr));
        return false;
    }
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = factory->CreateSwapChainForHwnd(g.device.Get(), g.hwnd, &desc, nullptr, nullptr, &g.chain);
    if (FAILED(hr)) {
        LOGE("launcher: CreateSwapChainForHwnd failed (hr=0x%08lX)", static_cast<unsigned long>(hr));
        return false;
    }
    factory->MakeWindowAssociation(g.hwnd, DXGI_MWA_NO_ALT_ENTER);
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

bool MakeTarget() {
    if (std::exchange(g.resized, false)) {
        g.target = nullptr;
        g.context->ClearState();
        if (FAILED(g.chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0))) return false;
    }
    if (g.target) return true;
    ComPtr<ID3D11Texture2D> back;
    return SUCCEEDED(g.chain->GetBuffer(0, IID_PPV_ARGS(&back))) &&
           SUCCEEDED(g.device->CreateRenderTargetView(back.Get(), nullptr, &g.target));
}

}  // namespace

bool Open(void (*frame)(), void (*fonts)()) {
    g = State{.frame = frame, .fonts = fonts};
    if (!MakeWindow() || !MakeDevice()) {
        LOGR("launcher: no window or no Direct3D 11, the game starts without it");
        Close();
        return false;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGui_ImplWin32_Init(g.hwnd);
    ImGui_ImplDX11_Init(g.device.Get(), g.context.Get());
    // the first frame before the window shows, and a test run leaves the focus where it is
    g.frame();
    ShowWindow(g.hwnd, script::Running() ? SW_SHOWNOACTIVATE : SW_SHOW);
    if (!script::Running()) SetForegroundWindow(g.hwnd);
    return true;
}

void Close() {
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    if (g.hwnd) DestroyWindow(g.hwnd);
    UnregisterClassW(kClass, GetModuleHandleW(nullptr));
    g = State{};
}

bool Pump() {
    if (std::exchange(g.drag, false)) {
        ReleaseCapture();
        SendMessageW(g.hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        ImGui::GetIO().AddMouseButtonEvent(0, false);  // Windows took the release
    }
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
    if (IsIconic(g.hwnd) || !MakeTarget()) return false;
    g.drawing = true;
    float black[4] = {0, 0, 0, 1};
    g.context->ClearRenderTargetView(g.target.Get(), black);
    g.context->OMSetRenderTargets(1, g.target.GetAddressOf(), nullptr);
    if (std::exchange(g.stale, false)) {
        ImGui_ImplDX11_InvalidateDeviceObjects();
        g.fonts();
    }
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    FeedController();
    if (script::Feed(g.scale)) g.start = true;
    ImGui::NewFrame();
    return true;
}

void End() {
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g.context->OMSetRenderTargets(0, nullptr, nullptr);
    if (FAILED(g.chain->Present(1, 0))) g.lost = g.leaving = true;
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
void DragAfterFrame() { g.drag = !g.full; }
void Leave() { g.leaving = true; }
bool Lost() { return g.lost; }
ID3D11Device* Device() { return g.device.Get(); }
ID3D11DeviceContext* Context() { return g.context.Get(); }
void* Handle() { return g.hwnd; }
bool InFront() { return GetForegroundWindow() == g.hwnd; }

}  // namespace launcher::window
