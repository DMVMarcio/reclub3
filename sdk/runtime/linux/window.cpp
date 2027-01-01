// Windows, messages, keys, the pointer and monitors of <windows.h> over SDL3. The thread that makes the first window owns
// them and turns SDL's events into messages; what others ask about (size, focus, monitors) is kept beside them.
#include <windows.h>
#include <shellapi.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"
#include "linux/pictures.h"

struct HWND__ {
    SDL_Window* sdl = nullptr;
    WNDPROC proc = nullptr;
    HCURSOR cursor = nullptr;
    LONG_PTR style = 0, user = 0;
    bool full = false, caption = false;
    std::atomic<bool> visible{false}, minimized{false};
    std::atomic<int> x{0}, y{0}, w{0}, h{0};  // the inside, in pixels
    float density = 1;                        // pixels in a unit of SDL's
};

namespace {

struct Monitor {
    SDL_DisplayID id;
    RECT whole, work;
    DWORD width, height, rate;
};
struct Sent {
    LRESULT result = 0;
    bool done = false;
};
struct Queued {
    MSG msg;
    Sent* sent = nullptr;  // SendMessageW of another thread waits for it
};
struct Timer {
    HWND window;
    UINT_PTR id;
    uint64_t every, next;
};

std::mutex g_lock;  // queue, monitors, classes
std::condition_variable g_answered;
std::deque<Queued> g_queue;
std::vector<Monitor> g_monitors;
std::map<std::wstring, WNDCLASSEXW> g_classes;
std::vector<HWND> g_windows;  // of the window thread
std::vector<Timer> g_timers;
std::thread::id g_owner;
bool g_video = false;
std::atomic<HWND> g_front{nullptr};
std::atomic<HWND> g_under{nullptr};  // the one the pointer is over
std::atomic<int> g_pointer_x{0}, g_pointer_y{0};  // in it
std::array<std::atomic<bool>, 256> g_keys;
std::atomic<HWND> g_raw{nullptr};  // wants the mouse's own movement
bool g_quit = false;
bool g_repeats = false;  // the key whose letters come now

RECT Pixels(const SDL_Rect& r, float density) {
    return {std::lround(r.x * density), std::lround(r.y * density), std::lround((r.x + r.w) * density), std::lround((r.y + r.h) * density)};
}

void ReadMonitors() {
    std::vector<Monitor> found;
    int count = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&count);
    for (int i = 0; i < count; i++) {
        const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(ids[i]);
        SDL_Rect whole{}, work{};
        if (!mode || !SDL_GetDisplayBounds(ids[i], &whole)) continue;
        if (!SDL_GetDisplayUsableBounds(ids[i], &work)) work = whole;
        float d = mode->pixel_density > 0 ? mode->pixel_density : 1;
        RECT r = Pixels(whole, d);
        found.push_back({ids[i], r, Pixels(work, d), DWORD(r.right - r.left), DWORD(r.bottom - r.top), DWORD(std::lround(mode->refresh_rate))});
    }
    SDL_free(ids);
    if (found.empty()) found.push_back({0, {0, 0, 1280, 720}, {0, 0, 1280, 720}, 1280, 720, 60});
    std::lock_guard lock(g_lock);
    g_monitors = std::move(found);
}

// the first call makes the calling thread the window's
}  // namespace

void Video() {
    static std::once_flag once;
    std::call_once(once, [] {
        SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
        SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
        SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");  // leaves SDL_EVENT_QUIT to SIGTERM and the session's end
        SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
        g_owner = std::this_thread::get_id();
        g_video = SDL_InitSubSystem(SDL_INIT_VIDEO);
        if (!g_video) LOGE("window: no screen: %s", SDL_GetError());
        else LOGR("Window: %s", SDL_GetCurrentVideoDriver());
        // input.cpp reads these as states: a stick at rest would wake the window's thread for nothing
        for (uint32_t type : {SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_HAT_MOTION, SDL_EVENT_JOYSTICK_UPDATE_COMPLETE,
                              SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_UPDATE_COMPLETE})
            SDL_SetEventEnabled(type, false);
        ReadMonitors();
    });
}

