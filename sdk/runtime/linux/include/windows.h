#pragma once
// What the runtime and the ports ask of Windows, on Linux: the same names and meanings, and only what is used. The types
// of COM come with the shader compiler's own headers, which need them as well. Behind it: window.cpp (SDL3: windows,
// messages, keys, pointer), system.cpp (memory, files, handles, threads, processes) and text.cpp.
//
// Apart from Windows: wchar_t holds a whole code point, paths are bytes (both kinds are taken where a name is), and LONG
// has 64 bits. Nothing here reads or writes a structure of Windows's own files.
#include <dxc/WinAdapter.h>

#include "linux/crt.h"

#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <strings.h>

#undef __debugbreak
#define __debugbreak() __builtin_debugtrap()
#undef GetLastError
#undef SetLastError
#undef ARRAYSIZE
#undef CP_UTF8
#undef CP_ACP

#define WINAPI
#define CALLBACK
#define APIENTRY
#define CONST const
#define MAX_PATH 4096
#define INFINITE 0xFFFFFFFFu
#define LOWORD(v) (uint16_t(uint64_t(v) & 0xFFFF))
#define HIWORD(v) (uint16_t((uint64_t(v) >> 16) & 0xFFFF))
#define LOBYTE(v) (uint8_t(uint64_t(v) & 0xFF))
#define HIBYTE(v) (uint8_t((uint64_t(v) >> 8) & 0xFF))
#define MAKELONG(a, b) (LONG(uint32_t(uint16_t(a)) | uint32_t(uint16_t(b)) << 16))
#define MAKELPARAM(a, b) (LPARAM(MAKELONG(a, b)))

using WPARAM = uintptr_t;
using LPARAM = intptr_t;
using LRESULT = intptr_t;
using UINT_PTR = uintptr_t;
using INT_PTR = intptr_t;
using DWORD_PTR = uintptr_t;
using ATOM = uint16_t;
using SHORT = int16_t;
using USHORT = uint16_t;
using CHAR = char;
using FLOAT = float;
using PVOID = void*;
using PWSTR = wchar_t*;
using FARPROC = void (*)();
using COLORREF = uint32_t;
using LANGID = uint16_t;
using LONGLONG = long long;

struct HWND__;
using HWND = HWND__*;
using HICON = void*;
using HCURSOR = void*;
using HBRUSH = void*;
using HMENU = void*;
using HDC = void*;
using HGDIOBJ = void*;
using HMONITOR = void*;
using HRAWINPUT = void*;
using HDROP = void*;

struct tagPOINT {
    LONG x, y;
};
using POINT = tagPOINT;
struct SIZE {
    LONG cx, cy;
};
struct tagRECT {
    LONG left, top, right, bottom;
};
using RECT = tagRECT;
using LPRECT = RECT*;

// ---- text.cpp
constexpr UINT CP_ACP = 0, CP_UTF8 = 65001;
constexpr UINT CP_OEMCP = 1;  // of names in old .zip files: UTF-8 where they can be, else the letters of DOS
constexpr DWORD MAP_PRECOMPOSED = 0x20, MAP_COMPOSITE = 0x40, MAP_FOLDCZONE = 0x10;
int MultiByteToWideChar(UINT page, DWORD flags, const char* from, int size, wchar_t* to, int room);
int WideCharToMultiByte(UINT page, DWORD flags, const wchar_t* from, int size, char* to, int room, const char* other, BOOL* used);
int FoldStringW(DWORD flags, const wchar_t* from, int size, wchar_t* to, int room);
LANGID GetUserDefaultUILanguage();
#define PRIMARYLANGID(l) (uint16_t(l) & 0x3FF)
enum { LANG_GERMAN = 7, LANG_ENGLISH = 9, LANG_SPANISH = 10, LANG_FRENCH = 12, LANG_ITALIAN = 16, LANG_PORTUGUESE = 22 };
#undef _strnicmp
inline int _strnicmp(const char* a, const char* b, size_t n) { return strncasecmp(a, b, n); }

