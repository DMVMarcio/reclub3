#include "modding/keys.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <utility>

#include "input/controls.h"
#include "input/key_names.h"
#include "input/script.h"

namespace modding::keys {

namespace {

constexpr size_t kMostWaiting = 64;

std::array<std::atomic<bool>, 256> g_down{};
std::mutex g_lock;
std::vector<std::pair<int, bool>> g_presses;
Mouse g_mouse;

using Amounts = std::array<float, controls::kCount>;
std::mutex g_pad_lock;
Amounts g_player{}, g_pushed{}, g_next{};
bool g_held = false, g_next_held = false;

void Changed(int vk, bool down) {
    if (vk <= 0 || vk > 255 || g_down[size_t(vk)].exchange(down) == down) return;
    std::lock_guard lock(g_lock);
    if (g_presses.size() < kMostWaiting) g_presses.emplace_back(vk, down);
}

// either side of Shift, Ctrl and Alt as the one without a side, as the settings have them
int Plain(int vk) {
    switch (vk) {
        case VK_LSHIFT:
        case VK_RSHIFT:
            return VK_SHIFT;
        case VK_LCONTROL:
        case VK_RCONTROL:
            return VK_CONTROL;
        case VK_LMENU:
        case VK_RMENU:
            return VK_MENU;
        default:
            return vk;
    }
}

const std::string* NameOf(int vk) {
    const auto& names = keyboard::KeyNames();
    const auto at = std::ranges::find(names, Plain(vk), &keyboard::KeyName::vk);
    return at == names.end() ? nullptr : &at->name;
}

// what a test run holds down with key_<name>
void WatchScript() {
    for (const keyboard::KeyName& key : keyboard::KeyNames()) {
        static std::array<bool, 256> held{};
        const bool down = script::KeyDown(key.vk);
        if (std::exchange(held[size_t(key.vk & 0xFF)], down) != down) Changed(key.vk, down);
    }
}

}  // namespace

void Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp, bool taken) {
    const auto button = [&](int vk, bool down) {
        if (!down || !taken) Changed(vk, down);
    };
    switch (msg) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            return button(int(wp), true);
        case WM_KEYUP:
        case WM_SYSKEYUP:
            return button(int(wp), false);
        case WM_LBUTTONDOWN:
            return button(VK_LBUTTON, true);
        case WM_LBUTTONUP:
            return button(VK_LBUTTON, false);
        case WM_RBUTTONDOWN:
            return button(VK_RBUTTON, true);
        case WM_RBUTTONUP:
            return button(VK_RBUTTON, false);
        case WM_MBUTTONDOWN:
            return button(VK_MBUTTON, true);
        case WM_MBUTTONUP:
            return button(VK_MBUTTON, false);
        case WM_KILLFOCUS:
            for (int vk = 1; vk < 256; vk++) Changed(vk, false);
            return;
        case WM_MOUSEWHEEL: {
            std::lock_guard lock(g_lock);
            if (!taken) g_mouse.wheel += GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
            return;
        }
        case WM_MOUSEMOVE: {
            RECT size{};
            GetClientRect(static_cast<HWND>(window), &size);
            if (size.bottom <= 0) return;
            std::lock_guard lock(g_lock);
            g_mouse.x = float(GET_X_LPARAM(lp)) * 720 / float(size.bottom);
            g_mouse.y = float(GET_Y_LPARAM(lp)) * 720 / float(size.bottom);
            return;
        }
        default:
            return;
    }
}

std::vector<Press> Take() {
    WatchScript();
    std::vector<std::pair<int, bool>> presses;
    {
        std::lock_guard lock(g_lock);
        presses.swap(g_presses);
    }
    std::vector<Press> out;
    for (const auto& [vk, down] : presses)
        if (const std::string* name = NameOf(vk)) out.push_back({*name, down});
    return out;
}

bool Down(const std::string& name) {
    const int vk = keyboard::KeyCode(name);
    return vk > 0 && vk < 256 && g_down[size_t(vk)];
}

Mouse TakeMouse() {
    std::lock_guard lock(g_lock);
    const Mouse out = g_mouse;
    g_mouse.wheel = 0;
    return out;
}

void Apply(input::Pad& pad) {
    std::lock_guard lock(g_pad_lock);
    for (size_t i = 0; i < controls::kCount; i++) g_player[i] = controls::Amount(pad, i);
    if (g_held) {
        constexpr size_t kStart = controls::Index("start");
        const bool start = g_player[kStart] > 0;
        pad = {.connected = pad.connected};
        if (start) controls::Press(pad, kStart);
    }
    for (size_t i = 0; i < controls::kCount; i++)
        if (g_pushed[i] > 0) controls::Press(pad, i, g_pushed[i]);
}

float Control(const std::string& name) {
    const size_t i = controls::Index(name);
    std::lock_guard lock(g_pad_lock);
    return i < controls::kCount ? g_player[i] : 0;
}

void Begin() {
    std::lock_guard lock(g_pad_lock);
    g_pushed = g_next;
    g_held = g_next_held;
    g_next = {};
    g_next_held = false;
}

void Hold(bool held) { g_next_held |= held; }

bool Push(const std::string& name, float value) {
    const size_t i = controls::Index(name);
    if (i == controls::kCount) return false;
    g_next[i] = std::max(g_next[i], std::clamp(value, 0.0f, 1.0f));
    return true;
}

}  // namespace modding::keys