namespace {

HWND Of(SDL_WindowID id) {
    SDL_Window* sdl = SDL_GetWindowFromID(id);
    for (HWND w : g_windows)
        if (w->sdl == sdl) return w;
    return nullptr;
}

void Post(HWND window, UINT msg, WPARAM wp, LPARAM lp, Sent* sent = nullptr) {
    std::lock_guard lock(g_lock);
    g_queue.push_back({{window, msg, wp, lp, DWORD(SDL_GetTicks()), {}}, sent});
}

void Wake() {
    SDL_Event e{};
    e.type = SDL_EVENT_USER;
    SDL_PushEvent(&e);
}

// where the window is now, for whoever asks
void Measure(HWND w) {
    int x = 0, y = 0, pw = 0, ph = 0;
    SDL_GetWindowPosition(w->sdl, &x, &y);
    SDL_GetWindowSizeInPixels(w->sdl, &pw, &ph);
    w->density = std::max(SDL_GetWindowPixelDensity(w->sdl), 0.25f);
    w->x = int(std::lround(x * w->density));
    w->y = int(std::lround(y * w->density));
    w->w = pw;
    w->h = ph;
}

struct Key {
    SDL_Scancode scan;
    uint8_t vk;
};
// by place on the keyboard, named as Windows names the American one's
constexpr Key kKeys[] = {
    {SDL_SCANCODE_BACKSPACE, VK_BACK}, {SDL_SCANCODE_TAB, VK_TAB}, {SDL_SCANCODE_RETURN, VK_RETURN}, {SDL_SCANCODE_KP_ENTER, VK_RETURN},
    {SDL_SCANCODE_PAUSE, VK_PAUSE}, {SDL_SCANCODE_CAPSLOCK, VK_CAPITAL}, {SDL_SCANCODE_ESCAPE, VK_ESCAPE}, {SDL_SCANCODE_SPACE, VK_SPACE},
    {SDL_SCANCODE_PAGEUP, VK_PRIOR}, {SDL_SCANCODE_PAGEDOWN, VK_NEXT}, {SDL_SCANCODE_END, VK_END}, {SDL_SCANCODE_HOME, VK_HOME},
    {SDL_SCANCODE_LEFT, VK_LEFT}, {SDL_SCANCODE_UP, VK_UP}, {SDL_SCANCODE_RIGHT, VK_RIGHT}, {SDL_SCANCODE_DOWN, VK_DOWN},
    {SDL_SCANCODE_PRINTSCREEN, VK_SNAPSHOT}, {SDL_SCANCODE_INSERT, VK_INSERT}, {SDL_SCANCODE_DELETE, VK_DELETE},
    {SDL_SCANCODE_LGUI, VK_LWIN}, {SDL_SCANCODE_RGUI, VK_RWIN}, {SDL_SCANCODE_APPLICATION, VK_APPS},
    {SDL_SCANCODE_KP_MULTIPLY, VK_MULTIPLY}, {SDL_SCANCODE_KP_PLUS, VK_ADD}, {SDL_SCANCODE_KP_MINUS, VK_SUBTRACT},
    {SDL_SCANCODE_KP_PERIOD, VK_DECIMAL}, {SDL_SCANCODE_KP_DIVIDE, VK_DIVIDE}, {SDL_SCANCODE_KP_0, VK_NUMPAD0},
    {SDL_SCANCODE_NUMLOCKCLEAR, VK_NUMLOCK}, {SDL_SCANCODE_SCROLLLOCK, VK_SCROLL}, {SDL_SCANCODE_LSHIFT, VK_LSHIFT},
    {SDL_SCANCODE_RSHIFT, VK_RSHIFT}, {SDL_SCANCODE_LCTRL, VK_LCONTROL}, {SDL_SCANCODE_RCTRL, VK_RCONTROL}, {SDL_SCANCODE_LALT, VK_LMENU},
    {SDL_SCANCODE_RALT, VK_RMENU}, {SDL_SCANCODE_SEMICOLON, VK_OEM_1}, {SDL_SCANCODE_EQUALS, VK_OEM_PLUS}, {SDL_SCANCODE_COMMA, VK_OEM_COMMA},
    {SDL_SCANCODE_MINUS, VK_OEM_MINUS}, {SDL_SCANCODE_PERIOD, VK_OEM_PERIOD}, {SDL_SCANCODE_SLASH, VK_OEM_2}, {SDL_SCANCODE_GRAVE, VK_OEM_3},
    {SDL_SCANCODE_LEFTBRACKET, VK_OEM_4}, {SDL_SCANCODE_BACKSLASH, VK_OEM_5}, {SDL_SCANCODE_RIGHTBRACKET, VK_OEM_6},
    {SDL_SCANCODE_APOSTROPHE, VK_OEM_7}, {SDL_SCANCODE_NONUSBACKSLASH, VK_OEM_102}, {SDL_SCANCODE_INTERNATIONAL1, 0xC1},
    {SDL_SCANCODE_KP_COMMA, 0xC2}, {SDL_SCANCODE_0, '0'},
};

uint8_t VkOf(SDL_Scancode scan, SDL_Keycode key) {
    // letters by what the player's keyboard types, as Windows has them
    if (key >= 'a' && key <= 'z') return uint8_t(key - 'a' + 'A');
    if (scan >= SDL_SCANCODE_A && scan <= SDL_SCANCODE_Z) return uint8_t(scan - SDL_SCANCODE_A + 'A');
    if (scan >= SDL_SCANCODE_1 && scan <= SDL_SCANCODE_9) return uint8_t(scan - SDL_SCANCODE_1 + '1');
    if (scan >= SDL_SCANCODE_KP_1 && scan <= SDL_SCANCODE_KP_9) return uint8_t(scan - SDL_SCANCODE_KP_1 + VK_NUMPAD0 + 1);
    if (scan >= SDL_SCANCODE_F1 && scan <= SDL_SCANCODE_F12) return uint8_t(scan - SDL_SCANCODE_F1 + VK_F1);
    if (scan >= SDL_SCANCODE_F13 && scan <= SDL_SCANCODE_F24) return uint8_t(scan - SDL_SCANCODE_F13 + VK_F13);
    for (const Key& k : kKeys)
        if (k.scan == scan) return k.vk;
    return 0;
}

void ReleaseKeys() {
    for (auto& key : g_keys) key = false;
}

int Sided(int vk) {
    if (vk == VK_LSHIFT || vk == VK_RSHIFT) return VK_SHIFT;
    if (vk == VK_LCONTROL || vk == VK_RCONTROL) return VK_CONTROL;
    if (vk == VK_LMENU || vk == VK_RMENU) return VK_MENU;
    return vk;
}

WPARAM Held() {
    WPARAM held = 0;
    if (g_keys[VK_LBUTTON]) held |= MK_LBUTTON;
    if (g_keys[VK_RBUTTON]) held |= MK_RBUTTON;
    if (GetAsyncKeyState(VK_SHIFT) < 0) held |= MK_SHIFT;
    if (GetAsyncKeyState(VK_CONTROL) < 0) held |= MK_CONTROL;
    return held;
}

void KeyEvent(HWND w, const SDL_KeyboardEvent& e) {
    uint8_t vk = VkOf(e.scancode, SDL_GetKeyFromScancode(e.scancode, SDL_KMOD_NONE, false));
    if (!vk) return;
    bool was = g_keys[vk].exchange(e.down);
    int key = Sided(vk);
    bool alt = GetAsyncKeyState(VK_MENU) < 0 && GetAsyncKeyState(VK_CONTROL) >= 0, system = alt || key == VK_MENU || vk == VK_F10;
    bool extended = e.scancode == SDL_SCANCODE_KP_ENTER || e.scancode == SDL_SCANCODE_RCTRL || e.scancode == SDL_SCANCODE_RALT ||
                    (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE;
    LPARAM lp = 1 | LPARAM(e.scancode & 0xFF) << 16 | LPARAM(extended) << 24 | LPARAM(alt) << 29 | LPARAM(e.down ? was : true) << 30 |
                LPARAM(!e.down) << 31;
    g_repeats = e.down && was;
    Post(w, e.down ? (system ? WM_SYSKEYDOWN : WM_KEYDOWN) : (system ? WM_SYSKEYUP : WM_KEYUP), WPARAM(key), lp);
    // what Windows types for keys without a letter
    if (e.down && !alt && (vk == VK_BACK || vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_TAB)) Post(w, WM_CHAR, vk, lp);
}

void ButtonEvent(HWND w, const SDL_MouseButtonEvent& e) {
    struct Button {
        uint8_t vk;
        UINT down;
    };
    constexpr Button kButtons[] = {{}, {VK_LBUTTON, WM_LBUTTONDOWN}, {VK_MBUTTON, WM_MBUTTONDOWN}, {VK_RBUTTON, WM_RBUTTONDOWN},
                                   {VK_XBUTTON1, WM_XBUTTONDOWN}, {VK_XBUTTON2, WM_XBUTTONDOWN}};
    if (!e.button || e.button >= std::size(kButtons)) return;
    const Button& b = kButtons[e.button];
    g_keys[b.vk] = e.down;
    int x = int(e.x * w->density), y = int(e.y * w->density);
    WPARAM wp = Held();
    if (b.down == WM_XBUTTONDOWN) wp |= WPARAM(b.vk == VK_XBUTTON1 ? XBUTTON1 : XBUTTON2) << 16;
    // the messages of a button: pressed, let go, pressed again at once, the last for classes that ask for it
    Post(w, b.down + (e.down ? 0 : 1), wp, MAKELPARAM(x, y));
}

void Letters(HWND w, const char* text) {
    wchar_t wide[64];
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, 64);
    for (int i = 0; i + 1 < n; i++) Post(w, WM_CHAR, WPARAM(wide[i]), 1 | LPARAM(g_repeats) << 30);
}

std::vector<std::wstring>* g_dropping = nullptr;

std::atomic<float> g_headroom{1};

void ReadHeadroom(HWND w) {
    g_headroom = SDL_GetFloatProperty(SDL_GetWindowProperties(w->sdl), SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1);
}

void Translate(const SDL_Event& e) {
    HWND w = Of(e.window.windowID);  // every event with a window has it here
    switch (e.type) {
        case SDL_EVENT_QUIT:
            if (!g_windows.empty()) Post(g_windows.back(), WM_CLOSE, 0, 0);
            return;
        case SDL_EVENT_DISPLAY_ADDED:
        case SDL_EVENT_DISPLAY_REMOVED:
        case SDL_EVENT_DISPLAY_MOVED:
        case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
        case SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED:
            ReadMonitors();
            for (HWND each : g_windows) Post(each, WM_DISPLAYCHANGE, 0, 0);
            return;
    }
    if (!w) return;
    switch (e.type) {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: Post(w, WM_CLOSE, 0, 0); break;
        case SDL_EVENT_WINDOW_SHOWN:
            w->visible = true;
            [[fallthrough]];
        case SDL_EVENT_WINDOW_HDR_STATE_CHANGED: ReadHeadroom(w); break;
        case SDL_EVENT_WINDOW_HIDDEN: w->visible = false; break;
        case SDL_EVENT_WINDOW_MINIMIZED:
            w->minimized = true;
            Post(w, WM_SIZE, SIZE_MINIMIZED, 0);
            break;
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
            w->minimized = false;
            [[fallthrough]];
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
            Measure(w);
            Post(w, WM_SIZE, SIZE_RESTORED, MAKELPARAM(w->w, w->h));
            break;
        case SDL_EVENT_WINDOW_MOVED:
            Measure(w);
            Post(w, WM_MOVE, 0, MAKELPARAM(w->x, w->y));
            break;
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: {
            Measure(w);
            UINT dpi = GetDpiForWindow(w);
            Post(w, WM_DPICHANGED, dpi | dpi << 16, 0);
            break;
        }
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            g_front = w;
            Post(w, WM_ACTIVATE, WA_ACTIVE, 0);
            Post(w, WM_SETFOCUS, 0, 0);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            if (g_front == w) g_front = nullptr;
            ReleaseKeys();
            Post(w, WM_ACTIVATE, WA_INACTIVE, 0);
            Post(w, WM_KILLFOCUS, 0, 0);
            break;
        case SDL_EVENT_WINDOW_MOUSE_ENTER: g_under = w; break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            g_under = nullptr;
            Post(w, WM_MOUSELEAVE, 0, 0);
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: KeyEvent(w, e.key); break;
        case SDL_EVENT_TEXT_INPUT: Letters(w, e.text.text); break;
        case SDL_EVENT_MOUSE_MOTION: {
            if (g_raw == w) {
                Post(w, WM_INPUT, 0, MAKELPARAM(std::clamp(int(std::lround(e.motion.xrel)), -32768, 32767),
                                                std::clamp(int(std::lround(e.motion.yrel)), -32768, 32767)));
                break;
            }
            g_under = w;
            g_pointer_x = int(e.motion.x * w->density);
            g_pointer_y = int(e.motion.y * w->density);
            Post(w, WM_SETCURSOR, WPARAM(w), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
            Post(w, WM_MOUSEMOVE, Held(), MAKELPARAM(g_pointer_x, g_pointer_y));
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: ButtonEvent(w, e.button); break;
        case SDL_EVENT_MOUSE_WHEEL: {
            float turn = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
            LPARAM at = MAKELPARAM(w->x + g_pointer_x, w->y + g_pointer_y);
            if (turn) Post(w, WM_MOUSEWHEEL, Held() | WPARAM(uint16_t(int16_t(turn * WHEEL_DELTA))) << 16, at);
            if (e.wheel.x) Post(w, WM_MOUSEHWHEEL, Held() | WPARAM(uint16_t(int16_t(e.wheel.x * WHEEL_DELTA))) << 16, at);
            break;
        }
        case SDL_EVENT_DROP_BEGIN:
            delete g_dropping;
            g_dropping = new std::vector<std::wstring>;
            break;
        case SDL_EVENT_DROP_FILE:
            if (!g_dropping) g_dropping = new std::vector<std::wstring>;
            if (e.drop.data) g_dropping->push_back(std::filesystem::path(e.drop.data).wstring());
            break;
        case SDL_EVENT_DROP_COMPLETE:
            if (g_dropping) Post(w, WM_DROPFILES, WPARAM(std::exchange(g_dropping, nullptr)), 0);
            break;
    }
}

// SDL's events to ours. Those of the controllers stay for input.cpp
void Collect() {
    if (!g_video) return;
    SDL_PumpEvents();
    SDL_Event e;
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_JOYSTICK_AXIS_MOTION - 1) == 1 ||
           SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_FINGER_DOWN, SDL_EVENT_LAST) == 1)
        Translate(e);
    uint64_t now = SDL_GetTicks();
    for (Timer& t : g_timers) {
        if (now < t.next) continue;
        t.next = now + t.every;
        Post(t.window, WM_TIMER, t.id, 0);
    }
}