// ---- system.cpp: errors, handles, threads, time
constexpr DWORD ERROR_IO_PENDING = 997, ERROR_ALREADY_EXISTS = 183, ERROR_CLASS_ALREADY_EXISTS = 1410;
DWORD GetLastError();
void SetLastError(DWORD error);
constexpr DWORD WAIT_OBJECT_0 = 0, WAIT_TIMEOUT = 258, WAIT_FAILED = 0xFFFFFFFF, WAIT_ABANDONED = 0x80;
constexpr DWORD EVENT_MODIFY_STATE = 2, SYNCHRONIZE = 0x100000;
constexpr DWORD STACK_SIZE_PARAM_IS_A_RESERVATION = 0x10000;
constexpr int THREAD_PRIORITY_TIME_CRITICAL = 15, THREAD_PRIORITY_HIGHEST = 2, THREAD_PRIORITY_ABOVE_NORMAL = 1,
              THREAD_PRIORITY_NORMAL = 0, THREAD_PRIORITY_BELOW_NORMAL = -1, THREAD_PRIORITY_LOWEST = -2;
using ThreadStart = DWORD (*)(void*);
HANDLE CreateThread(void* security, size_t stack, ThreadStart start, void* argument, DWORD flags, DWORD* id);
[[noreturn]] void ExitThread(DWORD code);
HANDLE GetCurrentThread();
DWORD GetCurrentThreadId();
DWORD GetCurrentProcessId();
HANDLE GetCurrentProcess();
BOOL SetThreadPriority(HANDLE thread, int priority);  // of the calling thread alone, as far as the system lets a player
HRESULT SetThreadDescription(HANDLE thread, const wchar_t* name);
HANDLE CreateEventW(void* security, BOOL manual, BOOL set, const wchar_t* name);  // without a name
HANDLE OpenEventW(DWORD access, BOOL inherit, const wchar_t* name);               // never there
HANDLE CreateMutexW(void* security, BOOL own, const wchar_t* name);  // among the player's programs, by its name
BOOL ReleaseMutex(HANDLE mutex);
BOOL SetEvent(HANDLE event);
BOOL ResetEvent(HANDLE event);
DWORD WaitForSingleObject(HANDLE handle, DWORD ms);
BOOL CloseHandle(HANDLE handle);
void Sleep(DWORD ms);
uint64_t GetTickCount64();
struct SYSTEMTIME {
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};
void GetLocalTime(SYSTEMTIME* time);
BOOL QueryPerformanceCounter(LARGE_INTEGER* count);
BOOL QueryPerformanceFrequency(LARGE_INTEGER* rate);
constexpr DWORD CREATE_WAITABLE_TIMER_HIGH_RESOLUTION = 2, TIMER_ALL_ACCESS = 0x1F0003;
HANDLE CreateWaitableTimerExW(void* security, const wchar_t* name, DWORD flags, DWORD access);
BOOL SetWaitableTimer(HANDLE timer, const LARGE_INTEGER* due, LONG period, void* done, void* argument, BOOL resume);

// ---- system.cpp: libraries, the executable, its arguments
constexpr DWORD LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR = 0x100, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS = 0x1000, LOAD_LIBRARY_SEARCH_SYSTEM32 = 0x800;
HMODULE LoadLibraryW(const std::filesystem::path& name);
HMODULE LoadLibraryExW(const std::filesystem::path& name, HANDLE, DWORD);
BOOL FreeLibrary(HMODULE library);
FARPROC GetProcAddress(HMODULE library, const char* name);
HMODULE GetModuleHandleW(const wchar_t* name);  // the executable's for null, else none
DWORD GetModuleFileNameW(HMODULE, wchar_t* to, DWORD room);  // the executable's alone
const wchar_t* GetCommandLineW();
void SetArguments(int count, char** args);  // from main, before the rest here
extern int __argc;
extern wchar_t** __wargv;

