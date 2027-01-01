// ImGui's window side, the functions of its Win32 backend over the messages of window.cpp
#include <windows.h>

#include <imgui.h>
#include <backends/imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT msg, WPARAM wp, LPARAM lp);

namespace {

HWND g_window = nullptr;
uint64_t g_last = 0;

ImGuiKey KeyOf(WPARAM vk) {
    if (vk >= 'A' && vk <= 'Z') return ImGuiKey(ImGuiKey_A + int(vk - 'A'));
    if (vk >= '0' && vk <= '9') return ImGuiKey(ImGuiKey_0 + int(vk - '0'));
    if (vk >= VK_F1 && vk <= VK_F12) return ImGuiKey(ImGuiKey_F1 + int(vk - VK_F1));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return ImGuiKey(ImGuiKey_Keypad0 + int(vk - VK_NUMPAD0));
    switch (vk) {
        case VK_TAB: return ImGuiKey_Tab;
        case VK_LEFT: return ImGuiKey_LeftArrow;
        case VK_RIGHT: return ImGuiKey_RightArrow;
        case VK_UP: return ImGuiKey_UpArrow;
        case VK_DOWN: return ImGuiKey_DownArrow;
        case VK_PRIOR: return ImGuiKey_PageUp;
        case VK_NEXT: return ImGuiKey_PageDown;
        case VK_HOME: return ImGuiKey_Home;
        case VK_END: return ImGuiKey_End;
        case VK_INSERT: return ImGuiKey_Insert;
        case VK_DELETE: return ImGuiKey_Delete;
        case VK_BACK: return ImGuiKey_Backspace;
        case VK_SPACE: return ImGuiKey_Space;
        case VK_RETURN: return ImGuiKey_Enter;
        case VK_ESCAPE: return ImGuiKey_Escape;
        case VK_SHIFT: return ImGuiKey_LeftShift;
        case VK_CONTROL: return ImGuiKey_LeftCtrl;
        case VK_MENU: return ImGuiKey_LeftAlt;
        case VK_OEM_MINUS: return ImGuiKey_Minus;
        case VK_OEM_PLUS: return ImGuiKey_Equal;
        case VK_OEM_COMMA: return ImGuiKey_Comma;
        case VK_OEM_PERIOD: return ImGuiKey_Period;
        default: return ImGuiKey_None;
    }
}

}  // namespace

bool ImGui_ImplWin32_Init(void* window) {
    g_window = static_cast<HWND>(window);
    g_last = GetTickCount64();
    ImGui::GetIO().BackendPlatformName = "sdl3 messages";
    return true;
}

void ImGui_ImplWin32_Shutdown() { g_window = nullptr; }

void ImGui_ImplWin32_NewFrame() {
    ImGuiIO& io = ImGui::GetIO();
    RECT r{};
    GetClientRect(g_window, &r);
    io.DisplaySize = {float(r.right), float(r.bottom)};
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    static LONGLONG last = now.QuadPart;
    io.DeltaTime = std::max(float(double(now.QuadPart - last) / 1e9), 1e-4f);
    last = now.QuadPart;
}

LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    ImGuiIO& io = ImGui::GetIO();
    auto button = [&](int which, bool down) {
        io.AddMousePosEvent(float(int16_t(LOWORD(lp))), float(int16_t(HIWORD(lp))));
        io.AddMouseButtonEvent(which, down);
    };
    switch (msg) {
        case WM_MOUSEMOVE: io.AddMousePosEvent(float(int16_t(LOWORD(lp))), float(int16_t(HIWORD(lp)))); break;
        case WM_MOUSELEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
        case WM_LBUTTONDOWN: button(0, true); break;
        case WM_LBUTTONUP: button(0, false); break;
        case WM_RBUTTONDOWN: button(1, true); break;
        case WM_RBUTTONUP: button(1, false); break;
        case WM_MBUTTONDOWN: button(2, true); break;
        case WM_MBUTTONUP: button(2, false); break;
        case WM_XBUTTONDOWN: button(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 3 : 4, true); break;
        case WM_XBUTTONUP: button(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 3 : 4, false); break;
        case WM_MOUSEWHEEL: io.AddMouseWheelEvent(0, float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA); break;
        case WM_MOUSEHWHEEL: io.AddMouseWheelEvent(-float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA, 0); break;
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP: {
            bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
            io.AddKeyEvent(ImGuiMod_Ctrl, GetAsyncKeyState(VK_CONTROL) < 0);
            io.AddKeyEvent(ImGuiMod_Shift, GetAsyncKeyState(VK_SHIFT) < 0);
            io.AddKeyEvent(ImGuiMod_Alt, GetAsyncKeyState(VK_MENU) < 0);
            if (ImGuiKey key = KeyOf(wp); key != ImGuiKey_None) io.AddKeyEvent(key, down);
            break;
        }
        case WM_CHAR:
            if (wp >= 32) io.AddInputCharacter(unsigned(wp));
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS: io.AddFocusEvent(msg == WM_SETFOCUS); break;
        case WM_SETCURSOR:
            if (io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) break;
            switch (ImGui::GetMouseCursor()) {
                case ImGuiMouseCursor_Hand: SetCursor(LoadCursorW(nullptr, IDC_HAND)); return 1;
                case ImGuiMouseCursor_TextInput: SetCursor(LoadCursorW(nullptr, IDC_IBEAM)); return 1;
                case ImGuiMouseCursor_ResizeEW: SetCursor(LoadCursorW(nullptr, IDC_SIZEWE)); return 1;
                case ImGuiMouseCursor_None: SetCursor(nullptr); return 1;
                default: break;
            }
            break;
    }
    (void)window;
    return 0;
}