void WaitForMore(uint64_t most) {
    uint64_t now = SDL_GetTicks(), wait = most;
    for (const Timer& t : g_timers) wait = std::min(wait, t.next > now ? t.next - now : 0);
    if (!wait) return;
    if (!g_video) SDL_Delay(Uint32(std::min<uint64_t>(wait, 10)));
    else SDL_WaitEventTimeout(nullptr, int(std::min<uint64_t>(wait, 1000)));
}

// false when there is none. What another thread sent is answered here
bool Next(MSG* out, bool take) {
    for (;;) {
        Queued q;
        {
            std::lock_guard lock(g_lock);
            if (g_queue.empty()) return false;
            q = g_queue.front();
            if (!q.sent && !take) {
                *out = q.msg;
                return true;
            }
            g_queue.pop_front();
        }
        if (!q.sent) {
            *out = q.msg;
            return true;
        }
        LRESULT result = DispatchMessageW(&q.msg);
        std::lock_guard lock(g_lock);
        q.sent->result = result;
        q.sent->done = true;
        g_answered.notify_all();
    }
}

const Monitor& At(HMONITOR monitor) {  // g_lock held
    size_t i = uintptr_t(monitor);
    return g_monitors[i && i <= g_monitors.size() ? i - 1 : 0];
}