// ---- system.cpp: the machine
struct SYSTEM_INFO {
    DWORD dwPageSize, dwNumberOfProcessors;
};
void GetNativeSystemInfo(SYSTEM_INFO* info);
void GetSystemInfo(SYSTEM_INFO* info);
struct MEMORYSTATUSEX {
    DWORD dwLength, dwMemoryLoad;
    uint64_t ullTotalPhys, ullAvailPhys;
};
BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX* memory);
BOOL GetSystemTimes(FILETIME* idle, FILETIME* kernel, FILETIME* user);
constexpr WORD ALL_PROCESSOR_GROUPS = 0xFFFF;
DWORD GetActiveProcessorCount(WORD group);

// ---- system.cpp: memory, of whole reservations and pages in them
constexpr DWORD MEM_COMMIT = 0x1000, MEM_RESERVE = 0x2000, MEM_DECOMMIT = 0x4000, MEM_RELEASE = 0x8000, PAGE_NOACCESS = 1,
                PAGE_READWRITE = 4, FILE_MAP_ALL_ACCESS = 0xF001F;
void* VirtualAlloc(void* at, size_t size, DWORD how, DWORD protection);
BOOL VirtualFree(void* at, size_t size, DWORD how);
HANDLE CreateFileMappingW(HANDLE file, void* security, DWORD protection, DWORD size_high, DWORD size_low, const wchar_t* name);
void* MapViewOfFileEx(HANDLE mapping, DWORD access, DWORD high, DWORD low, size_t size, void* at);
BOOL UnmapViewOfFile(const void* at);

// ---- system.cpp: files
constexpr DWORD MAXIMUM_WAIT_OBJECTS = 64, FILE_ATTRIBUTE_READONLY = 1, FILE_FLAG_OVERLAPPED = 0x40000000, FILE_FLAG_RANDOM_ACCESS = 0x10000000,
                FILE_FLAG_SEQUENTIAL_SCAN = 0x08000000, MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_WRITE_THROUGH = 8;
struct OVERLAPPED {
    uintptr_t Internal, InternalHigh;
    DWORD Offset, OffsetHigh;
    HANDLE hEvent;
};
HANDLE CreateFileW(const std::filesystem::path& name, DWORD access, DWORD share, void* security, DWORD disposition, DWORD flags, HANDLE);
BOOL ReadFile(HANDLE file, void* to, DWORD size, DWORD* got, OVERLAPPED* at);
BOOL WriteFile(HANDLE file, const void* from, DWORD size, DWORD* put, OVERLAPPED* at);
BOOL GetOverlappedResult(HANDLE file, OVERLAPPED* at, DWORD* got, BOOL wait);
struct WIN32_FILE_ATTRIBUTE_DATA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
};
enum GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard };
BOOL GetFileAttributesExW(const std::filesystem::path& name, GET_FILEEX_INFO_LEVELS, WIN32_FILE_ATTRIBUTE_DATA* out);
BOOL CreateDirectoryW(const std::filesystem::path& name, void* security);
BOOL MoveFileExW(const std::filesystem::path& from, const std::filesystem::path& to, DWORD flags);
BOOL DeleteFileW(const std::filesystem::path& name);
BOOL GetDiskFreeSpaceExW(const std::filesystem::path& folder, ULARGE_INTEGER* mine, ULARGE_INTEGER* total, ULARGE_INTEGER* free);

