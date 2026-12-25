#include "input/typing.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <mutex>
#include <utility>

namespace typing {

namespace {

constexpr ULONGLONG kGone = 250;  // ms without a call of Take: the screen has closed
constexpr intptr_t kRepeat = 1 << 30;

std::mutex g_lock;
std::u16string g_typed;
std::atomic<ULONGLONG> g_last_taken = 0;
std::atomic<bool> g_used = false;
bool g_began_here = false;  // window's thread: the key held now was pressed with the screen in view

}  // namespace

std::u16string Take() {
    if (!g_enabled) return {};
    bool opened = !Active();
    g_last_taken = GetTickCount64();
    std::lock_guard lock(g_lock);
    if (opened) g_typed.clear();
    return std::exchange(g_typed, {});
}

bool Active() {
    ULONGLONG last = g_last_taken;
    return g_enabled && last && GetTickCount64() - last < kGone;
}

bool Used() { return g_used.exchange(false); }

void Message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    if (msg != WM_CHAR) return;
    // the key that opened the screen may still be held, and repeats itself into it
    if (!(lp & kRepeat)) g_began_here = Active();
    if (g_began_here && Active()) Type({char16_t(wp)});
}

void Type(const std::u16string& text) {
    std::lock_guard lock(g_lock);
    g_typed += text;
    g_used = true;
}

char16_t WithoutAccent(char16_t letter) {
    wchar_t from = wchar_t(letter), parts[4] = {};
    return FoldStringW(MAP_COMPOSITE, &from, 1, parts, 4) > 0 ? char16_t(parts[0]) : letter;
}

}  // namespace typing