HMONITOR MonitorOf(int x, int y) {
    std::lock_guard lock(g_lock);
    for (size_t i = 0; i < g_monitors.size(); i++)
        if (PtInRect(&g_monitors[i].whole, {x, y})) return HMONITOR(i + 1);
    return nullptr;
}

}  // namespace

void* SdlWindow(HWND window) { return window ? window->sdl : nullptr; }

ATOM RegisterClassExW(const WNDCLASSEXW* type) {
    std::lock_guard lock(g_lock);
    g_classes[type->lpszClassName] = *type;
    return 1;
}

BOOL UnregisterClassW(const wchar_t*, HMODULE) { return TRUE; }

namespace {

// lib/icon.png beside the executable, which no resource can hold here
void GiveIcon(SDL_Window* window) {
    static const pictures::Picture icon = pictures::Load(std::filesystem::read_symlink("/proc/self/exe").parent_path() / "lib/icon.png", 512);
    if (icon.pixels.empty()) return;
    SDL_Surface* surface = SDL_CreateSurfaceFrom(int(icon.width), int(icon.height), SDL_PIXELFORMAT_BGRA32,
                                                 const_cast<uint8_t*>(icon.pixels.data()), int(icon.width * 4));
    SDL_SetWindowIcon(window, surface);
    SDL_DestroySurface(surface);
}

}  // namespace