// ---- window.cpp
using WNDPROC = LRESULT (*)(HWND, UINT, WPARAM, LPARAM);
struct WNDCLASSEXW {
    UINT cbSize, style;
    WNDPROC lpfnWndProc;
    int cbClsExtra, cbWndExtra;
    HMODULE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    const wchar_t *lpszMenuName, *lpszClassName;
    HICON hIconSm;
};
struct MSG {
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    POINT pt;
};
constexpr UINT CS_HREDRAW = 2, CS_VREDRAW = 1, CS_OWNDC = 0x20, CS_DBLCLKS = 8, CS_CLASSDC = 0x40;
constexpr LONG_PTR WS_POPUP = 0x80000000, WS_VISIBLE = 0x10000000, WS_CAPTION = 0xC00000, WS_SYSMENU = 0x80000,
                   WS_THICKFRAME = 0x40000, WS_MINIMIZEBOX = 0x20000, WS_MAXIMIZEBOX = 0x10000, WS_OVERLAPPEDWINDOW = 0xCF0000,
                   WS_EX_TOPMOST = 8, WS_EX_APPWINDOW = 0x40000;
constexpr int SW_HIDE = 0, SW_SHOWNORMAL = 1, SW_SHOW = 5, SW_MINIMIZE = 6, SW_RESTORE = 9, SW_SHOWNOACTIVATE = 4,
              SW_MAXIMIZE = 3;
constexpr UINT SWP_NOSIZE = 1, SWP_NOMOVE = 2, SWP_NOZORDER = 4, SWP_NOACTIVATE = 0x10, SWP_FRAMECHANGED = 0x20,
               SWP_SHOWWINDOW = 0x40;
constexpr int GWL_STYLE = -16, GWL_EXSTYLE = -20, GWLP_USERDATA = -21;
constexpr int CW_USEDEFAULT = int(0x80000000);
#define HWND_TOP (HWND(0))
#define HWND_TOPMOST (HWND(intptr_t(-1)))
#define HWND_NOTOPMOST (HWND(intptr_t(-2)))
constexpr UINT WM_NULL = 0, WM_CREATE = 1, WM_DESTROY = 2, WM_MOVE = 3, WM_SIZE = 5, WM_ACTIVATE = 6, WM_SETFOCUS = 7,
               WM_KILLFOCUS = 8, WM_PAINT = 0xF, WM_CLOSE = 0x10, WM_QUIT = 0x12, WM_ERASEBKGND = 0x14, WM_SHOWWINDOW = 0x18,
               WM_ACTIVATEAPP = 0x1C, WM_SETCURSOR = 0x20, WM_GETMINMAXINFO = 0x24, WM_DISPLAYCHANGE = 0x7E,
               WM_NCCALCSIZE = 0x83, WM_NCHITTEST = 0x84, WM_INPUT = 0xFF, WM_KEYDOWN = 0x100, WM_KEYUP = 0x101, WM_CHAR = 0x102,
               WM_SYSKEYDOWN = 0x104, WM_SYSKEYUP = 0x105, WM_SYSCHAR = 0x106, WM_SYSCOMMAND = 0x112, WM_TIMER = 0x113,
               WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP = 0x202, WM_LBUTTONDBLCLK = 0x203, WM_RBUTTONDOWN = 0x204,
               WM_RBUTTONUP = 0x205, WM_RBUTTONDBLCLK = 0x206, WM_MBUTTONDOWN = 0x207, WM_MBUTTONUP = 0x208, WM_MBUTTONDBLCLK = 0x209,
               WM_MOUSEWHEEL = 0x20A, WM_XBUTTONDOWN = 0x20B, WM_XBUTTONUP = 0x20C, WM_XBUTTONDBLCLK = 0x20D, WM_MOUSEHWHEEL = 0x20E,
               WM_ENTERSIZEMOVE = 0x231, WM_EXITSIZEMOVE = 0x232, WM_DROPFILES = 0x233, WM_MOUSELEAVE = 0x2A3, WM_DPICHANGED = 0x2E0,
               WM_KEYFIRST = 0x100, WM_KEYLAST = 0x109, WM_MOUSEFIRST = 0x200, WM_MOUSELAST = 0x20E, WM_APP = 0x8000;
constexpr int WA_INACTIVE = 0, WA_ACTIVE = 1, SIZE_RESTORED = 0, SIZE_MINIMIZED = 1, SIZE_MAXIMIZED = 2, HTCLIENT = 1,
              HTCAPTION = 2, WHEEL_DELTA = 120, KF_REPEAT = 0x4000, KF_EXTENDED = 0x100, KF_UP = 0x8000;
