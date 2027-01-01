#include "launcher/convert_notice.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <string>
#include <thread>

#include "common/ps2/convert.h"
#include "common/utf8.h"
#include "launcher/words.h"

namespace launcher::convert_notice {

namespace {

constexpr uint32_t kWorthIt = 150;  // files, about a second of work
constexpr DWORD kEveryMs = 100;
constexpr int kWidth = 420, kHeight = 110, kLetters = 20, kEdge = 24, kBar = 4;  // at 96 dots an inch
constexpr COLORREF kBack = RGB(16, 16, 20), kInk = RGB(240, 240, 240), kDone = RGB(245, 180, 30),
                   kToDo = RGB(52, 52, 60);
constexpr const wchar_t* kClass = L"ReClub3Notice";

int Percent() {
    const uint32_t all = ps2::g_progress.all;
    return all ? int(uint64_t(std::min<uint32_t>(ps2::g_progress.done, all)) * 100 / all) : 100;
}

void Fill(HDC dc, const RECT& where, COLORREF colour) {
    const HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &where, brush);
    DeleteObject(brush);
}

void Paint(HWND window) {
    PAINTSTRUCT paint;
    const HDC dc = BeginPaint(window, &paint);
    const auto size = [dpi = int(GetDpiForWindow(window))](int at96) { return MulDiv(at96, dpi, 96); };
    RECT all;
    GetClientRect(window, &all);
    Fill(dc, all, kBack);
    const HFONT font = CreateFontW(-size(kLetters), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                                   CLEARTYPE_QUALITY, 0, L"Segoe UI");
    const HGDIOBJ before = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, kInk);
    RECT text = {all.left, all.top, all.right, all.bottom - size(kEdge)};
    const std::u16string text16 = utf8::To16(words::With(words::ModsPrepared, std::to_string(Percent())));
    const std::wstring line(text16.begin(), text16.end());
    DrawTextW(dc, line.c_str(), int(line.size()), &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, before);
    DeleteObject(font);
    RECT bar = {size(kEdge), all.bottom - size(kEdge) - size(kBar), all.right - size(kEdge), all.bottom - size(kEdge)};
    Fill(dc, bar, kToDo);
    bar.right = bar.left + MulDiv(bar.right - bar.left, Percent(), 100);
    Fill(dc, bar, kDone);
    EndPaint(window, &paint);
}

LRESULT CALLBACK Message(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_ERASEBKGND) return 1;  // or it flickers
    if (message == WM_CLOSE) return 0;       // the work goes on anyway
    if (message != WM_PAINT) return DefWindowProcW(window, message, wp, lp);
    Paint(window);
    return 0;
}

HWND Open() {
    WNDCLASSEXW kind{sizeof(kind)};
    kind.lpfnWndProc = Message;
    kind.hInstance = GetModuleHandleW(nullptr);
    kind.hIcon = LoadIconW(kind.hInstance, MAKEINTRESOURCEW(1));
    kind.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    kind.lpszClassName = kClass;
    RegisterClassExW(&kind);
    const int dpi = int(GetDpiForSystem()), width = MulDiv(kWidth, dpi, 96), height = MulDiv(kHeight, dpi, 96);
    const HWND window = CreateWindowExW(0, kClass, L"ReClub 3", WS_POPUP, (GetSystemMetrics(SM_CXSCREEN) - width) / 2,
                                        (GetSystemMetrics(SM_CYSCREEN) - height) / 2, width, height, nullptr, nullptr,
                                        kind.hInstance, nullptr);
    if (window) ShowWindow(window, SW_SHOWNOACTIVATE);
    return window;
}

void Watch(const std::atomic<bool>& over) {
    HWND window = nullptr;
    while (!over) {
        if (!window && ps2::g_progress.all >= kWorthIt) window = Open();
        if (window) InvalidateRect(window, nullptr, FALSE);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, kEveryMs, QS_ALLINPUT);
        for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&message);
    }
    if (window) DestroyWindow(window);
}

}  // namespace

void During(const std::function<void()>& work) {
    std::atomic<bool> over = false;
    std::thread beside([&] { Watch(over); });
    work();
    over = true;
    beside.join();
}

}  // namespace launcher::convert_notice