HWND CreateWindowExW(DWORD, const wchar_t* type, const wchar_t* title, LONG_PTR style, int x, int y, int w, int h, HWND, HMENU, HMODULE, void*) {
    Video();
    if (!g_video) return nullptr;
    HWND made = new HWND__;
    {
        std::lock_guard lock(g_lock);
        made->proc = g_classes[type].lpfnWndProc;
        made->cursor = g_classes[type].hCursor;
    }
    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    if (!(style & WS_CAPTION)) flags |= SDL_WINDOW_BORDERLESS;
    if (style & WS_THICKFRAME) flags |= SDL_WINDOW_RESIZABLE;
    made->sdl = SDL_CreateWindow(std::filesystem::path(title).string().c_str(), std::max(w, 1), std::max(h, 1), flags);
    if (!made->sdl) {
        LOGE("window: %s", SDL_GetError());
        delete made;
        return nullptr;
    }
    GiveIcon(made->sdl);
    ReadHeadroom(made);
    made->style = style & ~WS_VISIBLE;
    g_windows.push_back(made);
    if (x != CW_USEDEFAULT) SDL_SetWindowPosition(made->sdl, x, y);
    Measure(made);
    SDL_StartTextInput(made->sdl);
    if (style & WS_VISIBLE) ShowWindow(made, SW_SHOW);
    return made;
}

BOOL DestroyWindow(HWND window) {
    if (!IsWindow(window)) return FALSE;
    if (window->proc) window->proc(window, WM_DESTROY, 0, 0);
    std::erase(g_windows, window);
    std::erase_if(g_timers, [&](const Timer& t) { return t.window == window; });
    if (g_front == window) g_front = nullptr;
    if (g_under == window) g_under = nullptr;
    if (g_raw == window) g_raw = nullptr;
    {
        std::lock_guard lock(g_lock);
        std::erase_if(g_queue, [&](const Queued& q) { return q.msg.hwnd == window && !q.sent; });
    }
    SDL_DestroyWindow(window->sdl);
    delete window;
    return TRUE;
}

BOOL ShowWindow(HWND window, int how) {
    if (!IsWindow(window)) return FALSE;
    bool was = window->visible;
    switch (how) {
        case SW_HIDE: SDL_HideWindow(window->sdl); break;
        case SW_MINIMIZE: SDL_MinimizeWindow(window->sdl); break;
        case SW_RESTORE: SDL_RestoreWindow(window->sdl); break;
        case SW_MAXIMIZE: SDL_MaximizeWindow(window->sdl); break;
        default: SDL_ShowWindow(window->sdl);
    }
    window->visible = how != SW_HIDE;
    Measure(window);
    return was;
}

BOOL SetForegroundWindow(HWND window) { return window && SDL_RaiseWindow(window->sdl); }
HWND GetForegroundWindow() { return g_front; }
HWND GetFocus() { return g_front; }
BOOL IsWindow(HWND window) { return window && std::find(g_windows.begin(), g_windows.end(), window) != g_windows.end(); }
BOOL IsIconic(HWND window) { return window && window->minimized; }
BOOL IsZoomed(HWND window) { return window && (SDL_GetWindowFlags(window->sdl) & SDL_WINDOW_MAXIMIZED) != 0; }
BOOL IsWindowVisible(HWND window) { return window && window->visible; }