constexpr WPARAM SC_CLOSE = 0xF060, SC_KEYMENU = 0xF100, MK_LBUTTON = 1, MK_RBUTTON = 2, MK_SHIFT = 4, MK_CONTROL = 8;
#define GET_WHEEL_DELTA_WPARAM(w) (int16_t(HIWORD(w)))
#define GET_XBUTTON_WPARAM(w) (HIWORD(w))
constexpr int XBUTTON1 = 1, XBUTTON2 = 2;

ATOM RegisterClassExW(const WNDCLASSEXW* type);
BOOL UnregisterClassW(const wchar_t* type, HMODULE);
HWND CreateWindowExW(DWORD ex, const wchar_t* type, const wchar_t* title, LONG_PTR style, int x, int y, int w, int h, HWND, HMENU, HMODULE, void*);
BOOL DestroyWindow(HWND window);
BOOL ShowWindow(HWND window, int how);
BOOL SetForegroundWindow(HWND window);
HWND GetForegroundWindow();  // ours with the keyboard, or null
HWND GetFocus();
BOOL IsWindow(HWND window);
BOOL IsIconic(HWND window);
BOOL IsZoomed(HWND window);
BOOL IsWindowVisible(HWND window);
BOOL SetWindowPos(HWND window, HWND after, int x, int y, int w, int h, UINT flags);
LONG_PTR SetWindowLongPtrW(HWND window, int which, LONG_PTR value);
LONG_PTR GetWindowLongPtrW(HWND window, int which);
BOOL SetWindowTextW(HWND window, const wchar_t* title);
BOOL GetWindowRect(HWND window, RECT* out);
BOOL GetClientRect(HWND window, RECT* out);
BOOL AdjustWindowRect(RECT* inside, LONG_PTR style, BOOL menu);  // nothing: SDL's sizes are of the inside
BOOL ScreenToClient(HWND window, POINT* at);
BOOL ClientToScreen(HWND window, POINT* at);
int MapWindowPoints(HWND from, HWND to, POINT* points, UINT count);
HWND WindowFromPoint(POINT at);
inline BOOL PtInRect(const RECT* r, POINT p) { return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
LRESULT DefWindowProcW(HWND window, UINT msg, WPARAM wp, LPARAM lp);
BOOL PostMessageW(HWND window, UINT msg, WPARAM wp, LPARAM lp);      // any thread
LRESULT SendMessageW(HWND window, UINT msg, WPARAM wp, LPARAM lp);  // any thread: waits for the window's
void PostQuitMessage(int code);
int GetMessageW(MSG* out, HWND, UINT, UINT);
constexpr UINT PM_NOREMOVE = 0, PM_REMOVE = 1;
BOOL PeekMessageW(MSG* out, HWND, UINT, UINT, UINT how);
inline BOOL TranslateMessage(const MSG*) { return TRUE; }  // SDL sends the letters itself
LRESULT DispatchMessageW(const MSG* msg);
constexpr DWORD QS_ALLINPUT = 0x4FF;
DWORD MsgWaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL all, DWORD ms, DWORD what);  // messages alone
UINT_PTR SetTimer(HWND window, UINT_PTR id, UINT ms, void*);
BOOL KillTimer(HWND window, UINT_PTR id);
constexpr DWORD FILE_NOTIFY_CHANGE_FILE_NAME = 1, FILE_NOTIFY_CHANGE_DIR_NAME = 2, FILE_NOTIFY_CHANGE_SIZE = 8,
                FILE_NOTIFY_CHANGE_LAST_WRITE = 16;
HANDLE FindFirstChangeNotificationW(const std::filesystem::path& folder, BOOL below, DWORD what);
BOOL FindNextChangeNotification(HANDLE watch);
BOOL FindCloseChangeNotification(HANDLE watch);

void SetWindowCaption(HWND window, bool is);  // what is under the pointer moves the window when it is held
void* SdlWindow(HWND window);  // SDL_Window*, for the Vulkan surface

constexpr UINT MB_OK = 0, MB_YESNO = 4, MB_ICONERROR = 0x10, MB_ICONQUESTION = 0x20, MB_ICONWARNING = 0x30,
               MB_ICONINFORMATION = 0x40, MB_DEFBUTTON2 = 0x100, MB_TOPMOST = 0x40000, MB_SETFOREGROUND = 0x10000;
constexpr int IDOK = 1, IDYES = 6, IDNO = 7;
int MessageBoxW(HWND window, const wchar_t* text, const wchar_t* title, UINT kind);

// keys by Windows's numbers, and the pointer
enum {
    VK_LBUTTON = 1, VK_RBUTTON = 2, VK_CANCEL = 3, VK_MBUTTON = 4, VK_XBUTTON1 = 5, VK_XBUTTON2 = 6, VK_BACK = 8, VK_TAB = 9, VK_CLEAR = 0xC,
    VK_RETURN = 0xD, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12, VK_PAUSE = 0x13, VK_CAPITAL = 0x14, VK_ESCAPE = 0x1B,
    VK_SPACE = 0x20, VK_PRIOR = 0x21, VK_NEXT = 0x22, VK_END = 0x23, VK_HOME = 0x24, VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27,
    VK_DOWN = 0x28, VK_SNAPSHOT = 0x2C, VK_INSERT = 0x2D, VK_DELETE = 0x2E, VK_LWIN = 0x5B, VK_RWIN = 0x5C, VK_APPS = 0x5D,
    VK_NUMPAD0 = 0x60, VK_NUMPAD9 = 0x69, VK_MULTIPLY = 0x6A, VK_ADD = 0x6B, VK_SEPARATOR = 0x6C, VK_SUBTRACT = 0x6D,
    VK_DECIMAL = 0x6E, VK_DIVIDE = 0x6F, VK_F1 = 0x70, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11,
    VK_F12, VK_F13, VK_F24 = 0x87, VK_NUMLOCK = 0x90, VK_SCROLL = 0x91, VK_LSHIFT = 0xA0, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL,
    VK_LMENU, VK_RMENU, VK_OEM_1 = 0xBA, VK_OEM_PLUS, VK_OEM_COMMA, VK_OEM_MINUS, VK_OEM_PERIOD, VK_OEM_2, VK_OEM_3,
    VK_OEM_4 = 0xDB, VK_OEM_5, VK_OEM_6, VK_OEM_7, VK_OEM_8, VK_OEM_102 = 0xE2
};
SHORT GetAsyncKeyState(int key);
SHORT GetKeyState(int key);
constexpr UINT MAPVK_VK_TO_CHAR = 2;
UINT MapVirtualKeyW(UINT key, UINT kind);
BOOL GetCursorPos(POINT* at);  // on the desktop
BOOL SetCursorPos(int x, int y);
#define IDC_ARROW ((const wchar_t*)(uintptr_t(32512)))
#define IDC_IBEAM ((const wchar_t*)(uintptr_t(32513)))
#define IDC_HAND ((const wchar_t*)(uintptr_t(32649)))
#define IDC_SIZEWE ((const wchar_t*)(uintptr_t(32644)))
HCURSOR LoadCursorW(HINSTANCE, const wchar_t* which);
HCURSOR SetCursor(HCURSOR cursor);  // null hides it
HWND SetCapture(HWND window);
BOOL ReleaseCapture();
HWND GetCapture();
BOOL ClipCursor(const RECT* inside);