BOOL SetWindowPos(HWND w, HWND, int x, int y, int width, int height, UINT flags) {
    if (!w) return FALSE;
    // a window without a frame as big as its monitor is a full screen, which a desktop of Linux wants to be told
    bool covers = false;
    if (!(w->style & WS_CAPTION) && !(flags & (SWP_NOSIZE | SWP_NOMOVE))) {
        std::lock_guard lock(g_lock);
        for (const Monitor& m : g_monitors)
            covers |= m.whole.left == x && m.whole.top == y && m.whole.right - x == width && m.whole.bottom - y == height;
    }
    float d = w->density;
    int sx = int(std::lround(x / d)), sy = int(std::lround(y / d)), sw = int(std::lround(width / d)), sh = int(std::lround(height / d));
    if (w->full && !covers) SDL_SetWindowFullscreen(w->sdl, false);
    if (!(flags & SWP_NOMOVE)) SDL_SetWindowPosition(w->sdl, sx, sy);
    if (covers) {
        SDL_SetWindowFullscreen(w->sdl, true);
    } else {
        if (flags & SWP_FRAMECHANGED) {
            SDL_SetWindowBordered(w->sdl, (w->style & WS_CAPTION) != 0);
            SDL_SetWindowResizable(w->sdl, (w->style & WS_THICKFRAME) != 0);
        }
        if (!(flags & SWP_NOSIZE)) SDL_SetWindowSize(w->sdl, std::max(sw, 1), std::max(sh, 1));
    }
    w->full = covers;
    SDL_SyncWindow(w->sdl);
    Measure(w);
    return TRUE;
}

LONG_PTR SetWindowLongPtrW(HWND w, int which, LONG_PTR value) { return std::exchange(which == GWL_STYLE ? w->style : w->user, value); }
LONG_PTR GetWindowLongPtrW(HWND w, int which) { return which == GWL_STYLE ? w->style : w->user; }
BOOL SetWindowTextW(HWND w, const wchar_t* title) { return w && SDL_SetWindowTitle(w->sdl, std::filesystem::path(title).string().c_str()); }

BOOL GetWindowRect(HWND w, RECT* out) {
    if (!w) return FALSE;
    *out = {w->x, w->y, w->x + w->w, w->y + w->h};
    return TRUE;
}

BOOL GetClientRect(HWND w, RECT* out) {
    if (!w) return FALSE;
    *out = {0, 0, w->w, w->h};
    return TRUE;
}

BOOL AdjustWindowRect(RECT*, LONG_PTR, BOOL) { return TRUE; }

BOOL ScreenToClient(HWND w, POINT* at) {
    if (!w) return FALSE;
    at->x -= w->x;
    at->y -= w->y;
    return TRUE;
}

BOOL ClientToScreen(HWND w, POINT* at) {
    if (!w) return FALSE;
    at->x += w->x;
    at->y += w->y;
    return TRUE;
}

int MapWindowPoints(HWND from, HWND to, POINT* points, UINT count) {
    for (UINT i = 0; i < count; i++) {
        if (from) ClientToScreen(from, points + i);
        if (to) ScreenToClient(to, points + i);
    }
    return 1;
}

HWND WindowFromPoint(POINT) { return g_under; }

LRESULT DefWindowProcW(HWND w, UINT msg, WPARAM, LPARAM) {
    if (msg == WM_CLOSE) DestroyWindow(w);
    if (msg == WM_SETCURSOR) SetCursor(w->cursor ? w->cursor : LoadCursorW(nullptr, IDC_ARROW));
    return 0;
}

BOOL PostMessageW(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    Post(w, msg, wp, lp);
    Wake();
    return TRUE;
}

LRESULT SendMessageW(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (std::this_thread::get_id() == g_owner) return w && w->proc ? w->proc(w, msg, wp, lp) : 0;
    Sent sent;
    Post(w, msg, wp, lp, &sent);
    Wake();
    std::unique_lock lock(g_lock);
    g_answered.wait(lock, [&] { return sent.done; });
    return sent.result;
}

void PostQuitMessage(int) { g_quit = true; }

int GetMessageW(MSG* out, HWND, UINT, UINT) {
    for (;;) {
        Collect();
        if (Next(out, true)) return 1;
        if (std::exchange(g_quit, false)) return 0;
        WaitForMore(1000);
    }
}

BOOL PeekMessageW(MSG* out, HWND, UINT, UINT, UINT how) {
    Collect();
    return Next(out, how & PM_REMOVE);
}

LRESULT DispatchMessageW(const MSG* msg) {
    return IsWindow(msg->hwnd) && msg->hwnd->proc ? msg->hwnd->proc(msg->hwnd, msg->message, msg->wParam, msg->lParam) : 0;
}

DWORD MsgWaitForMultipleObjects(DWORD count, const HANDLE*, BOOL, DWORD ms, DWORD) {
    {
        std::lock_guard lock(g_lock);
        if (!g_queue.empty()) return WAIT_OBJECT_0 + count;
    }
    WaitForMore(ms);
    return WAIT_OBJECT_0 + count;
}

UINT_PTR SetTimer(HWND window, UINT_PTR id, UINT ms, void*) {
    KillTimer(window, id);
    g_timers.push_back({window, id, std::max(ms, 1u), SDL_GetTicks() + ms});
    return id;
}

BOOL KillTimer(HWND window, UINT_PTR id) {
    return std::erase_if(g_timers, [&](const Timer& t) { return t.window == window && t.id == id; }) > 0;
}