// the mouse's own movement, while it is held (look.cpp): WM_INPUT
struct RAWINPUTDEVICE {
    USHORT usUsagePage, usUsage;
    DWORD dwFlags;
    HWND hwndTarget;
};
struct RAWINPUTHEADER {
    DWORD dwType;
};
struct RAWMOUSE {
    USHORT usFlags;
    LONG lLastX, lLastY;
};
struct RAWINPUT {
    RAWINPUTHEADER header;
    struct {
        RAWMOUSE mouse;
    } data;
};
constexpr DWORD RIDEV_REMOVE = 1, RIM_TYPEMOUSE = 0;
constexpr UINT RID_INPUT = 0x10000003;
constexpr USHORT MOUSE_MOVE_ABSOLUTE = 1;
BOOL RegisterRawInputDevices(const RAWINPUTDEVICE* devices, UINT count, UINT size);
UINT GetRawInputData(HRAWINPUT input, UINT what, void* to, UINT* size, UINT header);

// monitors
struct MONITORINFO {
    DWORD cbSize;
    RECT rcMonitor, rcWork;
    DWORD dwFlags;
};
struct MONITORINFOEXW : MONITORINFO {
    wchar_t szDevice[32];
};
struct DEVMODEW {
    DWORD dmSize, dmFields, dmPelsWidth, dmPelsHeight, dmDisplayFrequency, dmBitsPerPel;
};
constexpr DWORD MONITORINFOF_PRIMARY = 1, MONITOR_DEFAULTTONULL = 0, MONITOR_DEFAULTTOPRIMARY = 1, MONITOR_DEFAULTTONEAREST = 2,
                ENUM_CURRENT_SETTINGS = 0xFFFFFFFF, ENUM_REGISTRY_SETTINGS = 0xFFFFFFFE, DM_PELSWIDTH = 0x80000,
                DM_PELSHEIGHT = 0x100000, CDS_FULLSCREEN = 4;
constexpr LONG DISP_CHANGE_SUCCESSFUL = 0;
using MONITORENUMPROC = BOOL (*)(HMONITOR, HDC, RECT*, LPARAM);
HMONITOR MonitorFromWindow(HWND window, DWORD otherwise);
HMONITOR MonitorFromPoint(POINT at, DWORD otherwise);
BOOL GetMonitorInfoW(HMONITOR monitor, MONITORINFO* out);  // szDevice as well, where cbSize has room for it
BOOL EnumDisplayMonitors(HDC, const RECT*, MONITORENUMPROC each, LPARAM data);
BOOL EnumDisplaySettingsW(const wchar_t* device, DWORD which, DEVMODEW* out);
// a game of Linux leaves the desktop's mode alone: never done
inline LONG ChangeDisplaySettingsExW(const wchar_t*, DEVMODEW*, HWND, DWORD, void*) { return -1; }
inline LONG ChangeDisplaySettingsW(DEVMODEW*, DWORD) { return -1; }
constexpr int SM_CXSCREEN = 0, SM_CYSCREEN = 1, SM_CXSMICON = 49, SM_CYSMICON = 50;
int GetSystemMetrics(int which);
UINT GetDpiForSystem();
UINT GetDpiForWindow(HWND window);

constexpr int BLACK_BRUSH = 4;
constexpr UINT IMAGE_ICON = 1;
#define MAKEINTRESOURCEW(n) ((const wchar_t*)(uintptr_t(n)))
inline HGDIOBJ GetStockObject(int) { return nullptr; }
inline HICON LoadIconW(HMODULE, const wchar_t*) { return nullptr; }  // a window has its icon from window.cpp
inline HANDLE LoadImageW(HMODULE, const wchar_t*, UINT, int, int, UINT) { return nullptr; }
constexpr DWORD ES_CONTINUOUS = 0x80000000, ES_SYSTEM_REQUIRED = 1;
inline DWORD SetThreadExecutionState(DWORD) { return 0; }
constexpr DWORD COINIT_MULTITHREADED = 0, COINIT_APARTMENTTHREADED = 2, COINIT_DISABLE_OLE1DDE = 4;
inline HRESULT CoInitializeEx(void*, DWORD) { return S_OK; }
inline void CoUninitialize() {}