int MessageBoxW(HWND window, const wchar_t* text, const wchar_t* title, UINT kind) {
    Video();
    std::string t = std::filesystem::path(text).string(), head = std::filesystem::path(title ? title : L"").string();
    LOGR("Message: %s", t.c_str());
    std::fprintf(stderr, "%s\n", t.c_str());
    bool asks = (kind & 0xF) == MB_YESNO;
    SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDYES, "Yes"}, {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDNO, "No"}};
    if (!asks) buttons[0] = {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDOK, "OK"};
    else if (kind & MB_DEFBUTTON2) buttons[0].flags = 0, buttons[1].flags |= SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    UINT icon = kind & 0xF0;
    SDL_MessageBoxData box{};
    box.flags = icon == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR : icon == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
    box.window = window ? window->sdl : nullptr;
    box.title = head.c_str();
    box.message = t.c_str();
    box.numbuttons = asks ? 2 : 1;
    box.buttons = buttons;
    int picked = asks ? IDNO : IDOK;
    SDL_ShowMessageBox(&box, &picked);
    return picked;
}

SHORT GetAsyncKeyState(int key) {
    auto held = [](int vk) { return vk > 0 && vk < 256 && g_keys[size_t(vk)]; };
    bool on = held(key);
    if (key == VK_SHIFT) on = held(VK_LSHIFT) || held(VK_RSHIFT);
    if (key == VK_CONTROL) on = held(VK_LCONTROL) || held(VK_RCONTROL);
    if (key == VK_MENU) on = held(VK_LMENU) || held(VK_RMENU);
    return on ? SHORT(0x8000) : SHORT(0);
}

SHORT GetKeyState(int key) {
    SHORT on = GetAsyncKeyState(key);
    SDL_Keymod mod = SDL_GetModState();
    if ((key == VK_CAPITAL && mod & SDL_KMOD_CAPS) || (key == VK_NUMLOCK && mod & SDL_KMOD_NUM)) on |= 1;
    return on;
}

UINT MapVirtualKeyW(UINT key, UINT) {
    for (const Key& k : kKeys) {
        if (k.vk != key) continue;
        SDL_Keycode code = SDL_GetKeyFromScancode(k.scan, SDL_KMOD_NONE, false);
        return code < 0x10000 ? UINT(code) : 0;
    }
    return 0;
}

BOOL GetCursorPos(POINT* at) {
    HWND w = g_under;
    if (!w) w = g_windows.empty() ? nullptr : g_windows.back();
    if (w) {
        *at = {w->x + g_pointer_x, w->y + g_pointer_y};
        return TRUE;
    }
    float x = 0, y = 0;
    if (g_video) SDL_GetGlobalMouseState(&x, &y);
    *at = {LONG(x), LONG(y)};
    return TRUE;
}

BOOL SetCursorPos(int x, int y) {
    if (HWND w = g_front) SDL_WarpMouseInWindow(w->sdl, float(x - w->x) / w->density, float(y - w->y) / w->density);
    return TRUE;
}

HCURSOR LoadCursorW(HINSTANCE, const wchar_t* which) {
    Video();
    static std::map<const void*, SDL_Cursor*> made;
    auto [it, fresh] = made.try_emplace(which);
    if (fresh) {
        SDL_SystemCursor kind = which == IDC_HAND ? SDL_SYSTEM_CURSOR_POINTER : which == IDC_IBEAM ? SDL_SYSTEM_CURSOR_TEXT
                              : which == IDC_SIZEWE ? SDL_SYSTEM_CURSOR_EW_RESIZE : SDL_SYSTEM_CURSOR_DEFAULT;
        it->second = SDL_CreateSystemCursor(kind);
    }
    return it->second;
}

HCURSOR SetCursor(HCURSOR cursor) {
    static HCURSOR now = nullptr;
    static bool hidden = false;
    if (cursor && cursor != now) SDL_SetCursor(static_cast<SDL_Cursor*>(cursor));
    if (!cursor != hidden) {
        hidden = !cursor;
        if (hidden) SDL_HideCursor();
        else SDL_ShowCursor();
    }
    return std::exchange(now, cursor ? cursor : now);
}

static HWND g_captured = nullptr;
HWND SetCapture(HWND window) {
    SDL_CaptureMouse(true);
    return std::exchange(g_captured, window);
}
BOOL ReleaseCapture() {
    SDL_CaptureMouse(false);
    g_captured = nullptr;
    return TRUE;
}
HWND GetCapture() { return g_captured; }

BOOL ClipCursor(const RECT* inside) {
    if (HWND w = inside ? g_front.load() : nullptr) return SDL_SetWindowMouseGrab(w->sdl, true);
    for (HWND w : g_windows) SDL_SetWindowMouseGrab(w->sdl, false);
    return TRUE;
}

BOOL RegisterRawInputDevices(const RAWINPUTDEVICE* device, UINT, UINT) {
    HWND w = device->dwFlags & RIDEV_REMOVE ? g_raw.exchange(nullptr) : device->hwndTarget;
    if (!w) return TRUE;
    bool on = !(device->dwFlags & RIDEV_REMOVE);
    if (on) g_raw = w;
    return SDL_SetWindowRelativeMouseMode(w->sdl, on);
}

UINT GetRawInputData(HRAWINPUT input, UINT, void* to, UINT* size, UINT) {
    RAWINPUT data{};
    data.header.dwType = RIM_TYPEMOUSE;
    data.data.mouse.lLastX = int16_t(LOWORD(input));
    data.data.mouse.lLastY = int16_t(HIWORD(input));
    if (to) std::memcpy(to, &data, sizeof(data));
    *size = sizeof(data);
    return sizeof(data);
}

HMONITOR MonitorFromWindow(HWND w, DWORD otherwise) {
    Video();
    HMONITOR found = w ? MonitorOf(w->x + w->w / 2, w->y + w->h / 2) : nullptr;
    return found || otherwise == MONITOR_DEFAULTTONULL ? found : HMONITOR(1);
}

HMONITOR MonitorFromPoint(POINT at, DWORD otherwise) {
    Video();
    HMONITOR found = MonitorOf(int(at.x), int(at.y));
    return found || otherwise == MONITOR_DEFAULTTONULL ? found : HMONITOR(1);
}

BOOL GetMonitorInfoW(HMONITOR monitor, MONITORINFO* out) {
    Video();
    std::lock_guard lock(g_lock);
    const Monitor& m = At(monitor);
    out->rcMonitor = m.whole;
    out->rcWork = m.work;
    size_t index = size_t(&m - g_monitors.data());
    out->dwFlags = index ? 0 : MONITORINFOF_PRIMARY;
    if (out->cbSize >= sizeof(MONITORINFOEXW))
        std::swprintf(static_cast<MONITORINFOEXW*>(out)->szDevice, 32, L"DISPLAY%zu", index + 1);
    return TRUE;
}

BOOL EnumDisplayMonitors(HDC, const RECT*, MONITORENUMPROC each, LPARAM data) {
    Video();
    size_t count;
    {
        std::lock_guard lock(g_lock);
        count = g_monitors.size();
    }
    for (size_t i = 1; i <= count; i++)
        if (!each(HMONITOR(i), nullptr, nullptr, data)) break;
    return TRUE;
}

BOOL EnumDisplaySettingsW(const wchar_t* device, DWORD which, DEVMODEW* out) {
    Video();
    std::lock_guard lock(g_lock);
    size_t digit = device ? std::wcscspn(device, L"0123456789") : 0;
    const Monitor& m = At(HMONITOR(uintptr_t(device ? std::wcstoul(device + digit, nullptr, 10) : 1)));
    SDL_DisplayMode mode{};
    if (which < ENUM_REGISTRY_SETTINGS) {
        int count = 0;
        SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(m.id, &count);
        bool has = modes && int(which) < count;
        if (has) mode = *modes[which];
        SDL_free(modes);
        if (!has) return FALSE;
        out->dmPelsWidth = DWORD(mode.w), out->dmPelsHeight = DWORD(mode.h);
        out->dmDisplayFrequency = DWORD(std::lround(mode.refresh_rate));
    } else {
        out->dmPelsWidth = m.width, out->dmPelsHeight = m.height, out->dmDisplayFrequency = m.rate;
    }
    out->dmBitsPerPel = 32;
    return TRUE;
}

int GetSystemMetrics(int which) {
    Video();
    std::lock_guard lock(g_lock);
    if (which == SM_CXSCREEN) return int(g_monitors[0].width);
    if (which == SM_CYSCREEN) return int(g_monitors[0].height);
    return 16;
}

UINT GetDpiForSystem() {
    Video();
    float scale = g_video ? SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()) : 1;
    return UINT(std::lround(96 * (scale > 0 ? scale : 1)));
}

UINT GetDpiForWindow(HWND w) {
    float scale = w ? SDL_GetWindowDisplayScale(w->sdl) : 0;
    return scale > 0 ? UINT(std::lround(96 * scale)) : GetDpiForSystem();
}

// files let go of over a window
void DragAcceptFiles(HWND, BOOL) {}

UINT DragQueryFileW(HDROP drop, UINT which, wchar_t* to, UINT room) {
    const auto& files = *static_cast<const std::vector<std::wstring>*>(drop);
    if (which == 0xFFFFFFFF) return UINT(files.size());
    if (which >= files.size()) return 0;
    if (to && room) {
        size_t n = std::min<size_t>(files[which].size(), room - 1);
        std::wmemcpy(to, files[which].data(), n);
        to[n] = 0;
    }
    return UINT(files[which].size());
}

void DragFinish(HDROP drop) { delete static_cast<std::vector<std::wstring>*>(drop); }

void SetWindowCaption(HWND window, bool is) {
    if (!window || window->caption == is) return;
    window->caption = is;
    SDL_SetWindowHitTest(window->sdl, [](SDL_Window*, const SDL_Point*, void* at) {
        return static_cast<HWND>(at)->caption ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
    }, window);
}

float HdrHeadroom() { return g_headroom; }
